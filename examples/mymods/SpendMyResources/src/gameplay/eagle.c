#include "stratagem_catalog.h"

enum {
    EAGLE_TARGET_PLAN = 0x8A01A0, EAGLE_APPROACH_PLAN = 0x89EF70,
    EAGLE_MANAGER_LOAD = 0x6ACB89, EAGLE_MANAGER_CELL = 0x3326650,
    EAGLE_SPAWN_REQUEST = 0xFD9710, EAGLE_DESCRIPTOR = 0xFD9D40,
    EAGLE_CAPACITY = 8, EAGLE_TARGET_LIMIT = 8
};
static const float eagle_degrees = 57.29577951f;

typedef struct EagleContext {
    uint8_t unused_000[0x3A4];
    uint32_t avatar;
    uint8_t unused_3a8[0x84];
    uint32_t credit;
    uint8_t unused_430[0x1CC];
    uint32_t owner;
    uint8_t unused_600[0xB4];
    float target[3];
    uint32_t target_count, targets[EAGLE_TARGET_LIMIT];
    uint8_t unused_6e4[0x1BC];
} EagleContext;
HF_ASSERT_OFFSET(EagleContext, avatar, 0x3A4);
HF_ASSERT_OFFSET(EagleContext, credit, 0x42C);
HF_ASSERT_OFFSET(EagleContext, owner, 0x5FC);
HF_ASSERT_OFFSET(EagleContext, target, 0x6B4);
HF_ASSERT_OFFSET(EagleContext, target_count, 0x6C0);
HF_ASSERT_SIZE(EagleContext, 0x8A0);

typedef struct EagleSpawn {
    uint32_t local, network;
    float pose[16];
    EagleContext* context;
    void* options;
} EagleSpawn;
HF_ASSERT_OFFSET(EagleSpawn, context, 0x48);
HF_ASSERT_SIZE(EagleSpawn, 0x58);

typedef struct EagleCall {
    ULONGLONG due;
    uint64_t resource;
    uint32_t type, thrower, avatar, version, jet;
    float target_origin[3], approach_origin[3], target[3], start[3], pose[16];
} EagleCall;

typedef struct EagleObservation {
    const void* record;
    EagleCall call;
    uint32_t planned_targets;
    int targets_seen, approach_seen, jet_seen;
} EagleObservation;

typedef struct EagleFlight {
    _Alignas(16) EagleContext context;
    uint32_t entity;
    uint64_t resource;
} EagleFlight;

typedef uint32_t (*EagleTargetPlan)(void*, uint64_t, const float*, const float*, uint32_t*, uint32_t, const void*);
typedef uint8_t (*EagleApproachPlan)(void*, uint64_t, const float*, const float*, const void*, float*, uint8_t, uint8_t);
static EagleTargetPlan eagle_targets;
static EagleApproachPlan eagle_approach;
static HfFn_SpawnEntity eagle_native_spawn;
static HfFn_ActivateStratagemBeacon eagle_activate;
static HfFn_RequestEntitySpawn eagle_request;
static HfFn_EntityDescriptor eagle_describe;
static HfMod* eagle_mod;
static int eagle_listening;
static unsigned eagle_delay[HF_STRATAGEM_EAGLE_110MM_ROCKET_PODS + 1];
static _Thread_local EagleObservation* eagle_observing;
static EagleFlight eagle_flights[EAGLE_CAPACITY];
static EagleCall eagle_pending[EAGLE_CAPACITY];
static size_t eagle_pending_count;
static ULONGLONG (WINAPI* eagle_clock)(void) = GetTickCount64;

static uint64_t EagleResource(HfMod* mod, uint32_t type)
{
    const HfApi* api = HF_API(mod);
    HfStratagemSettings row;
    uint64_t resource;
    if (!game_base || !api->code_matches(game_base + EXTRA_TABLE_LEA, "4C 8D 05") ||
        !ExtraRow(api, type, &row) || row.delivery != DELIVERY_EAGLE || row.origin_type || row.call_in_type ||
        !row.payload || row.payload_count != 1 || api->read((uintptr_t)row.payload, &resource, sizeof resource))
        return 0;
    return resource;
}

static int EagleFollowupAvailable(HfMod* mod, uint32_t type)
{
    return type < sizeof eagle_delay / sizeof *eagle_delay && eagle_listening && EagleResource(mod, type);
}

static int EagleRead(const void* from, size_t offset, void* to, size_t size)
{
    return from && !HF_API(eagle_mod)->read((uintptr_t)from + offset, to, size);
}

static int EaglePlainVariant(const void* variant)
{
    uint32_t count;
    return !variant || (EagleRead(variant, 0, &count, sizeof count) && !count);
}

static int EagleFinite(const float* values, size_t count)
{
    while (count)
        if (!isfinite(values[--count])) return 0;
    return 1;
}

