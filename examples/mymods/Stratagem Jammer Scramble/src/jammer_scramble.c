#include "hellforge_mod.h"
#include <math.h>
#include <string.h>

#define AUTOMATON_BLOCKER UINT64_C(0x23C85E970FB46685)
#define SCRAMBLER_STATUS 63u

typedef struct { float x, y, z; } Position;
typedef struct { uintptr_t entries; uint32_t capacity, empty, multiplier; } EntityMap;
typedef struct { uint32_t entity, index; } EntityIndex;
typedef struct { uint64_t resource; uint32_t entity, unit; } Entity;

static HfFn_QueueStatusRequest queue_status;
static uint8_t (*has_status)(void*, uint32_t, int32_t);
static uintptr_t game_base;
static float elapsed;
static int radius_set, layout_checked, in_range, status_seen, status_refused, request_count;

static int Pin(const HfApi* api, uintptr_t game, uintptr_t offset, const char* expected, size_t length)
{
    uint8_t bytes[24];
    return length <= sizeof bytes && !api->read_code(game + offset, bytes, length) && !memcmp(bytes, expected, length);
}

static int CheckLayout(HfMod* mod)
{
    const HfApi* api = HF_API(mod);
    const uintptr_t game = api->module_base("game.dll", NULL);
    /* Check the range evaluator, live toggle, unit position lookup and queue bound on the installed build. */
    if (!game ||
        !Pin(api, game, 0x6AA2A3, "\x4C\x8B\x25\xBE\xC2\xC7\x02\x33\xED\x41\x8B\x74\x24\x0C", 14) ||
        !Pin(api, game, 0x9E209F, "\x49\x8B\x42\x40\x44\x88\x34\x02", 8) ||
        !Pin(api, game, 0x6AA2D6, "\x4C\x8B\x35\x2B\xC2\xC7\x02", 7) ||
        !Pin(api, game, 0x6AA378, "\x49\x8B\x46\x68\x48\x69\xD1\x08\x03\x00\x00\xF2\x0F\x10\x84\x02\xE0\x02\x00\x00", 20) ||
        !Pin(api, game, 0x129F218, "\x8B\x86\x34\x11\x20\x00\x3D\x00\x10\x00\x00", 11) ||
        !Pin(api, game, 0x69B1F0, "\x48\x89\x5C\x24\x10\x48\x89\x6C\x24\x20\x56\x57\x41\x54\x41\x56\x41\x57\x48\x83\xEC\x70", 22))
        return 0;
    queue_status = hf_fn_QueueStatusRequest(mod);
    has_status = (uint8_t (*)(void*, uint32_t, int32_t))(game + 0x69B1F0);
    game_base = game;
    return queue_status != NULL;
}

static int Lookup(const HfApi* api, uintptr_t address, uint32_t entity, uint32_t* index)
{
    EntityMap map = {0};
    if (api->read(address, &map, offsetof(EntityMap, multiplier) + sizeof map.multiplier) || !map.entries ||
        !map.capacity || map.capacity > 0x100000 || (map.capacity & (map.capacity - 1)) || entity == map.empty) return 0;
    uint32_t first = entity * map.multiplier;
    for (uint32_t i = 0; i < map.capacity && i < 4096; ++i)
    {
        EntityIndex entry;
        const uint32_t slot = (first + i) & (map.capacity - 1);
        if (api->read(map.entries + sizeof entry * slot, &entry, sizeof entry) || entry.entity == map.empty) return 0;
        if (entry.entity != entity) continue;
        *index = entry.index;
        return *index < 0x100000;
    }
    return 0;
}

static int WithinRange(Position player, Position center)
{
    const float x = player.x - center.x, y = player.y - center.y, z = player.z - center.z;
    return x*x + y*y + z*z <= 250.0f * 250.0f;
}

static int UnitPosition(const HfApi* api, uintptr_t units, uint32_t entity, Position* position)
{
    uintptr_t records;
    uint32_t index;
    return units && Lookup(api, units + 0x40, entity, &index) &&
        !api->read(units + 0x68, &records, sizeof records) && records &&
        !api->read(records + (uintptr_t)index * 0x308 + 0x2E0, position, sizeof *position) &&
        isfinite(position->x) && isfinite(position->y) && isfinite(position->z);
}

static int ActiveJammerInRange(HfMod* mod, uintptr_t blockers, uintptr_t units, Position player)
{
    const HfApi* api = HF_API(mod);
    uintptr_t descriptors, enabled;
    uint32_t limit;
    if (!blockers || !units || api->read(blockers + 0xC, &limit, sizeof limit) || limit > 4096) return -1;
    if (!limit) return 0;
    if (api->read(blockers + 0x30, &descriptors, sizeof descriptors) || !descriptors ||
        api->read(blockers + 0x40, &enabled, sizeof enabled) || !enabled) return -1;
    for (uint32_t i = 0; i < limit; ++i)
    {
        uint8_t on;
        uintptr_t descriptor;
        Entity entity;
        if (api->read(enabled + i, &on, sizeof on)) return -1;
        if (!on) continue;
        if (api->read(descriptors + i * sizeof descriptor, &descriptor, sizeof descriptor) || !descriptor ||
            api->read(descriptor, &entity, sizeof entity)) return -1;
        if (entity.resource != AUTOMATON_BLOCKER) continue;
        Position center;
        if (!UnitPosition(api, units, entity.entity, &center)) return -1;
        if (WithinRange(player, center)) return 1;
    }
    return 0;
}

