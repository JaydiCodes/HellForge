#include "hellforge_mod.h"
#include <math.h>
#include <string.h>
#include <windows.h>

#define JAMMER_TOWER UINT64_C(0x23C85E970FB46685)
#define SCRAMBLER_MOUNT UINT64_C(0xB971B1141E1CBFAC)
#define SCRAMBLER_UNIT UINT64_C(0xB29AF893B9C188A9)
#define UNIT_RESOURCE_TYPE UINT64_C(0xE0A48D0BE9A7453F)
#define LOCAL_NETWORK_ID 0x7FFFu
#define MAX_TOWERS 64
#define PULSE_INTERVAL_MS 1000u
#define BLOCKER_MIN_RADIUS 50.0f
#define TOWER_BASE_RANGE 300.0f

static const uint64_t scrambler_package = UINT64_C(0xA2A2EB28BC511575);

typedef struct SpawnRequest
{
    uint32_t authority, network;
    float pose[16];
    void* context;
    void* options;
} SpawnRequest;
HF_ASSERT_OFFSET(SpawnRequest, context, 0x48);
HF_ASSERT_SIZE(SpawnRequest, 0x58);

typedef struct EntityDescriptor
{
    uint64_t resource;
    uint32_t entity, unit, network;
} EntityDescriptor;

typedef struct AreaIndex
{
    uint64_t resource;
    uint32_t record, unused;
} AreaIndex;
HF_ASSERT_SIZE(AreaIndex, 16);

typedef struct Pair
{
    /* The game can retain the spawn context until this particular mount is gone. */
    _Alignas(16) uint8_t context[0x8A0];
    uint32_t tower, mount, unit;
    int confirmed, removing, refused, waiting_position, waiting_descriptor;
} Pair;

typedef struct Manager
{
    uintptr_t descriptors, enabled;
    uint32_t count;
} Manager;

static struct
{
    uint32_t* (*spawn)(uint32_t*, uint64_t, SpawnRequest*);
    const void* (*describe)(uint32_t);
    uint8_t (*unit_loaded)(uint64_t, uint64_t);
    const float* (*position)(uint32_t, int32_t);
    void (*remove)(void*, uint32_t);
    void (*request_package)(uintptr_t, const uint64_t*, uint32_t);
    int (*package_loaded)(uint64_t);
    uintptr_t game, exe;
} native;

static Pair pairs[MAX_TOWERS];
static uint64_t tower_mount;
static uintptr_t tracked_world, held_system, mount_radius_address;
static uint64_t next_poll, next_pulse, requested_at;
static uint32_t pulse_rng;
static unsigned pulse_towers;
static float mount_radius;
static const char *last_scan, *last_range, *last_wait;
static int bind_failed, capacity_reported;

static int Pin(HfMod* mod, uintptr_t address, const char* name, const char* pattern)
{
    const HfApi* api = HF_API(mod);
    if (api->code_matches(address, pattern)) return 1;
    api->log(mod, "Jammer: %s does not match the reviewed build.", name);
    return 0;
}

