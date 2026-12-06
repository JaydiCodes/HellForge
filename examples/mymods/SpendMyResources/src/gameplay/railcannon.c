#include <math.h>

enum {
    RAILCANNON_MANAGER_CELL = 0x33266B0,
    SOLO_AVATAR_NETWORK = 0x3A8,
    ORBITAL_SPAWN_RECORD = 10,
    RAILCANNON_QUEUE_CAPACITY = 8
};

/* Native no-slot callers use a fresh zero-initialized record. Only the local
 * Helldiver's attribution is needed; the old beacon and its helpers are gone. */
typedef struct RailcannonRecord {
    uint8_t unused_000[0x3A4];
    uint32_t avatar;
    uint8_t unused_3a8[0x4F0];
    uint32_t spawn_kind;
    uint8_t unused_89c[0xC];
} RailcannonRecord;
HF_ASSERT_OFFSET(RailcannonRecord, avatar, 0x3A4);
HF_ASSERT_OFFSET(RailcannonRecord, spawn_kind, 0x898);
HF_ASSERT_SIZE(RailcannonRecord, 0x8A8);

typedef struct RailcannonContext {
    void* manager;
    uint32_t avatar;
    uint32_t version;
} RailcannonContext;

typedef struct RailcannonCall {
    ULONGLONG due;
    uint32_t avatar, version;
    float position[3];
} RailcannonCall;

static RailcannonCall railcannon_pending[RAILCANNON_QUEUE_CAPACITY];
static size_t railcannon_pending_count;
static unsigned railcannon_delay_ms;
static int railcannon_dispatching, railcannon_listening;
static ULONGLONG (WINAPI* railcannon_clock)(void) = GetTickCount64;

static HfSession FollowupSession(HfMod* mod)
{
    HfSession session = {.role = HF_SESSION_JOINER};
    HF_API(mod)->session(mod, &session);
    return session;
}

static const char* ReadFollowupAvatar(HfMod* mod, uint32_t* avatar, uint32_t* version)
{
    const HfApi* api = HF_API(mod);
    HfSession session = FollowupSession(mod);
    if (session.role != HF_SESSION_SOLO) return "a solo session is required";

    uintptr_t players = (uintptr_t)hf_global_PlayerManager(mod);
    uint32_t count, network;
    if (!players || api->read(players + offsetof(HfPlayerManager, count), &count, sizeof count) || count != 1)
        return "the session does not have exactly one player";
    if (api->read(players + SOLO_AVATAR_NETWORK, &network, sizeof network) || !network || network >= 0x7FFF)
        return "the local Helldiver is not available";
    *avatar = api->entity_of_network(mod, network);
    if (!*avatar || *avatar == UINT32_MAX) return "the local Helldiver is not available";

    *version = session.version;
    return NULL;
}

static const char* ReadRailcannonContext(HfMod* mod, RailcannonContext* context)
{
    const HfApi* api = HF_API(mod);
    const char* reason = ReadFollowupAvatar(mod, &context->avatar, &context->version);
    if (reason) return reason;
    uintptr_t game = api->module_base("game.dll", NULL);
    if (!game || api->read(game + RAILCANNON_MANAGER_CELL, &context->manager, sizeof context->manager) ||
        !context->manager) return "the stratagem manager is not available";
    return NULL;
}

static void QueueRailcannon(HfMod* mod, const HfStratagemEvent* event, void* user)
{
    const HfApi* api = HF_API(mod);
    if (!railcannon_delay_ms || railcannon_dispatching || event->type != HF_STRATAGEM_ORBITAL_RAILCANNON_STRIKE ||
        api->game_state(mod) != HF_STATE_MISSION) return;

    RailcannonContext context;
    const char* reason = ReadRailcannonContext(mod, &context);
    if (reason)
    {
        api->log(mod, "Railcannon follow-up not queued: %s.", reason);
        return;
    }
    if (!isfinite(event->position[0]) || !isfinite(event->position[1]) || !isfinite(event->position[2]))
    {
        api->log(mod, "Railcannon follow-up not queued: invalid beacon position.");
        return;
    }
    if (railcannon_pending_count == RAILCANNON_QUEUE_CAPACITY)
    {
        api->log(mod, "Railcannon follow-up not queued: pending calls limit reached.");
        return;
    }
    RailcannonCall* call = &railcannon_pending[railcannon_pending_count++];
    *call = (RailcannonCall){.due = railcannon_clock() + railcannon_delay_ms,
        .avatar = context.avatar, .version = context.version};
    memcpy(call->position, event->position, sizeof call->position);
}

