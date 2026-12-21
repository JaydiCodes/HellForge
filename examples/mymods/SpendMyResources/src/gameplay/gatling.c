#include <math.h>

enum {
    GATLING_AIM = 0x853BF0, GATLING_SEARCH = 0x8D6380,
    GATLING_VALID_TARGET = 0x8858A0, GATLING_ENTITY_DESCRIPTOR = 0xFD9D40,
    GATLING_HEALTH_SETTINGS = 0x507920, GATLING_ACTIVATE = 0x6ABDB0, GATLING_SPAWN = 0xFDC140,
    GATLING_FACTIONS = 0x3326CB8, GATLING_ENGINE_API = 0x3326308,
    GATLING_UNIT_POSITION = 0x1FD190, GATLING_UNIT_ALIVE = 0x1FEEB0,
    GATLING_FACTION_ENTRIES = 0xE030, GATLING_FACTION_LIMIT = 2048,
    GATLING_STRIKE_LIMIT = 32, GATLING_BARRAGE_LIMIT = 4096,
    GATLING_RECORD_STRIDE = 0x70, GATLING_RECORD_AIM = 0x14
};
static const uint64_t kGatlingPayload = UINT64_C(0x2F257B91037AC421);

typedef float* (*GatlingAimFn)(void* manager, float* out, uint32_t index, float scatter);
typedef uint32_t (*GatlingSearchFn)(uint32_t radius, uint32_t* indices, uint32_t capacity,
    const float* center, float distance, uint32_t factions, uint32_t exclude, const void* cone);
typedef const float* (*GatlingPositionFn)(uint32_t unit, int32_t node);
typedef uint8_t (*GatlingAliveFn)(uint32_t unit);

typedef struct GatlingDescriptor {
    uint64_t resource;
    uint32_t entity, unit, network, flags;
} GatlingDescriptor;
HF_ASSERT_OFFSET(GatlingDescriptor, entity, 8);
HF_ASSERT_OFFSET(GatlingDescriptor, network, 0x10);
HF_ASSERT_SIZE(GatlingDescriptor, 0x18);

typedef struct GatlingStrike {
    uint32_t entity, network, target;
    float beacon[3], aim[3];
    uint64_t aim_time;
    int aiming;
} GatlingStrike;
typedef struct GatlingObservation {
    float beacon[3];
    int captured;
} GatlingObservation;
typedef struct GatlingTarget {
    uint32_t entity, size;
    float position[3];
    double distance_squared;
} GatlingTarget;

static HfMod* gatling_mod;
static GatlingAimFn gatling_aim;
static GatlingSearchFn gatling_search;
static HfFn_IsValidTarget gatling_valid_target;
static HfFn_EntityDescriptor gatling_descriptor;
static HfFn_HealthSettings gatling_health_settings;
static GatlingPositionFn gatling_position;
static GatlingAliveFn gatling_alive;
static HfFn_ActivateStratagemBeacon gatling_activate;
static HfFn_SpawnEntity gatling_spawn;
static int gatling_listening;
static _Thread_local GatlingObservation* gatling_observation;
static _Thread_local int gatling_aiming;
static SRWLOCK gatling_lock = SRWLOCK_INIT;
static GatlingStrike gatling_strikes[GATLING_STRIKE_LIMIT];
static float gatling_radius, gatling_speed;
static int gatling_heavy;
static volatile LONG gatling_warnings, gatling_aim_busy;

static int GatlingEnabled(void)
{
    AcquireSRWLockShared(&gatling_lock);
    int enabled = gatling_radius > 0;
    ReleaseSRWLockShared(&gatling_lock);
    return enabled;
}

static void GatlingWarning(LONG flag, const char* message)
{
    if (!(InterlockedOr(&gatling_warnings, flag) & flag))
        HF_API(gatling_mod)->log(gatling_mod, "Gatling targeting: %s", message);
}

static int GatlingFinite(const float position[3])
{
    return isfinite(position[0]) && isfinite(position[1]) && isfinite(position[2]);
}

static int GatlingClock(HfMod* mod, uint64_t* now)
{
    const HfApi* api = HF_API(mod);
    if (api->size < offsetof(HfApi, global) + sizeof api->global || !api->global) return 0;
    const HfClock* clock = hf_global_Clock(mod);
    return clock && !api->read((uintptr_t)clock + offsetof(HfClock, now), now, sizeof *now);
}