static int Bind(HfMod* mod)
{
    const HfApi* api = HF_API(mod);
    const uintptr_t game = api->module_base("game.dll", NULL);
    const uintptr_t exe = api->module_base("helldivers2.exe", NULL);
    if (!game || !exe)
    {
        api->log(mod, "Jammer: game modules are unavailable.");
        return 0;
    }
    if (!Pin(mod, game + 0xFD9710, "RequestEntitySpawn", "4C 8B DC 49 89 5B 10 49 89 73 20 57 48 81 EC A0 00 00 00") ||
        !Pin(mod, game + 0xFD9D40, "EntityDescriptor", "48 83 EC 08 3B 0D 02 9F 4A 02 0F 84 9B 00 00 00") ||
        !Pin(mod, game + 0xFDC310, "RemoveEntity", "48 89 5C 24 08 57 48 83 EC 30 3B 15 4C 82 4A 02") ||
        !Pin(mod, exe + 0x321930, "CanGetResource", "48 83 EC 28 48 89 4C 24 38 4C 8D 44 24 30 48 8B 0D C3 E8 6E 01") ||
        !Pin(mod, exe + 0x1FD190, "UnitNodeWorldPosition", "40 53 48 83 EC 20 48 63 DA E8 22 07 EA FF 48 8B C8") ||
        !Pin(mod, game + 0x51992A, "blocker manager", "48 8B 1D 37 CC E0 02 48 8B F9 44 8B") ||
        !Pin(mod, game + 0xA10987, "scramble manager", "48 8B 1D 22 5B 91 02 8B C8 49 8B 43 68") ||
        !Pin(mod, game + 0x4F4C67, "scramble settings", "48 8B 0D 2A 73 F7 02 44 8B C0 41 83 E0 07 45 33 C9 45 8B D1 4C 8B 99 08 25 F1 00") ||
        !Pin(mod, game + 0x12FE350, "package request", "45 85 C0 0F 84 75 01 00 00 41 56 41 57 48 83 EC 38 48 89 5C 24 50 4C 8B FA 48 89 6C 24 58 4C 8B F1") ||
        !Pin(mod, exe + 0x321330, "package residency", "48 83 EC 28 48 8B 05 CD EE 6E 01 48 8B D1 48 8B 88 00 04 00 00 48 8B 89 08 02 00 00 E8 2F C7 2E 00") ||
        !Pin(mod, exe + 0x60DA80, "package list", "48 89 5C 24 08 48 89 74 24 10 48 89 7C 24 18 8B B9 80 00 00 00"))
        return 0;

    native.spawn = (uint32_t* (*)(uint32_t*, uint64_t, SpawnRequest*))(game + 0xFD9710);
    native.describe = (const void* (*)(uint32_t))(game + 0xFD9D40);
    native.remove = (void (*)(void*, uint32_t))(game + 0xFDC310);
    native.unit_loaded = (uint8_t (*)(uint64_t, uint64_t))(exe + 0x321930);
    native.position = (const float* (*)(uint32_t, int32_t))(exe + 0x1FD190);
    native.request_package = (void (*)(uintptr_t, const uint64_t*, uint32_t))(game + 0x12FE350);
    native.package_loaded = (int (*)(uint64_t))(exe + 0x321330);
    native.game = game;
    native.exe = exe;
    return 1;
}

static void Report(HfMod* mod, const char** last, const char* why)
{
    if (why && why != *last) HF_API(mod)->log(mod, "Jammer: %s", why);
    *last = why;
}

static int Ptr(const HfApi* api, uintptr_t address, uintptr_t* out)
{
    return !api->read(address, out, sizeof *out) && *out;
}

static int ReadManager(const HfApi* api, uintptr_t cell, Manager* out)
{
    uintptr_t address;
    return Ptr(api, cell, &address) &&
        !api->read(address + 0xC, &out->count, sizeof out->count) && out->count <= 4096 &&
        (!out->count || (Ptr(api, address + 0x30, &out->descriptors) && Ptr(api, address + 0x40, &out->enabled)));
}

static int ReadActive(const HfApi* api, const Manager* manager, uint32_t i, EntityDescriptor* out)
{
    uintptr_t row;
    uint8_t enabled;
    memset(out, 0, sizeof *out);
    if (api->read(manager->enabled + i, &enabled, sizeof enabled)) return 0;
    if (!enabled) return 1;
    if (api->read(manager->descriptors + i * sizeof row, &row, sizeof row)) return 0;
    return row && !api->read(row, out, sizeof *out);
}

static const char* ScanTowers(const HfApi* api, EntityDescriptor* towers, unsigned* count)
{
    Manager manager;
    if (!ReadManager(api, native.game + 0x3326568, &manager)) return "blocker manager unavailable.";
    *count = 0;
    for (uint32_t i = 0; i < manager.count; ++i)
    {
        EntityDescriptor tower;
        if (!ReadActive(api, &manager, i, &tower)) return "blocker scan incomplete; retaining existing pairs.";
        if (tower.resource != JAMMER_TOWER || !tower.entity || tower.entity == UINT32_MAX) continue;
        if (*count == MAX_TOWERS) return "too many active towers; retaining existing pairs.";
        towers[(*count)++] = tower;
    }
    return NULL;
}