static uint32_t SoloAvatar(HfMod* mod)
{
    const HfApi* api = HF_API(mod);
    const uintptr_t players = (uintptr_t)hf_global_PlayerManager(mod);
    uint32_t count, life, network;
    if (!players || api->read(players + offsetof(HfPlayerManager, count), &count, sizeof count) || count != 1 ||
        api->read(players + 0x2E0, &life, sizeof life) || life != 3 ||
        api->read(players + 0x3A8, &network, sizeof network) || network >= 0x7FFF) return 0;
    const uint32_t avatar = api->entity_of_network(mod, network);
    return avatar && avatar != UINT32_MAX && api->is_authority(mod, avatar) == 1 ? avatar : 0;
}

static void SetRange(HfMod* mod, int inside)
{
    if (in_range == inside) return;
    in_range = inside;
    request_count = status_seen = status_refused = 0;
    HF_API(mod)->log(mod, "%s the 250 m Automaton jammer zone", inside ? "Entered" : "Left");
}

static int ScramblerLoaded(HfMod* mod)
{
    const HfApi* api = HF_API(mod);
    uintptr_t row;
    uint32_t status_id;
    return !api->read(game_base + 0x37C5C50 + SCRAMBLER_STATUS * sizeof row, &row, sizeof row) && row &&
        !api->read(row, &status_id, sizeof status_id) && status_id == SCRAMBLER_STATUS;
}

static void RefreshScramble(HfMod* mod, uint32_t avatar)
{
    const HfApi* api = HF_API(mod);
    const uintptr_t queues = (uintptr_t)hf_global_CombatQueues(mod);
    void* receivers;
    uint32_t queued;
    if (api->read(game_base + 0x3326620, &receivers, sizeof receivers) || !receivers ||
        !ScramblerLoaded(mod))
    {
        if (!status_refused) api->log(mod, "The local Helldiver cannot receive Illuminate Scrambler (status 63)");
        status_refused = 1;
        return;
    }
    if (!status_seen && has_status(receivers, avatar, SCRAMBLER_STATUS))
    {
        api->log(mod, "Native Illuminate Scrambler status is active");
        status_seen = 1;
    }
    if (!queues || api->read(queues + offsetof(HfCombatQueues, status_count), &queued, sizeof queued) || queued >= 4096) return;
    if (request_count == 5 && !status_seen) api->log(mod, "Queued Illuminate Scrambler but the game has not reported it active");
    if (request_count < 6) ++request_count;
    /* Let the native one-second status expire on exit; removing it could clear another source's effect. */
    queue_status(NULL, SCRAMBLER_STATUS, avatar, 100.0f, avatar, 0);
}

static void Tick(HfMod* mod, float dt, void* user)
{
    (void)user;
    const HfApi* api = HF_API(mod);
    if (layout_checked < 0) return;
    elapsed += dt;
    if (elapsed < 0.2f) return;
    elapsed = 0.0f;
    const uint32_t state = api->game_state(mod);
    if (state != HF_STATE_TITLE && state != HF_STATE_SHIP && state != HF_STATE_MISSION) return;
    HfSession session = {0};
    api->session(mod, &session);
    const HfField radius = HF_FIELD(StratagemBlocker, radius);
    if (session.role != HF_SESSION_SOLO)
    {
        SetRange(mod, 0);
        if (radius_set && api->set_live(mod, AUTOMATON_BLOCKER, &radius, NULL, 0)) radius_set = 0;
        return;
    }
    if (!layout_checked)
    {
        HfLiveValue current;
        if (!api->get_live(mod, AUTOMATON_BLOCKER, &radius, &current)) return;
        layout_checked = CheckLayout(mod) ? 1 : -1;
        if (layout_checked < 0) { api->log(mod, "Scramble test disabled: native layout or SDK hooks did not match"); return; }
    }
    if (!radius_set)
    {
        if (!ScramblerLoaded(mod))
        {
            if (state == HF_STATE_TITLE) return;
            api->log(mod, "Scramble test disabled: the native Illuminate Scrambler status did not load");
            layout_checked = -1;
            return;
        }
        const HfValue almost_off = HF_F32(0.01f);
        radius_set = api->set_live(mod, AUTOMATON_BLOCKER, &radius, &almost_off, 0) != 0;
        if (!radius_set) { api->log(mod, "Scramble test disabled: could not shrink the native hard block"); layout_checked = -1; return; }
        api->log(mod, "Solo scramble test armed: 250 m scramble, native hard-block radius reduced to 0.01 m");
    }
    Position player;
    const uint32_t avatar = state == HF_STATE_MISSION ? SoloAvatar(mod) : 0;
    uintptr_t blockers, units;
    int inside = 0;
    if (avatar)
        inside = api->read(game_base + 0x3326568, &blockers, sizeof blockers) ||
            api->read(game_base + 0x3326508, &units, sizeof units) || !UnitPosition(api, units, avatar, &player) ?
            -1 : ActiveJammerInRange(mod, blockers, units, player);
    static int read_failed;
    if (inside < 0 && !read_failed) api->log(mod, "Could not read the active jammer state or position");
    read_failed = inside < 0;
    SetRange(mod, inside > 0);
    if (in_range) RefreshScramble(mod, avatar);
}

HF_MOD_EXPORT int hellforge_mod_init(const HfApi* api, HfMod* mod)
{
    if (api->version < 16 || strcmp(api->build_id(), "25480438"))
    {
        api->log(mod, "Stratagem Jammer Scramble needs HellForge SDK 16 and game build 25480438");
        return 1;
    }
    return hf_on_game_thread(mod, Tick, NULL);
}