static int GatlingScene(const HfApi* api)
{
    uintptr_t engine, scene, position, alive;
    return game_base && !api->read(game_base + GATLING_ENGINE_API, &engine, sizeof engine) && engine &&
        !api->read(engine + 0x18, &scene, sizeof scene) && scene &&
        !api->read(scene + 0x88, &position, sizeof position) &&
        !api->read(scene + 0x720, &alive, sizeof alive) &&
        position == (uintptr_t)gatling_position && alive == (uintptr_t)gatling_alive;
}

static int ReviewedGatlingRow(const HfApi* api)
{
    HfStratagemSettings row;
    uint64_t payload;
    return game_base && api->code_matches(game_base + EXTRA_TABLE_LEA, "4C 8D 05") &&
        ExtraRow(api, HF_STRATAGEM_ORBITAL_GATLING_BARRAGE, &row) && row.delivery == DELIVERY_BARRAGE &&
        !row.origin_type && !row.call_in_type && row.payload_count == 1 && row.payload &&
        !api->read((uintptr_t)row.payload, &payload, sizeof payload) && payload == kGatlingPayload;
}

static int GatlingAvailable(HfMod* mod)
{
    const HfApi* api = HF_API(mod);
    uintptr_t factions;
    uint64_t now;
    return api->write && gatling_listening && gatling_aim && gatling_activate && gatling_spawn &&
        ReviewedGatlingRow(api) && GatlingScene(api) && GatlingClock(mod, &now) &&
        !api->read(game_base + GATLING_FACTIONS, &factions, sizeof factions) && factions;
}

static void StartGatling(float radius, float speed, int heavy)
{
    AcquireSRWLockExclusive(&gatling_lock);
    memset(gatling_strikes, 0, sizeof gatling_strikes);
    gatling_radius = radius;
    gatling_speed = speed;
    gatling_heavy = heavy;
    InterlockedExchange(&gatling_warnings, 0);
    ReleaseSRWLockExclusive(&gatling_lock);
}

static void FinishGatling(void)
{
    AcquireSRWLockExclusive(&gatling_lock);
    gatling_radius = 0;
    gatling_speed = 0;
    gatling_heavy = 0;
    memset(gatling_strikes, 0, sizeof gatling_strikes);
    ReleaseSRWLockExclusive(&gatling_lock);
}

static int GatlingSameEntity(const HfApi* api, const GatlingStrike* strike)
{
    const uint8_t* address = gatling_descriptor(strike->entity);
    GatlingDescriptor descriptor;
    return address && !api->read((uintptr_t)address, &descriptor, sizeof descriptor) &&
        descriptor.resource == kGatlingPayload && descriptor.entity == strike->entity &&
        descriptor.network == strike->network && (descriptor.flags & 1);
}

static int GatlingRemember(uint32_t entity, uint32_t network, const float beacon[3])
{
    const HfApi* api = HF_API(gatling_mod);
    int added = 0;
    AcquireSRWLockExclusive(&gatling_lock);
    if (gatling_radius > 0)
        for (size_t i = 0; i < GATLING_STRIKE_LIMIT; ++i)
        {
            GatlingStrike* strike = &gatling_strikes[i];
            if (strike->entity && GatlingSameEntity(api, strike)) continue;
            *strike = (GatlingStrike){.entity = entity, .network = network, .target = UINT32_MAX};
            memcpy(strike->beacon, beacon, sizeof strike->beacon);
            added = 1;
            break;
        }
    ReleaseSRWLockExclusive(&gatling_lock);
    if (!added)
        GatlingWarning(1, "barrage tracking is full or the upgrade ended; native aim is retained.");
    return added;
}

static void GatlingForget(uint32_t entity)
{
    AcquireSRWLockExclusive(&gatling_lock);
    for (size_t i = 0; i < GATLING_STRIKE_LIMIT; ++i)
        if (gatling_strikes[i].entity == entity) gatling_strikes[i] = (GatlingStrike){0};
    ReleaseSRWLockExclusive(&gatling_lock);
}