static float TowerRange(unsigned count)
{
    const unsigned additional = count > 1 ? count - 1 : 0;
    return TOWER_BASE_RANGE + (TOWER_BASE_RANGE / 5.0f) * additional;
}

static float PulseRadius(float cap, uint32_t roll)
{
    const float sample = (float)(roll >> 8) * (1.0f / (1u << 24));
    /* A triangular draw with its peak at the minimum makes longer pulses rarer. */
    return BLOCKER_MIN_RADIUS + (cap - BLOCKER_MIN_RADIUS) * (1.0f - sqrtf(1.0f - sample));
}

static void PulseBlocker(HfMod* mod, uint64_t now, unsigned count)
{
    if (!count)
    {
        if (next_pulse)
        {
            const HfField radius = HF_FIELD(StratagemBlocker, radius);
            HF_API(mod)->set_live(mod, JAMMER_TOWER, &radius, NULL, 0);
            next_pulse = 0;
        }
        pulse_towers = 0;
        return;
    }
    if (now >= next_pulse)
    {
        const uint64_t late = next_pulse ? (now - next_pulse) % PULSE_INTERVAL_MS : 0;
        next_pulse = now + PULSE_INTERVAL_MS - late;
        if (!pulse_rng)
        {
            pulse_rng = (uint32_t)now ^ GetCurrentProcessId();
            if (!pulse_rng) pulse_rng = 1;
        }
        pulse_rng ^= pulse_rng << 13;
        pulse_rng ^= pulse_rng >> 17;
        pulse_rng ^= pulse_rng << 5;
    }
    else if (count == pulse_towers) return;

    /* A count change rescales the same roll without restarting the pulse. */
    pulse_towers = count;
    const float radius = PulseRadius(TowerRange(count), pulse_rng);
    hf_live(mod, JAMMER_TOWER, StratagemBlocker, radius, HF_F32(radius), 0);
}

static int RegisteredMount(const HfApi* api, uintptr_t world)
{
    uintptr_t types;
    if (!Ptr(api, world + 0xF12EA0, &types)) return 0;
    for (unsigned i = 0; i < 4096; ++i)
    {
        const uintptr_t row = types + ((tower_mount + i) & 4095) * 32;
        uint64_t resource;
        uint32_t short_id;
        if (api->read(row, &resource, sizeof resource) || !resource) return 0;
        if (resource == tower_mount)
            return !api->read(row + 0x18, &short_id, sizeof short_id) && short_id != UINT32_MAX;
    }
    return 0;
}

static const char* MountRadius(HfMod* mod, uintptr_t world, unsigned count)
{
    const HfApi* api = HF_API(mod);
    uintptr_t table;
    AreaIndex index[8];
    uint32_t record = UINT32_MAX;
    int has_base = 0;
    if (!Ptr(api, world + 0xF12508, &table) || api->read(table, index, sizeof index))
        return "scramble settings unavailable.";
    for (unsigned i = 0; i < 8; ++i)
    {
        if (index[i].resource == tower_mount) record = index[i].record;
        if (index[i].resource == SCRAMBLER_MOUNT) has_base = 1;
    }
    /* The four vanilla records precede any loader-owned copies. Never write a shared radius. */
    if (!has_base || record < 4 || record >= 4 + 512) return "tower mount did not get a private scramble record.";
    for (unsigned i = 0; i < 8; ++i)
        if (index[i].resource && index[i].resource != tower_mount && index[i].record == record)
            return "tower mount shares its scramble record.";

    const uintptr_t address = table + sizeof index + (size_t)record * 28 + 12;
    float radius;
    const float wanted = TowerRange(count);
    if (api->read(address, &radius, sizeof radius)) return "tower mount radius unreadable.";
    if (radius != wanted)
    {
        if (radius != 150.0f && (address != mount_radius_address || radius != mount_radius))
            return "tower mount radius has an unexpected value.";
        if (api->write(address, &wanted, sizeof wanted)) return "tower mount radius could not be updated.";
        api->log(mod, "Jammer: %u active towers; tower scramble radius %.0f m.", count, wanted);
    }
    mount_radius_address = address;
    mount_radius = wanted;
    return NULL;
}