static uint32_t EagleObserveTargets(void* manager, uint64_t resource, const float* origin, const float* target,
    uint32_t* out, uint32_t capacity, const void* variant)
{
    EagleObservation* seen = eagle_observing;
    const uint32_t count = eagle_targets(manager, resource, origin, target, out, capacity, variant);
    if (seen && seen->call.resource == resource)
    {
        seen->planned_targets = count;
        seen->targets_seen = capacity == EAGLE_TARGET_LIMIT && count <= capacity && EaglePlainVariant(variant) &&
            EagleRead(origin, 0, seen->call.target_origin, sizeof seen->call.target_origin);
    }
    return count;
}

static uint8_t EagleObserveApproach(void* manager, uint64_t resource, const float* origin, const float* target,
    const void* variant, float* start, uint8_t a, uint8_t b)
{
    const uint8_t accepted = eagle_approach(manager, resource, origin, target, variant, start, a, b);
    EagleObservation* seen = eagle_observing;
    if (seen && seen->targets_seen && seen->call.resource == resource)
        seen->approach_seen = accepted && a == 1 && b == 1 && EaglePlainVariant(variant) &&
            EagleRead(origin, 0, seen->call.approach_origin, sizeof seen->call.approach_origin) &&
            EagleRead(target, 0, seen->call.target, sizeof seen->call.target) &&
            EagleRead(start, 0, seen->call.start, sizeof seen->call.start);
    return accepted;
}

static uint64_t EagleObserveSpawn(void* manager, uint32_t entity, uint64_t resource, const uint8_t* info,
    uint64_t s5, uint64_t s6)
{
    EagleObservation* seen = eagle_observing;
    const EagleContext* context;
    if (seen && seen->approach_seen && seen->call.resource == resource &&
        EagleRead(info, offsetof(EagleSpawn, context), &context, sizeof context) && context == seen->record)
    {
        uint32_t targets, avatar;
        seen->call.jet = entity;
        seen->jet_seen = entity && entity != UINT32_MAX &&
            EagleRead(context, offsetof(EagleContext, avatar), &avatar, sizeof avatar) && avatar == seen->call.avatar &&
            EagleRead(context, offsetof(EagleContext, target_count), &targets, sizeof targets) &&
            targets == seen->planned_targets &&
            EagleRead(info, offsetof(EagleSpawn, pose), seen->call.pose, sizeof seen->call.pose);
    }
    return eagle_native_spawn(manager, entity, resource, info, s5, s6);
}

static uint64_t EagleObserveActivation(void* manager, int32_t element, uint32_t thrower, const float* position,
    void* record, uint32_t type, uint64_t s7, uint64_t s8, uint64_t s9, uint64_t s10)
{
    HfMod* mod = eagle_mod;
    const HfApi* api = HF_API(mod);
    EagleObservation seen = {.record = record, .call = {.type = type, .thrower = thrower}};
    int armed = !eagle_observing && record && element >= 0 && type < sizeof eagle_delay / sizeof *eagle_delay &&
        eagle_delay[type] && api->game_state(mod) == HF_STATE_MISSION;
    if (armed)
    {
        const char* why = ReadLocalFollowupAvatar(mod, thrower, &seen.call.avatar, &seen.call.version);
        if (!why && !(seen.call.resource = EagleResource(mod, type))) why = "delivery row changed";
        if (why)
        {
            api->log(mod, "Eagle %u follow-up not queued: %s.", type, why);
            armed = 0;
        }
    }
    if (armed)
    {
        seen.call.due = eagle_clock() + eagle_delay[type];
        eagle_observing = &seen;
    }
    const uint64_t result = eagle_activate(manager, element, thrower, position, record, type, s7, s8, s9, s10);
    if (!armed) return result;
    eagle_observing = NULL;
    EagleCall* call = &seen.call;
    if (!seen.jet_seen || !EagleFinite(call->target_origin, 3) || !EagleFinite(call->approach_origin, 3) ||
        !EagleFinite(call->target, 3) || !EagleFinite(call->start, 3) || !EagleFinite(call->pose, 16) ||
        memcmp(call->pose + 12, call->start, sizeof call->start))
        api->log(mod, "Eagle %u follow-up not queued: the native launch did not match the reviewed path.", type);
    else if (eagle_pending_count == EAGLE_CAPACITY)
        api->log(mod, "Eagle %u follow-up not queued: pending call limit reached.", type);
    else
        eagle_pending[eagle_pending_count++] = *call;
    return result;
}

static float PseudoRandomFloatUnit(uint32_t* state)
{
    *state ^= *state << 13;
    *state ^= *state >> 17;
    *state ^= *state << 5;
    return (float)(*state >> 8) / 16777216.0f;
}

static void EagleRotate(float* x, float* y, float angle)
{
    const float old_x = *x, s = sinf(angle), c = cosf(angle);
    *x = c * old_x - s * *y;
    *y = s * old_x + c * *y;
}