static uint64_t GatlingObserveSpawn(void* manager, uint32_t entity, uint64_t resource, const uint8_t* info,
    uint64_t s5, uint64_t s6)
{
    const uint64_t result = gatling_spawn(manager, entity, resource, info, s5, s6);
    GatlingObservation* observed = gatling_observation;
    if (resource == kGatlingPayload && entity && entity != UINT32_MAX) GatlingForget(entity);
    if (observed && resource == kGatlingPayload && entity && entity != UINT32_MAX && info)
    {
        const HfApi* api = HF_API(gatling_mod);
        uint8_t authority;
        if (!api->read((uintptr_t)info, &authority, sizeof authority) && authority)
        {
            const uint8_t* address = gatling_descriptor(entity);
            GatlingDescriptor descriptor;
            if (address && !api->read((uintptr_t)address, &descriptor, sizeof descriptor) &&
                descriptor.resource == kGatlingPayload && descriptor.entity == entity && (descriptor.flags & 1))
                observed->captured |= GatlingRemember(entity, descriptor.network, observed->beacon);
            else
                GatlingWarning(64, "the spawned barrage has no reviewed local descriptor; native aim is retained.");
        }
    }
    return result;
}

static uint64_t GatlingObserveActivation(void* manager, int32_t element, uint32_t thrower, const float* position,
    void* record, uint32_t type, uint64_t s7, uint64_t s8, uint64_t s9, uint64_t s10)
{
    HfMod* mod = gatling_mod;
    const HfApi* api = HF_API(mod);
    if (!GatlingEnabled() || gatling_observation || type != HF_STRATAGEM_ORBITAL_GATLING_BARRAGE ||
        api->game_state(mod) != HF_STATE_MISSION)
        return gatling_activate(manager, element, thrower, position, record, type, s7, s8, s9, s10);

    uint32_t avatar, version;
    const char* reason = ReadLocalFollowupAvatar(mod, thrower, &avatar, &version);
    GatlingObservation observed = {0};
    if (!reason && (!position || api->read((uintptr_t)position, observed.beacon, sizeof observed.beacon) ||
        !GatlingFinite(observed.beacon))) reason = "invalid beacon position";
    if (!reason && !ReviewedGatlingRow(api)) reason = "the delivery no longer matches the reviewed Gatling";
    if (reason)
    {
        api->log(mod, "Gatling targeting skipped: %s.", reason);
        return gatling_activate(manager, element, thrower, position, record, type, s7, s8, s9, s10);
    }

    /* Pair the payload with this local beacon during the native activation, not with nearby players' barrages. */
    gatling_observation = &observed;
    const uint64_t result = gatling_activate(manager, element, thrower, position, record, type, s7, s8, s9, s10);
    gatling_observation = NULL;
    if (!observed.captured)
        api->log(mod, "Gatling targeting: no local barrage spawned for this beacon; native aim is retained.");
    return result;
}

static int GatlingTracked(uint32_t entity, uint32_t network, float beacon[3], float* radius, int* heavy)
{
    int found = 0;
    AcquireSRWLockShared(&gatling_lock);
    for (size_t i = 0; gatling_radius > 0 && i < GATLING_STRIKE_LIMIT; ++i)
        if (gatling_strikes[i].entity == entity && gatling_strikes[i].network == network)
        {
            memcpy(beacon, gatling_strikes[i].beacon, sizeof gatling_strikes[i].beacon);
            *radius = gatling_radius;
            *heavy = gatling_heavy;
            found = 1;
            break;
        }
    ReleaseSRWLockShared(&gatling_lock);
    return found;
}