static const char* Preload(HfMod* mod, uint64_t now)
{
    const HfApi* api = HF_API(mod);
    uintptr_t system, entries, engine, manager, resources;
    uint32_t count;
    if (!Ptr(api, native.exe + 0x1A10208, &engine) || !Ptr(api, engine + 0x400, &manager) ||
        !Ptr(api, manager + 0x208, &resources) || api->read(resources + 0x80, &count, sizeof count) ||
        count > 8192 || (count && !Ptr(api, resources + 0x88, &entries)) ||
        !Ptr(api, native.game + 0x347CEB0, &system)) return "waiting for the package system.";
    if (held_system != system)
    {
        uint32_t capacity, used = 0;
        if (!Ptr(api, system, &entries) || api->read(system + 8, &capacity, sizeof capacity) ||
            capacity < 16 || capacity > 65536 || (capacity & (capacity - 1)))
            return "package reference map unavailable.";
        /* The native request has no full-table fallback. Leave the same margin as the loader. */
        uint64_t rows[128][2];
        for (uint32_t i = 0; i < capacity;)
        {
            const uint32_t n = capacity - i < 128 ? capacity - i : 128;
            if (api->read(entries + i * sizeof rows[0], rows, n * sizeof rows[0]))
                return "package reference map unreadable.";
            for (uint32_t j = 0; j < n; ++j) used += rows[j][0] != 0;
            i += n;
        }
        if (used >= capacity * 3 / 4) return "scrambler preload deferred; package reference map is at least 75% full.";
        native.request_package(system, &scrambler_package, 1);
        held_system = system;
        requested_at = now;
        api->log(mod, "Jammer: requested scrambler package %016llX.", (unsigned long long)scrambler_package);
    }
    if (!native.package_loaded(scrambler_package) || !native.unit_loaded(UNIT_RESOURCE_TYPE, SCRAMBLER_UNIT))
        return now - requested_at >= 90000 ? "scrambler assets still not ready after 90 seconds; not spawning." :
            "waiting for the scrambler package and unit.";
    return NULL;
}

static int Describe(const HfApi* api, uint32_t entity, EntityDescriptor* out)
{
    if (!entity || entity == UINT32_MAX) return 0;
    const void* row = native.describe(entity);
    if (!row) return 0;
    if (api->read((uintptr_t)row, out, sizeof *out)) return -1;
    return out->entity == entity && out->resource;
}

static int Matches(const EntityDescriptor* descriptor, const Pair* pair)
{
    return descriptor->resource == tower_mount && descriptor->unit == pair->unit;
}

static int AreaActive(const HfApi* api, uint32_t mount);