static void EagleMoveOrigin(float out[3], const float from[3], const float before[3], const float after[3], float radians)
{
    out[0] = from[0] - before[0];
    out[1] = from[1] - before[1];
    EagleRotate(&out[0], &out[1], radians);
    out[0] += after[0];
    out[1] += after[1];
    out[2] = from[2];
}

static EagleFlight* EagleFreeFlight(void)
{
    /* Keep the fresh context alive until the dispatched jet's entity has retired. */
    for (size_t i = 0; i < EAGLE_CAPACITY; ++i)
    {
        EagleFlight* flight = &eagle_flights[i];
        if (!flight->entity) return flight;
        const uint8_t* descriptor = eagle_describe(flight->entity);
        uint64_t resource;
        if (!descriptor || (EagleRead(descriptor, 0, &resource, sizeof resource) && resource != flight->resource))
            return flight;
    }
    return NULL;
}

static int EaglePlanApproach(void* manager, const EagleCall* call, float offset, float distance, float angle,
    float target[3], float start[3], float* turn)
{
    const float before = atan2f(call->target[1] - call->start[1], call->target[0] - call->start[0]);
    const float dx = distance * cosf(offset), dy = distance * sinf(offset);
    const float angles[] = {angle, -angle, angle * 0.75f, -angle * 0.75f};
    /* A terrain-driven approach can swing wide. Try both sides of the original flight line. */
    for (size_t i = 0; i < sizeof angles / sizeof *angles; ++i)
    {
        const float scale = i < 2 ? 1 : -1;
        target[0] = call->target[0] + scale * dx;
        target[1] = call->target[1] + scale * dy;
        target[2] = call->target[2];
        float origin[3];
        EagleMoveOrigin(origin, call->approach_origin, call->target, target, angles[i]);
        if (!EagleFinite(target, 3) || !EagleFinite(origin, 3) ||
            !eagle_approach(manager, call->resource, origin, target, NULL, start, 1, 1) ||
            !EagleFinite(start, 3) || start[2] <= target[2]) continue;
        const float after = atan2f(target[1] - start[1], target[0] - start[0]);
        *turn = remainderf((after - before) * eagle_degrees, 360);
        if (fabsf(*turn) >= 2 && fabsf(*turn) <= 16) return 1;
    }
    return 0;
}

static const char* EagleDispatch(const EagleCall* call, const SmrStratagemTuning* tuning, uint32_t* entity)
{
    size_t index = 0;
    while (index < STRATAGEM_UPGRADE_COUNT && (kStratagemUpgrades[index].type != call->type ||
        kStratagemUpgrades[index].first[SMR_TIER_SUPER] != SMR_STRAT_EAGLE_REPEAT)) ++index;
    if (index == STRATAGEM_UPGRADE_COUNT) return "the follow-up has no configured upgrade";
    void* manager;
    if (!EagleRead((const void*)game_base, EAGLE_MANAGER_CELL, &manager, sizeof manager) || !manager)
        return "the Eagle manager is unavailable";
    EagleFlight* flight = EagleFreeFlight();
    if (!flight) return "all follow-up flight contexts are in use";

    uint32_t random = ((uint32_t)call->due ^ call->jet) | 1u;
    const float offset = PseudoRandomFloatUnit(&random) * (360 / eagle_degrees);
    const float distance_min = (float)SmrStratagemEffectValue(tuning, index, SMR_STRAT_EAGLE_REPEAT,
        SMR_STRAT_VALUE_DISTANCE_MIN);
    const float distance_max = (float)SmrStratagemEffectValue(tuning, index, SMR_STRAT_EAGLE_REPEAT,
        SMR_STRAT_VALUE_DISTANCE_MAX);
    const float distance = distance_min + (distance_max - distance_min) * PseudoRandomFloatUnit(&random);
    const float direction = PseudoRandomFloatUnit(&random) < 0.5f ? -1 : 1;
    const float angle_min = (float)SmrStratagemEffectValue(tuning, index, SMR_STRAT_EAGLE_REPEAT,
        SMR_STRAT_VALUE_ANGLE_MIN);
    const float angle_max = (float)SmrStratagemEffectValue(tuning, index, SMR_STRAT_EAGLE_REPEAT,
        SMR_STRAT_VALUE_ANGLE_MAX);
    const float angle = direction * (angle_min + (angle_max - angle_min) * PseudoRandomFloatUnit(&random)) / eagle_degrees;
    float target[3], origin[3], start[3], turn;
    if (!EaglePlanApproach(manager, call, offset, distance, angle, target, start, &turn))
        return "the native planner found no nearby flight line";

    *flight = (EagleFlight){.context = {.avatar = call->avatar, .credit = call->avatar, .owner = call->avatar},
        .resource = call->resource};
    memcpy(flight->context.target, target, sizeof target);
    EagleMoveOrigin(origin, call->target_origin, call->target, target, turn / eagle_degrees);
    const uint32_t count = eagle_targets(manager, call->resource, origin, target, flight->context.targets,
        EAGLE_TARGET_LIMIT, NULL);
    if (count > EAGLE_TARGET_LIMIT) return "the native planner returned too many targets";
    flight->context.target_count = count;
    EagleSpawn spawn = {.local = 1, .network = 0x7FFF, .context = &flight->context};
    memcpy(spawn.pose, call->pose, sizeof spawn.pose);
    for (int row = 0; row < 12; row += 4) EagleRotate(&spawn.pose[row], &spawn.pose[row + 1], turn / eagle_degrees);
    memcpy(spawn.pose + 12, start, sizeof start);
    eagle_request(entity, call->resource, &spawn);
    if (!*entity || *entity == UINT32_MAX || *entity == call->jet) return "the game returned no distinct jet";
    flight->entity = *entity;
    return NULL;
}