static int GatlingChoose(const float beacon[3], float radius, int heavy, GatlingTarget* best)
{
    const HfApi* api = HF_API(gatling_mod);
    uintptr_t factions;
    if (!GatlingScene(api) || api->read(game_base + GATLING_FACTIONS, &factions, sizeof factions) || !factions)
    {
        GatlingWarning(2, "the native faction or scene manager is unavailable; native aim is retained.");
        return 0;
    }
    uint32_t indices[GATLING_FACTION_LIMIT];
    const uint32_t count = gatling_search((uint32_t)radius, indices, GATLING_FACTION_LIMIT, beacon,
        radius, UINT32_C(0xFFFFFFDE), 0, NULL);
    if (count > GATLING_FACTION_LIMIT)
    {
        GatlingWarning(4, "the native enemy search returned too many entries; native aim is retained.");
        return 0;
    }

    int found = 0;
    const double limit = (double)radius * radius;
    for (uint32_t i = 0; i < count; ++i)
    {
        uint32_t entry[2];
        if (indices[i] >= GATLING_FACTION_LIMIT ||
            api->read(factions + GATLING_FACTION_ENTRIES + (uintptr_t)indices[i] * sizeof entry, entry, sizeof entry))
        {
            GatlingWarning(8, "the native enemy search returned an invalid entry; native aim is retained.");
            return 0;
        }
        const uint32_t entity = entry[0], mask = entry[1];
        if (!entity || entity == UINT32_MAX || !(mask & UINT32_C(0xFFFFFFDE)) || (mask & 1) ||
            !gatling_valid_target(NULL, entity, NULL)) continue;
        const uint8_t* address = gatling_descriptor(entity);
        GatlingDescriptor descriptor;
        if (!address || api->read((uintptr_t)address, &descriptor, sizeof descriptor) ||
            descriptor.entity != entity || EnemyIndex(descriptor.resource) < 0 || !descriptor.unit ||
            !gatling_alive(descriptor.unit)) continue;
        const void* settings = gatling_health_settings((void*)address);
        uint32_t size;
        if (!settings || api->read((uintptr_t)settings + 0x28, &size, sizeof size) || size > 3) continue;
        if (found && (heavy ? size < best->size : size > best->size)) continue;
        const float* position = gatling_position(descriptor.unit, 0);
        float at[3];
        if (!position || api->read((uintptr_t)position, at, sizeof at) || !GatlingFinite(at)) continue;
        const double x = (double)at[0] - beacon[0], y = (double)at[1] - beacon[1], z = (double)at[2] - beacon[2];
        const double distance = x * x + y * y + z * z;
        if (distance > limit || (found && size == best->size && distance >= best->distance_squared)) continue;
        *best = (GatlingTarget){.entity = entity, .size = size, .distance_squared = distance};
        memcpy(best->position, at, sizeof best->position);
        found = 1;
    }
    return found;
}

static int GatlingFollow(uint32_t entity, uint32_t network, const GatlingTarget* target,
    int valid, uint64_t now, float aim[3])
{
    const uint32_t selected = target ? target->entity : 0;
    int changed = 0, tracked = 0, reversed = 0;
    AcquireSRWLockExclusive(&gatling_lock);
    for (size_t i = 0; i < GATLING_STRIKE_LIMIT; ++i)
        if (gatling_strikes[i].entity == entity && gatling_strikes[i].network == network)
        {
            GatlingStrike* strike = &gatling_strikes[i];
            changed = strike->target != selected;
            strike->target = selected;
            if (!target || !valid)
                strike->aiming = 0;
            else if (strike->aiming && now < strike->aim_time)
            {
                strike->aiming = 0;
                reversed = 1;
            }
            else
            {
                if (!strike->aiming)
                    memcpy(strike->aim, target->position, sizeof strike->aim);
                else
                {
                    const double x = (double)target->position[0] - strike->aim[0];
                    const double y = (double)target->position[1] - strike->aim[1];
                    const double z = (double)target->position[2] - strike->aim[2];
                    const double distance = sqrt(x * x + y * y + z * z);
                    const double step = (double)gatling_speed * (double)(now - strike->aim_time) / 1000000.0;
                    if (distance <= step)
                        memcpy(strike->aim, target->position, sizeof strike->aim);
                    else
                    {
                        strike->aim[0] += (float)(x * step / distance);
                        strike->aim[1] += (float)(y * step / distance);
                        strike->aim[2] += (float)(z * step / distance);
                    }
                }
                strike->aim_time = now;
                strike->aiming = 1;
                memcpy(aim, strike->aim, sizeof strike->aim);
                tracked = 1;
            }
            break;
        }
    ReleaseSRWLockExclusive(&gatling_lock);
    if (reversed)
        GatlingWarning(1024, "the game clock moved backwards; this shot keeps its native aim.");
    if (changed && target)
        HF_API(gatling_mod)->log(gatling_mod, "Gatling barrage %u targets enemy %u (size %u, %.1f m from beacon).",
            entity, target->entity, target->size, sqrt(target->distance_squared));
    else if (changed)
        HF_API(gatling_mod)->log(gatling_mod, "Gatling barrage %u found no target; native aim is retained.", entity);
    return tracked;
}