static int ReviewedRailcannonRow(const HfApi* api)
{
    HfStratagemSettings row;
    return game_base && api->code_matches(game_base + EXTRA_TABLE_LEA, "4C 8D 05") &&
        ExtraRow(api, HF_STRATAGEM_ORBITAL_RAILCANNON_STRIKE, &row) && row.delivery == DELIVERY_ORBITAL &&
        row.origin_type == 0 && row.call_in_type == 0 && row.payload && row.payload_count == 1;
}

static int RailcannonAvailable(HfMod* mod)
{
    return railcannon_listening && FollowupSession(mod).role == HF_SESSION_SOLO &&
        ReviewedRailcannonRow(HF_API(mod)) && hf_fn_ActivateStratagemBeacon(mod);
}

static void SubmitRailcannon(HfMod* mod, const RailcannonCall* call)
{
    const HfApi* api = HF_API(mod);
    RailcannonContext context;
    const char* reason = ReadRailcannonContext(mod, &context);
    if (!reason && (context.avatar != call->avatar || context.version != call->version))
        reason = "the local Helldiver or session changed";
    if (!reason && !ReviewedRailcannonRow(api))
        reason = "the Railcannon delivery does not match the reviewed layout";
    HfFn_ActivateStratagemBeacon activate = reason ? NULL : hf_fn_ActivateStratagemBeacon(mod);
    if (!activate)
    {
        api->log(mod, "Railcannon follow-up cancelled: %s.", reason ? reason : "native activation unavailable");
        return;
    }

    _Alignas(16) RailcannonRecord record = {.avatar = context.avatar};
    /* The native call raises HF_ON_STRATAGEM synchronously on the game thread. */
    railcannon_dispatching = 1;
    activate(context.manager, -1, 0, call->position, &record,
        HF_STRATAGEM_ORBITAL_RAILCANNON_STRIKE, 0, 0, 0, 0);
    railcannon_dispatching = 0;
    if (record.spawn_kind == ORBITAL_SPAWN_RECORD)
        api->log(mod, "Railcannon follow-up requested an orbital payload.");
    else
        api->log(mod, "Railcannon follow-up did not request an orbital payload.");
}

static void FinishRailcannon(HfMod* mod)
{
    if (railcannon_pending_count)
        HF_API(mod)->log(mod, "Pending Railcannon follow-ups cancelled: the mission ended.");
    railcannon_pending_count = 0;
    railcannon_delay_ms = 0;
}

static void RailcannonTick(HfMod* mod)
{
    if (!railcannon_pending_count) return;
    if (HF_API(mod)->game_state(mod) != HF_STATE_MISSION)
    {
        FinishRailcannon(mod);
        return;
    }
    ULONGLONG now = railcannon_clock();
    while (railcannon_pending_count && railcannon_pending[0].due <= now)
    {
        RailcannonCall call = railcannon_pending[0];
        --railcannon_pending_count;
        memmove(railcannon_pending, railcannon_pending + 1, railcannon_pending_count * sizeof call);
        SubmitRailcannon(mod, &call);
    }
}

static void InitRailcannon(HfMod* mod)
{
    const HfApi* api = HF_API(mod);
    railcannon_listening = api->size >= offsetof(HfApi, entity_of_network) + sizeof api->entity_of_network &&
        api->entity_of_network && api->session && api->function && !hf_on_stratagem(mod, QueueRailcannon, NULL, 0);
    if (!railcannon_listening) api->log(mod, "Railcannon upgrade unavailable: could not register the activation listener.");
}