static void FinishEagles(HfMod* mod)
{
    if (eagle_pending_count) HF_API(mod)->log(mod, "Pending Eagle follow-ups cancelled: mission ended.");
    eagle_pending_count = 0;
    memset(eagle_delay, 0, sizeof eagle_delay);
}

static void EagleTick(HfMod* mod, const SmrStratagemTuning* tuning)
{
    if (!eagle_pending_count) return;
    const HfApi* api = HF_API(mod);
    if (api->game_state(mod) != HF_STATE_MISSION)
    {
        FinishEagles(mod);
        return;
    }
    const ULONGLONG now = eagle_clock();
    for (size_t i = 0; i < eagle_pending_count;)
    {
        if (now < eagle_pending[i].due)
        {
            ++i;
            continue;
        }
        const EagleCall call = eagle_pending[i];
        --eagle_pending_count;
        memmove(eagle_pending + i, eagle_pending + i + 1, (eagle_pending_count - i) * sizeof call);
        uint32_t avatar, version, entity = 0;
        const char* why = ReadLocalFollowupAvatar(mod, call.thrower, &avatar, &version);
        if (!why && (avatar != call.avatar || version != call.version)) why = "local Helldiver or session changed";
        if (!why && EagleResource(mod, call.type) != call.resource) why = "delivery row changed";
        if (!why) why = EagleDispatch(&call, tuning, &entity);
        if (why) api->log(mod, "Eagle %u follow-up cancelled: %s.", call.type, why);
        else api->log(mod, "Eagle %u follow-up: original jet %u, new jet %u.", call.type, call.jet, entity);
    }
}

static void InitEagles(HfMod* mod)
{
    const HfApi* api = HF_API(mod);
    const uintptr_t game = api->module_base("game.dll", NULL);
    if (api->size < offsetof(HfApi, entity_of_network) + sizeof api->entity_of_network || !api->entity_of_network ||
        !api->session || !api->hook || !api->hook_function || !game ||
        !api->code_matches(game + EAGLE_TARGET_PLAN, "40 55 53 57 48 8D AC 24 80 FD FF FF") ||
        !api->code_matches(game + EAGLE_APPROACH_PLAN, "48 8B C4 48 89 58 08 55 56 57 41 54") ||
        !api->code_matches(game + EAGLE_MANAGER_LOAD, "48 8B 0D C0 9A C7 02") ||
        !api->code_matches(game + EAGLE_SPAWN_REQUEST, "4C 8B DC 49 89 5B 10 49 89 73 20 57 48 81 EC A0 00 00 00") ||
        !api->code_matches(game + EAGLE_DESCRIPTOR, "48 83 EC 08 3B 0D 02 9F 4A 02 0F 84 9B 00 00 00"))
    {
        api->log(mod, "Eagle Super upgrades disabled: native delivery layout unavailable.");
        return;
    }
    eagle_mod = mod;
    eagle_request = (HfFn_RequestEntitySpawn)(game + EAGLE_SPAWN_REQUEST);
    eagle_describe = (HfFn_EntityDescriptor)(game + EAGLE_DESCRIPTOR);
    eagle_listening = !api->hook(mod, game + EAGLE_TARGET_PLAN, (void*)EagleObserveTargets, (void**)&eagle_targets) &&
        !api->hook(mod, game + EAGLE_APPROACH_PLAN, (void*)EagleObserveApproach, (void**)&eagle_approach) &&
        !hf_hook_SpawnEntity(mod, EagleObserveSpawn, &eagle_native_spawn, 0) &&
        !hf_hook_ActivateStratagemBeacon(mod, EagleObserveActivation, &eagle_activate, 0);
    if (!eagle_listening) api->log(mod, "Eagle Super upgrades disabled: could not hook the native delivery path.");
}