static float* GatlingAim(void* manager, float* out, uint32_t index, float scatter)
{
    if (!GatlingEnabled()) return gatling_aim(manager, out, index, scatter);
    const HfApi* api = HF_API(gatling_mod);
    uintptr_t descriptors, records, descriptor_address;
    uint32_t count;
    GatlingDescriptor descriptor;
    float beacon[3], radius;
    int heavy;
    if (gatling_aiming || !manager || api->read((uintptr_t)manager + 0x20, &count, sizeof count) ||
        count > GATLING_BARRAGE_LIMIT || index >= count ||
        api->read((uintptr_t)manager + 0x48, &descriptors, sizeof descriptors) || !descriptors ||
        api->read((uintptr_t)manager + 0x58, &records, sizeof records) || !records ||
        api->read(descriptors + (uintptr_t)index * sizeof descriptor_address, &descriptor_address,
            sizeof descriptor_address) || !descriptor_address ||
        api->read(descriptor_address, &descriptor, sizeof descriptor) || descriptor.resource != kGatlingPayload ||
        !(descriptor.flags & 1) || !GatlingTracked(descriptor.entity, descriptor.network, beacon, &radius, &heavy))
        return gatling_aim(manager, out, index, scatter);

    GatlingTarget target;
    const int found = GatlingChoose(beacon, radius, heavy, &target);
    if (!found)
    {
        GatlingFollow(descriptor.entity, descriptor.network, NULL, 0, 0, NULL);
        return gatling_aim(manager, out, index, scatter);
    }

    if (InterlockedCompareExchange(&gatling_aim_busy, 1, 0))
    {
        GatlingWarning(16, "overlapping barrage shots; this shot keeps its native aim.");
        return gatling_aim(manager, out, index, scatter);
    }

    const uintptr_t offset = (uintptr_t)index * GATLING_RECORD_STRIDE + GATLING_RECORD_AIM;
    float saved[3], current[3], aim[3];
    uint64_t now;
    if (!GatlingClock(gatling_mod, &now))
    {
        GatlingFollow(descriptor.entity, descriptor.network, &target, 0, 0, NULL);
        InterlockedExchange(&gatling_aim_busy, 0);
        GatlingWarning(512, "the game clock is unavailable; this shot keeps its native aim.");
        return gatling_aim(manager, out, index, scatter);
    }
    if (records > UINTPTR_MAX - offset - sizeof saved ||
        api->read(records + offset, saved, sizeof saved) || !GatlingFinite(saved))
    {
        GatlingFollow(descriptor.entity, descriptor.network, &target, 0, 0, NULL);
        InterlockedExchange(&gatling_aim_busy, 0);
        GatlingWarning(32, "the barrage aim center could not be changed; native aim is retained.");
        return gatling_aim(manager, out, index, scatter);
    }
    if (!GatlingFollow(descriptor.entity, descriptor.network, &target, 1, now, aim))
    {
        InterlockedExchange(&gatling_aim_busy, 0);
        return gatling_aim(manager, out, index, scatter);
    }
    if (api->write(records + offset, aim, sizeof aim))
    {
        GatlingFollow(descriptor.entity, descriptor.network, &target, 0, 0, NULL);
        InterlockedExchange(&gatling_aim_busy, 0);
        GatlingWarning(32, "the barrage aim center could not be changed; native aim is retained.");
        return gatling_aim(manager, out, index, scatter);
    }

    /* The native helper applies scatter and terrain checks around this center. */
    gatling_aiming = 1;
    float* result = gatling_aim(manager, out, index, scatter);
    if (api->read(records + offset, current, sizeof current))
    {
        GatlingWarning(128, "the barrage aim center could not be read back; targeting is disabled.");
        FinishGatling();
    }
    else if (memcmp(current, aim, sizeof current))
    {
        GatlingWarning(256, "another hook changed the barrage aim center; its value is retained.");
        GatlingFollow(descriptor.entity, descriptor.network, &target, 0, 0, NULL);
    }
    else if (api->write(records + offset, saved, sizeof saved))
    {
        GatlingWarning(128, "the barrage aim center could not be restored; targeting is disabled.");
        FinishGatling();
    }
    gatling_aiming = 0;
    InterlockedExchange(&gatling_aim_busy, 0);
    return result;
}