static void Retire(HfMod* mod, uintptr_t world, Pair* pair, int active)
{
    const HfApi* api = HF_API(mod);
    if (!pair->mount) return;
    EntityDescriptor descriptor;
    const int found = Describe(api, pair->mount, &descriptor);
    if (found < 0)
    {
        if (pair->waiting_descriptor != 1)
            api->log(mod, "Jammer: mount %u's descriptor is unreadable; retaining its pair.", pair->mount);
        pair->waiting_descriptor = 1;
        return;
    }
    if (!pair->confirmed)
    {
        if (!found || descriptor.resource != tower_mount || !descriptor.unit || descriptor.unit == UINT32_MAX)
        {
            const int why = found && descriptor.resource != tower_mount ? 2 : 1;
            if (pair->waiting_descriptor != why)
            {
                if (why == 2)
                    api->log(mod, "Jammer: mount %u currently names entity type %016llX; waiting to confirm it.",
                        pair->mount, (unsigned long long)descriptor.resource);
                else api->log(mod, "Jammer: waiting for tower %u mount %u's descriptor and unit.", pair->tower, pair->mount);
            }
            pair->waiting_descriptor = why;
            return;
        }
        pair->unit = descriptor.unit;
        pair->confirmed = 1;
        if (descriptor.network != LOCAL_NETWORK_ID)
            api->log(mod, "Jammer: mount %u has network ID %u; removal requires local authority.",
                pair->mount, descriptor.network);
        api->log(mod, "Jammer: tower %u paired with mount %u; %s.", pair->tower, pair->mount,
            AreaActive(api, pair->mount) ? "scramble area active" : "area not confirmed active");
    }
    else if (!found || !Matches(&descriptor, pair))
    {
        api->log(mod, "Jammer: tower %u mount %u is gone.", pair->tower, pair->mount);
        pair->mount = pair->unit = 0;
        pair->confirmed = pair->removing = pair->waiting_descriptor = 0;
        return;
    }
    pair->waiting_descriptor = 0;
    if (!active && pair->removing != 1)
    {
        if (api->is_authority(mod, pair->mount) != 1)
        {
            if (!pair->removing) api->log(mod, "Jammer: waiting to confirm ownership of mount %u.", pair->mount);
            pair->removing = -1;
            return;
        }
        pair->removing = 1;
        native.remove((void*)world, pair->mount);
        api->log(mod, "Jammer: tower %u removal requested for mount %u.", pair->tower, pair->mount);
    }
}

static const EntityDescriptor* FindTower(const EntityDescriptor* towers, unsigned count, uint32_t entity)
{
    for (unsigned i = 0; i < count; ++i)
        if (towers[i].entity == entity) return &towers[i];
    return NULL;
}

static int AreaActive(const HfApi* api, uint32_t mount)
{
    Manager manager;
    if (!ReadManager(api, native.game + 0x33264B0, &manager)) return 0;
    for (uint32_t i = 0; i < manager.count; ++i)
    {
        EntityDescriptor descriptor;
        if (!ReadActive(api, &manager, i, &descriptor)) return 0;
        if (descriptor.entity == mount && descriptor.resource == tower_mount) return 1;
    }
    return 0;
}

static void Spawn(HfMod* mod, const EntityDescriptor* tower, Pair* pair)
{
    const HfApi* api = HF_API(mod);
    float p[3];
    const float* root = tower->unit && tower->unit != UINT32_MAX ? native.position(tower->unit, 0) : NULL;
    if (!root || api->read((uintptr_t)root, p, sizeof p) ||
        !isfinite(p[0]) || !isfinite(p[1]) || !isfinite(p[2]))
    {
        if (!pair->waiting_position) api->log(mod, "Jammer: waiting for tower %u's root position.", tower->entity);
        pair->waiting_position = 1;
        return;
    }
    pair->waiting_position = 0;

    /* Every modded peer mirrors the replicated tower state; this mount is never sent over the network. */
    SpawnRequest request = {1, LOCAL_NETWORK_ID, {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0,
        p[0], p[1], p[2], 1}, pair->context, NULL};
    memset(pair->context, 0, sizeof pair->context);
    uint32_t entity = 0;
    native.spawn(&entity, tower_mount, &request);
    if (!entity || entity == UINT32_MAX || entity == tower->entity)
    {
        pair->refused = 1;
        api->log(mod, "Jammer: tower %u spawn returned invalid mount ID %u.", tower->entity, entity);
        return;
    }
    pair->mount = entity;
    pair->unit = 0;
    pair->confirmed = pair->removing = pair->waiting_descriptor = 0;
    api->log(mod, "Jammer: tower %u requested mount %u at (%.2f, %.2f, %.2f).", tower->entity, entity,
        p[0], p[1], p[2]);
}

static const char* SpawnReady(HfMod* mod, uintptr_t world, uint64_t now)
{
    const HfApi* api = HF_API(mod);
    if (!RegisteredMount(api, world)) return "tower mount is not registered in this world.";
    static const uint8_t zero[0x8A0];
    uint8_t defaults[sizeof zero];
    if (api->read(world + 0xF3EF28, defaults, sizeof defaults) || memcmp(defaults, zero, sizeof defaults))
        return "world spawn context is not the reviewed one.";
    return Preload(mod, now);
}

static void Tick(HfMod* mod, float dt, void* user)
{
    (void)dt;
    (void)user;
    const HfApi* api = HF_API(mod);
    const uint64_t now = GetTickCount64();
    if (now < next_poll) return;
    next_poll = now + 100;

    const uintptr_t world = (uintptr_t)hf_global_EntityManager(mod);
    if (world != tracked_world)
    {
        PulseBlocker(mod, now, 0);
        memset(pairs, 0, sizeof pairs);
        capacity_reported = 0;
        last_scan = last_range = last_wait = NULL;
        tracked_world = world;
    }
    if (!world) return;

    EntityDescriptor towers[MAX_TOWERS];
    unsigned count = 0;
    if (api->game_state(mod) == HF_STATE_MISSION)
    {
        if (bind_failed || (!native.game && (bind_failed = !Bind(mod)))) return;
        const char* why = ScanTowers(api, towers, &count);
        Report(mod, &last_scan, why);
        if (why) return;
    }

    PulseBlocker(mod, now, count);
    if (next_pulse && next_pulse < next_poll) next_poll = next_pulse;
    const char* range_error = count || mount_radius > TOWER_BASE_RANGE ? MountRadius(mod, world, count) : NULL;
    Report(mod, &last_range, range_error);
    for (unsigned i = 0; i < MAX_TOWERS; ++i)
    {
        Pair* pair = &pairs[i];
        if (!pair->tower) continue;
        const int active = FindTower(towers, count, pair->tower) != NULL;
        Retire(mod, world, pair, active);
        if (!active && !pair->mount) pair->tower = 0;
    }
    if (range_error) return;

    int checked = 0, ready = 0;
    for (unsigned i = 0; i < count; ++i)
    {
        Pair* pair = NULL;
        for (unsigned j = 0; j < MAX_TOWERS; ++j)
        {
            if (pairs[j].tower == towers[i].entity) { pair = &pairs[j]; break; }
            if (!pair && !pairs[j].tower) pair = &pairs[j];
        }
        if (!pair)
        {
            if (!capacity_reported) api->log(mod, "Jammer: waiting for a free tower pair slot.");
            capacity_reported = 1;
            continue;
        }
        if (!pair->tower)
        {
            pair->tower = towers[i].entity;
            pair->refused = 0;
            pair->waiting_position = 0;
        }
        if (pair->mount || pair->refused) continue;
        if (!checked)
        {
            const char* why = SpawnReady(mod, world, now);
            Report(mod, &last_wait, why);
            ready = why == NULL;
            checked = 1;
        }
        if (ready) Spawn(mod, &towers[i], pair);
    }
}

HF_MOD_EXPORT int hellforge_mod_init(const HfApi* api, HfMod* mod)
{
    if (api->version < 16 || strcmp(api->build_id(), "25480438"))
    {
        api->log(mod, "Jammer: requires SDK 16 and game build 25480438.");
        return 1;
    }
    static const HfEntity mount = {.size = sizeof mount, .base = SCRAMBLER_MOUNT,
        .name = "jedsdead/jammer_overhaul/tower_scrambler", .own_all = 1};
    tower_mount = api->add_entity(mod, &mount);
    if (!tower_mount || hf_on_game_thread(mod, Tick, NULL) ||
        hf_set(mod, JAMMER_TOWER, StratagemBlocker, radius, HF_F32(BLOCKER_MIN_RADIUS)))
    {
        api->log(mod, "Jammer: could not register the tower mount, game-thread callback, or 50 m blocker edit.");
        return 1;
    }
    api->log(mod, "Jammer: 50-300 m hard-block pulse and 300 m scramble; both caps gain 60 m per additional active tower.");
    return 0;
}