static void InitGatling(HfMod* mod)
{
    const HfApi* api = HF_API(mod);
    const uintptr_t game = api->module_base("game.dll", NULL), exe = api->module_base("helldivers2.exe", NULL);
    if (api->size < offsetof(HfApi, entity_of_network) + sizeof api->entity_of_network ||
        !api->entity_of_network || !api->session || !api->hook || !api->write || !game || !exe ||
        !api->code_matches(game + GATLING_AIM, "48 89 5C 24 20 55 56 57 41 54 41 55 41 56 41 57 48 81 EC D0 01 00 00") ||
        !api->code_matches(game + 0x853C19, "41 8B C0 48 8B EA 48 6B D8 70 48 89 54 24 40 48 03 59 58 48 8B 49 48") ||
        !api->code_matches(game + 0x853C90, "F3 0F 10 43 1C") ||
        !api->code_matches(game + 0x853CC0, "F3 0F 58 53 14") ||
        !api->code_matches(game + 0x853CD8, "F3 0F 58 4B 18") ||
        !api->code_matches(game + 0x852380, "8B D8 49 8B 47 48 48 6B F3 70 4C 6B E3 1C 4C 8B 2C D8 49 03 77 58") ||
        !api->code_matches(game + 0x8526AF, "F3 41 0F 59 46 24 48 8D 95 60 02 00 00 44 8B 44 24 58 49 8B CF 0F 28 D8 E8 24 15 00 00") ||
        !api->code_matches(game + GATLING_SEARCH, "48 8B C4 41 55 41 56 41 57 48 81 EC 40 01 00 00") ||
        !api->code_matches(game + 0x8D667F, "41 85 84 F6 34 E0 00 00") ||
        !api->code_matches(game + 0x5F1171, "48 8B 94 D1 30 E0 00 00") ||
        !api->code_matches(game + 0x5F17BA, "49 8B CD E8 5E 61 F1 FF 8B 70 28") ||
        !api->code_matches(game + GATLING_VALID_TARGET, "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 48 89 7C 24 20") ||
        !api->code_matches(game + GATLING_ENTITY_DESCRIPTOR, "48 83 EC 08 3B 0D 02 9F 4A 02 0F 84 9B 00 00 00") ||
        !api->code_matches(game + GATLING_HEALTH_SETTINGS, "48 83 EC 28 4C 8B D1 48 85 C9 75 07 33 C0 48 83 C4 28 C3") ||
        !api->code_matches(game + GATLING_ACTIVATE, "48 89 5C 24 18 55 56 57 41 54 41 55 41 56 41 57") ||
        !api->code_matches(game + GATLING_SPAWN, "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 48 89 7C 24 20") ||
        !api->code_matches(exe + GATLING_UNIT_POSITION, "40 53 48 83 EC 20 48 63 DA E8 22 07 EA FF 48 8B C8") ||
        !api->code_matches(exe + GATLING_UNIT_ALIVE, "48 83 EC 28 E8 07 EA E9 FF 48 85 C0 0F 95 C0"))
    {
        api->log(mod, "Gatling targeting unavailable: the native targeting layout did not match.");
        return;
    }
    gatling_mod = mod;
    gatling_search = (GatlingSearchFn)(game + GATLING_SEARCH);
    gatling_valid_target = (HfFn_IsValidTarget)(game + GATLING_VALID_TARGET);
    gatling_descriptor = (HfFn_EntityDescriptor)(game + GATLING_ENTITY_DESCRIPTOR);
    gatling_health_settings = (HfFn_HealthSettings)(game + GATLING_HEALTH_SETTINGS);
    gatling_position = (GatlingPositionFn)(exe + GATLING_UNIT_POSITION);
    gatling_alive = (GatlingAliveFn)(exe + GATLING_UNIT_ALIVE);
    gatling_listening = !api->hook(mod, game + GATLING_AIM, (void*)GatlingAim, (void**)&gatling_aim) &&
        !api->hook(mod, game + GATLING_SPAWN, (void*)GatlingObserveSpawn, (void**)&gatling_spawn) &&
        !api->hook(mod, game + GATLING_ACTIVATE, (void*)GatlingObserveActivation, (void**)&gatling_activate);
    if (!gatling_listening) api->log(mod, "Gatling targeting unavailable: native hooks could not be installed.");
}
