#include <windows.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "hellforge_mod.h"

enum { LINK_LIMIT = 32, FLIGHT_DEPTH = 4, PLAYER_LIMIT = 16, PLAYER_STRIDE = 0x38 };
enum {
    WARN_SETTINGS_READ = 1, WARN_NO_RESOLVER = 2, WARN_DEPTH = 4, LOG_RESOLVER = 8, WARN_LINKS = 16,
    WARN_PLAYER_LAYOUT = 32, WARN_PLAYER_READ = 64, WARN_PLAYER_NETWORK = 128
};
enum { PLAYER_COUNT, PLAYER_PEERS, PLAYER_LIFE, PLAYER_DESCRIPTORS, PLAYER_NETWORK, PLAYER_CAPACITY, PLAYER_FIELDS };
/* Ignore small physics jitter while the player stands still. */
static const float kMovementThreshold = 0.05f;

typedef struct PlayerWitness
{
    uint32_t rva;
    uint8_t size, field, code[11];
} PlayerWitness;

#define PLAYER_WITNESS(field, rva, ...) {rva, sizeof((uint8_t[]){__VA_ARGS__}), field, {__VA_ARGS__}}
static const PlayerWitness kPlayerWitnesses[] = {
    PLAYER_WITNESS(PLAYER_COUNT, 0x62C721, 0x41, 0x8B, 0xC0, 0x44, 0x8B, 0x91),
    PLAYER_WITNESS(PLAYER_COUNT, 0x54094C, 0x80, 0x3A, 0x00, 0x8B, 0x83),
    PLAYER_WITNESS(PLAYER_COUNT, 0xACC622, 0x41, 0x3B, 0x86),
    PLAYER_WITNESS(PLAYER_PEERS, 0x5409CA, 0x48, 0x6B, 0xC2, 0x38, 0x0F, 0x57, 0xC0, 0x0F, 0x11, 0x84, 0x18),
    PLAYER_WITNESS(PLAYER_PEERS, 0x62C72B, 0x45, 0x85, 0xD2, 0x74, 0x17, 0x4C, 0x8D, 0x89),
    PLAYER_WITNESS(PLAYER_LIFE, 0x6094D7, 0x48, 0x6B, 0xC2, 0x38, 0x42, 0x83, 0xBC, 0x20),
    PLAYER_WITNESS(PLAYER_LIFE, 0x5408F3, 0x4C, 0x89, 0x94, 0x18),
    PLAYER_WITNESS(PLAYER_DESCRIPTORS, 0x62C751, 0x48, 0x8B, 0x8C, 0xC1),
    PLAYER_WITNESS(PLAYER_DESCRIPTORS, 0x5408FB, 0x48, 0x89, 0x94, 0xCB),
    PLAYER_WITNESS(PLAYER_DESCRIPTORS, 0xACC638, 0x49, 0x8B, 0x84, 0xC6),
    PLAYER_WITNESS(PLAYER_NETWORK, 0xACC665, 0x48, 0xC1, 0xE0, 0x05, 0x4D, 0x03, 0xE6, 0x42, 0x8B, 0x94, 0x30),
    PLAYER_WITNESS(PLAYER_CAPACITY, 0x54086A, 0x41, 0x8D, 0x40, 0x01, 0x83, 0xF8),
    PLAYER_WITNESS(PLAYER_CAPACITY, 0x54093A, 0xFF, 0xC0, 0x83, 0xF8),
    PLAYER_WITNESS(PLAYER_CAPACITY, 0x60CA9A, 0xFF, 0xC0, 0x83, 0xF8),
    PLAYER_WITNESS(PLAYER_CAPACITY, 0x60CBB7, 0x41, 0x8D, 0x40, 0x01, 0x83, 0xF8)
};
#undef PLAYER_WITNESS

typedef struct EntityDescriptor
{
    uint64_t resource;
    uint32_t entity, unit, network, flags;
} EntityDescriptor;
HF_ASSERT_OFFSET(EntityDescriptor, entity, 8);
HF_ASSERT_OFFSET(EntityDescriptor, flags, 0x14);
HF_ASSERT_SIZE(EntityDescriptor, 0x18);

typedef struct AvatarLink
{
    uintptr_t manager;
    uint32_t player, avatar;
} AvatarLink;

typedef struct JumpState
{
    uint32_t player, avatar, pack, index;
    uintptr_t manager;
    float baseline, ratio;
    LONG start_scopes, start_overrides;
    int mission, spawned, capture_attempted, captured, ready, have_choice, moving, active;
} JumpState;

typedef struct FlightContext
{
    struct FlightContext* previous;
    HfJumppack* copy;
    uint32_t pack;
    float ratio;
    int used, failed;
} FlightContext;

typedef struct AlignedSettings
{
    _Alignas(16) HfJumppack value;
} AlignedSettings;

static const HfApi* g_api;
static HfMod* g_mod;
static HfFn_EntityDescriptor g_descriptor;
static HfFn_SetPlayerAvatar g_set_avatar;
static HfFn_JumppackSettings g_settings;
static HfFn_JumppackFlight g_flight;
static HfFn_JumppackTakeOff g_takeoff;
static SRWLOCK g_lock = SRWLOCK_INIT;
static AvatarLink g_links[LINK_LIMIT];
static JumpState g_state;
static uintptr_t g_game;
static ULONGLONG g_hooks_since;
static int g_motion_reviewed;
static volatile LONG g_hooks_ready, g_scopes, g_overrides, g_messages;
static _Thread_local FlightContext* g_context;
static _Thread_local AlignedSettings g_copies[FLIGHT_DEPTH];
static _Thread_local unsigned g_depth;

static void MessageOnce(LONG flag, const char* text)
{
    if (!(InterlockedOr(&g_messages, flag) & flag))
        g_api->log(g_mod, "Jump Pack Rework: %s", text);
}

static void Status(const char* text)
{
    static char last[160];
    if (!strcmp(last, text)) return;
    snprintf(last, sizeof last, "%s", text);
    g_api->log(g_mod, "Jump Pack Rework: %s", text);
    if (g_api->size >= offsetof(HfApi, set_status) + sizeof g_api->set_status && g_api->set_status)
        g_api->set_status(g_mod, text);
}

static int Read(uintptr_t address, void* out, size_t size)
{
    return address >= 0x10000 && !g_api->read(address, out, size);
}

static int Pointer(uintptr_t address, uintptr_t* out)
{
    return Read(address, out, sizeof *out) && *out >= 0x10000;
}

static int FindIndex(uintptr_t header, uint32_t key, uint32_t* index)
{
    struct { uintptr_t buckets; uint32_t capacity, empty, multiplier; } map;
    if (!key || !Read(header, &map, 20) || map.buckets < 0x10000 ||
        !map.capacity || map.capacity > 1048576) return 0;
    uint32_t start = key * map.multiplier;
    uint32_t probes = map.capacity < 4096 ? map.capacity : 4096;
    for (uint32_t i = 0; i < probes; ++i)
    {
        uintptr_t entry = map.buckets + (uintptr_t)((start + i) % map.capacity) * 8;
        uint32_t found;
        if (!Read(entry, &found, sizeof found)) return 0;
        if (found == key) return Read(entry + 4, index, sizeof *index) && *index != UINT32_MAX;
        if (found == map.empty) return 0;
    }
    return 0;
}

static int Descriptor(uint32_t entity, EntityDescriptor* out)
{
    uintptr_t address = (uintptr_t)g_descriptor(entity);
    return Read(address, out, sizeof *out) && out->entity == entity;
}

static int RememberAvatar(uintptr_t manager, uint32_t player, uint32_t avatar)
{
    if (!manager || !player) return 0;
    AcquireSRWLockExclusive(&g_lock);
    int slot = -1;
    for (int i = 0; i < LINK_LIMIT; ++i)
    {
        if (g_links[i].manager == manager && g_links[i].player == player) { slot = i; break; }
        if (slot < 0 && !g_links[i].player) slot = i;
    }
    if (slot >= 0) g_links[slot] = (AvatarLink){manager, player, avatar};
    ReleaseSRWLockExclusive(&g_lock);
    if (slot < 0) MessageOnce(WARN_LINKS, "Player/avatar table is full; the local avatar may be unavailable.");
    return slot >= 0;
}

static void SetAvatar(void* manager, uint32_t player, uint32_t avatar)
{
    g_set_avatar(manager, player, avatar);
    RememberAvatar((uintptr_t)manager, player, avatar);
}

static int LocalAvatar(uint32_t player, uint32_t* avatar)
{
    uintptr_t manager = (uintptr_t)hf_global_PlayerManager(g_mod);
    if (!manager) return 0;
    *avatar = 0;
    AcquireSRWLockShared(&g_lock);
    for (int i = 0; i < LINK_LIMIT; ++i)
        if (g_links[i].manager == manager && g_links[i].player == player) { *avatar = g_links[i].avatar; break; }
    ReleaseSRWLockShared(&g_lock);
    EntityDescriptor descriptor;
    return *avatar && Descriptor(*avatar, &descriptor) && (descriptor.flags & 1);
}

static int PlayerFields(uint32_t fields[PLAYER_FIELDS])
{
    uint32_t seen = 0;
    memset(fields, 0, sizeof(uint32_t) * PLAYER_FIELDS);
    for (size_t i = 0; i < sizeof kPlayerWitnesses / sizeof kPlayerWitnesses[0]; ++i)
    {
        const PlayerWitness* witness = &kPlayerWitnesses[i];
        size_t width = witness->field == PLAYER_CAPACITY ? 1 : sizeof(uint32_t);
        uint8_t code[sizeof witness->code + sizeof(uint32_t)];
        uint32_t value = 0, bit = 1u << witness->field;
        if (!Read(g_game + witness->rva, code, witness->size + width) ||
            memcmp(code, witness->code, witness->size)) return 0;
        memcpy(&value, code + witness->size, width);
        if ((seen & bit) && fields[witness->field] != value) return 0;
        fields[witness->field] = value;
        seen |= bit;
    }
    static const uint32_t alignment[] = {4, 8, 4, 8, 4};
    if (seen != (1u << PLAYER_FIELDS) - 1 || !fields[PLAYER_CAPACITY] || fields[PLAYER_CAPACITY] > PLAYER_LIMIT) return 0;
    for (size_t i = 0; i < PLAYER_CAPACITY; ++i)
        if (fields[i] < 0x10 || fields[i] > 0x4000000 || fields[i] % alignment[i]) return 0;
    return 1;
}

static int PlayerReadFailure(void)
{
    MessageOnce(WARN_PLAYER_READ, "Local-spawn recovery cannot read the player list.");
    return 0;
}

static int RecoverAvatar(uintptr_t manager, uint32_t offset, uint32_t index, uint32_t player)
{
    if (g_api->size < offsetof(HfApi, entity_of_network) + sizeof g_api->entity_of_network || !g_api->entity_of_network)
    {
        MessageOnce(WARN_PLAYER_NETWORK, "Local-spawn recovery cannot resolve the local avatar.");
        return 0;
    }
    uint32_t network;
    if (!Read(manager + offset + (uintptr_t)index * 0x20, &network, sizeof network)) return PlayerReadFailure();
    if (network == 0x7FFF || network == UINT32_MAX) return 0;
    uint32_t avatar = g_api->entity_of_network(g_mod, network);
    EntityDescriptor descriptor;
    if (!avatar || avatar == UINT32_MAX || !Descriptor(avatar, &descriptor) || !(descriptor.flags & 1)) return 0;
    return RememberAvatar(manager, player, avatar);
}

static int FindLocalSpawn(uint32_t* player)
{
    uintptr_t manager = (uintptr_t)hf_global_PlayerManager(g_mod);
    uintptr_t user = (uintptr_t)hf_global_LocalUser(g_mod);
    uint64_t local;
    if (!manager || !user || !g_descriptor ||
        !Read(user + offsetof(HfLocalUser, peer), &local, sizeof local) || !local || local == UINT64_MAX) return 0;
    uint32_t fields[PLAYER_FIELDS], count;
    if (!PlayerFields(fields))
    {
        MessageOnce(WARN_PLAYER_LAYOUT, "Local-spawn recovery is unavailable: the player-list layout is not reviewed.");
        return 0;
    }
    if (!Read(manager + fields[PLAYER_COUNT], &count, sizeof count) || count > fields[PLAYER_CAPACITY])
        return PlayerReadFailure();
    for (uint32_t i = 0; i < count; ++i)
    {
        uint64_t peer;
        if (!Read(manager + fields[PLAYER_PEERS] + (uintptr_t)i * PLAYER_STRIDE, &peer, sizeof peer))
            return PlayerReadFailure();
        if (peer != local) continue;
        uint32_t life, entity, avatar;
        uintptr_t descriptor;
        if (!Read(manager + fields[PLAYER_LIFE] + (uintptr_t)i * PLAYER_STRIDE, &life, sizeof life) ||
            !Read(manager + fields[PLAYER_DESCRIPTORS] + (uintptr_t)i * sizeof descriptor, &descriptor, sizeof descriptor))
            return PlayerReadFailure();
        if (life != 3 || descriptor < 0x10000) return 0;
        if (!Read(descriptor + offsetof(EntityDescriptor, entity), &entity, sizeof entity)) return PlayerReadFailure();
        if (!entity || entity == UINT32_MAX ||
            (!LocalAvatar(entity, &avatar) && !RecoverAvatar(manager, fields[PLAYER_NETWORK], i, entity))) return 0;
        *player = entity;
        return 1;
    }
    return 0;
}

/* 1 is the LIFT-850, 0 is another or no backpack, -1 is unavailable. */
static int LocalPack(uint32_t avatar, uint32_t* pack)
{
    uintptr_t manager = (uintptr_t)hf_global_InventoryManager(g_mod), records;
    uint32_t index;
    if (!manager || !FindIndex(manager + 0x28, avatar, &index) || index >= 0x10000 ||
        !Pointer(manager + offsetof(HfInventoryManager, records), &records) ||
        !Read(records + (uintptr_t)index * 0x30 + 0x0C, pack, sizeof *pack)) return -1;
    if (!*pack || *pack == UINT32_MAX) return 0;
    EntityDescriptor descriptor;
    if (!Descriptor(*pack, &descriptor)) return -1;
    return descriptor.resource == HF_ENTITY_LIFT850_JUMP_PACK;
}

static int FlightState(uint32_t pack, uintptr_t* manager, uint32_t* index, int* active)
{
    uintptr_t flags;
    uint32_t count;
    uint8_t value;
    *manager = (uintptr_t)hf_global_JumppackManager(g_mod);
    if (!*manager || !FindIndex(*manager + 0x20, pack, index) ||
        !Read(*manager + 0x14, &count, sizeof count) || *index >= count || *index >= 0x10000 ||
        !Pointer(*manager + offsetof(HfJumppackManager, flags), &flags) ||
        !Read(flags + (uintptr_t)*index * 5, &value, sizeof value) || value > 1) return 0;
    *active = value;
    return 1;
}

static int Moving(uint32_t avatar, int* moving)
{
    uintptr_t manager = (uintptr_t)hf_global_MotionManager(g_mod), descriptors, address, records;
    uint32_t index, count;
    EntityDescriptor descriptor;
    float velocity[3];
    if (!manager || !FindIndex(manager + 0x48A0, avatar, &index) ||
        !Read(manager + offsetof(HfMotionManager, count), &count, sizeof count) ||
        index >= count || index >= 0x10000 ||
        !Pointer(manager + offsetof(HfMotionManager, descriptors), &descriptors) ||
        !Pointer(descriptors + (uintptr_t)index * sizeof(uintptr_t), &address) ||
        !Read(address, &descriptor, sizeof descriptor) || descriptor.entity != avatar || !(descriptor.flags & 1) ||
        !Pointer(manager + offsetof(HfMotionManager, records), &records) ||
        !Read(records + (uintptr_t)index * 0x84, velocity, sizeof velocity) ||
        !isfinite(velocity[0]) || !isfinite(velocity[1]) || !isfinite(velocity[2])) return 0;
    double x = velocity[0], y = velocity[1];
    *moving = x * x + y * y > (double)kMovementThreshold * kMovementThreshold;
    return 1;
}

static void Invalidate(const char* reason)
{
    AcquireSRWLockExclusive(&g_lock);
    g_state.ready = g_state.have_choice = g_state.active = 0;
    g_state.avatar = g_state.pack = 0;
    ReleaseSRWLockExclusive(&g_lock);
    Status(reason);
}

static void* Settings(void* descriptor)
{
    void* original = g_settings(descriptor);
    FlightContext* context = g_context;
    if (!context || !original) return original;
    uint32_t entity;
    if (!Read((uintptr_t)descriptor + 8, &entity, sizeof entity)) { context->failed = 1; return original; }
    if (entity != context->pack) return original;
    if (!Read((uintptr_t)original, context->copy, sizeof *context->copy)) { context->failed = 1; return original; }
    context->copy->launch_forward_ratio = context->ratio;
    context->used = 1;
    return context->copy;
}

static int BeginScope(FlightContext* context, uint32_t pack, float ratio)
{
    if (g_depth >= FLIGHT_DEPTH)
    {
        MessageOnce(WARN_DEPTH, "Nested flight calls exceeded the safe settings-copy limit.");
        return 0;
    }
    *context = (FlightContext){g_context, &g_copies[g_depth++].value, pack, ratio, 0, 0};
    g_context = context;
    return 1;
}

static void EndScope(FlightContext* context)
{
    g_context = context->previous;
    --g_depth;
    InterlockedIncrement(&g_scopes);
    if (context->used)
    {
        InterlockedIncrement(&g_overrides);
        MessageOnce(LOG_RESOLVER, "The local takeoff or flight update used the scoped jump-pack settings.");
    }
    else if (context->failed)
        MessageOnce(WARN_SETTINGS_READ, "The local flight settings could not be read; leaving them unchanged.");
}

static void Flight(void* manager, uint32_t index, float dt)
{
    uint32_t pack = 0;
    float ratio = 0;
    AcquireSRWLockShared(&g_lock);
    if (g_state.ready && g_state.have_choice && g_state.manager == (uintptr_t)manager && g_state.index == index)
    {
        pack = g_state.pack;
        ratio = g_state.ratio;
    }
    ReleaseSRWLockShared(&g_lock);

    FlightContext* previous = g_context;
    FlightContext context;
    int scoped = pack && BeginScope(&context, pack, ratio);
    if (!scoped) g_context = NULL;
    g_flight(manager, index, dt);
    if (scoped) EndScope(&context);
    else g_context = previous;
}

static void Takeoff(void* avatar_state, float dt)
{
    uint32_t pack = 0;
    float ratio = 0;
    AcquireSRWLockShared(&g_lock);
    if (g_state.ready && g_state.have_choice) { pack = g_state.pack; ratio = g_state.ratio; }
    ReleaseSRWLockShared(&g_lock);
    FlightContext* previous = g_context;
    FlightContext context;
    int scoped = pack && BeginScope(&context, pack, ratio);
    if (!scoped) g_context = NULL;
    g_takeoff(avatar_state, dt);
    if (scoped) EndScope(&context);
    else g_context = previous;
}

static int LocalSpawn(HfMod* mod, uint32_t player);

static int RecoverSpawn(HfMod* mod, uint32_t* player)
{
    uint32_t recovered;
    if (!FindLocalSpawn(&recovered) || !LocalSpawn(mod, recovered)) return 0;
    *player = recovered;
    g_api->log(mod, "Jump Pack Rework: recovered the local spawn from the player list.");
    return 1;
}

static void Tick(HfMod* mod, float dt, void* user)
{
    (void)mod; (void)dt; (void)user;
    LONG hooks = InterlockedCompareExchange(&g_hooks_ready, 0, 0);
    if (hooks <= 0) { Invalidate(hooks < 0 ? "Off: required hooks are unavailable." : "Waiting for game hooks."); return; }
    if (!g_set_avatar || !g_settings || !g_flight || !g_takeoff)
    {
        Invalidate(GetTickCount64() - g_hooks_since >= 65000 ?
            "Off: a required hook did not install; check the mod log." : "Waiting for game hooks to finish installing.");
        return;
    }
    if (!g_descriptor) g_descriptor = hf_fn_EntityDescriptor(g_mod);
    AcquireSRWLockShared(&g_lock);
    uint32_t player = g_state.player;
    int mission = g_state.mission, spawned = g_state.spawned;
    int captured = g_state.captured, attempted = g_state.capture_attempted;
    ReleaseSRWLockShared(&g_lock);
    if (!mission) { Invalidate("Waiting for a mission."); return; }
    if (!spawned || !player || player == UINT32_MAX)
    {
        if (!RecoverSpawn(mod, &player))
        {
            Invalidate(spawned ? "Waiting for the local player's avatar." : "Waiting for the local player to spawn.");
            return;
        }
        AcquireSRWLockShared(&g_lock);
        captured = g_state.captured; attempted = g_state.capture_attempted;
        ReleaseSRWLockShared(&g_lock);
    }
    if (!captured)
    {
        Invalidate(attempted ? "Off: the spawn-time forward ratio could not be captured." : "Waiting for the spawn-time forward ratio.");
        return;
    }
    if (!g_descriptor) { Invalidate("Waiting for the entity descriptor function."); return; }
    if (!g_motion_reviewed)
    {
        g_motion_reviewed = g_api->code_matches(g_game + 0x4A75DE, "48 8B 8B C8 48 00 00") &&
            g_api->code_matches(g_game + 0x4A75FC, "49 69 D0 84 00 00 00");
        if (!g_motion_reviewed) { Invalidate("Waiting for the reviewed motion layout."); return; }
    }
    uint32_t avatar, pack, index;
    uintptr_t manager;
    int active, moving = 0;
    if (!LocalAvatar(player, &avatar) &&
        (!RecoverSpawn(mod, &player) || !LocalAvatar(player, &avatar)))
    {
        Invalidate("Waiting for the local player's avatar.");
        return;
    }
    int equipped = LocalPack(avatar, &pack);
    if (equipped < 0) { Invalidate("Waiting for a readable backpack."); return; }
    if (!equipped) { Invalidate("Waiting for the LIFT-850 Jump Pack."); return; }
    if (!FlightState(pack, &manager, &index, &active)) { Invalidate("Waiting for the jump pack's flight state."); return; }
    if (!active && !Moving(avatar, &moving)) { Invalidate("Waiting for the local player's motion."); return; }

    LONG scopes = InterlockedCompareExchange(&g_scopes, 0, 0);
    LONG overrides = InterlockedCompareExchange(&g_overrides, 0, 0);
    int missing = 0, takeoff = 0, chosen_moving = 0, ready;
    float ratio = 0;
    AcquireSRWLockExclusive(&g_lock);
    if (g_state.avatar != avatar || g_state.pack != pack || g_state.manager != manager || g_state.index != index)
    {
        g_state.have_choice = g_state.active = 0;
        g_state.avatar = avatar; g_state.pack = pack; g_state.manager = manager; g_state.index = index;
    }
    if (!active)
    {
        missing = g_state.active && g_state.have_choice &&
            scopes > g_state.start_scopes && overrides == g_state.start_overrides;
        g_state.moving = moving;
        g_state.ratio = moving ? g_state.baseline : 0.0f;
        g_state.have_choice = 1;
        g_state.start_scopes = scopes;
        g_state.start_overrides = overrides;
    }
    else if (!g_state.active && g_state.have_choice)
    {
        takeoff = 1;
        chosen_moving = g_state.moving;
        ratio = g_state.ratio;
    }
    g_state.active = active;
    g_state.ready = g_state.have_choice;
    ready = g_state.ready;
    ReleaseSRWLockExclusive(&g_lock);
    if (missing) MessageOnce(WARN_NO_RESOLVER, "No settings resolver call was observed during the last tracked jump; the override may not affect flight.");
    if (takeoff) g_api->log(g_mod, "Jump Pack Rework: takeoff sampled %s; forward ratio %.6g.", chosen_moving ? "moving" : "stationary", ratio);
    Status(ready ? "Ready: the takeoff ratio follows movement." : "Waiting for the next takeoff sample.");
}

static void MissionStart(HfMod* mod, const HfStateEvent* event, void* user)
{
    (void)mod; (void)event; (void)user;
    AcquireSRWLockExclusive(&g_lock);
    memset(&g_state, 0, sizeof g_state);
    g_state.mission = 1;
    ReleaseSRWLockExclusive(&g_lock);
    InterlockedExchange(&g_messages, 0);
}

static void MissionEnd(HfMod* mod, const HfStateEvent* event, void* user)
{
    (void)mod; (void)event; (void)user;
    AcquireSRWLockExclusive(&g_lock);
    memset(&g_state, 0, sizeof g_state);
    memset(g_links, 0, sizeof g_links);
    ReleaseSRWLockExclusive(&g_lock);
}

static int LocalSpawn(HfMod* mod, uint32_t player)
{
    AcquireSRWLockExclusive(&g_lock);
    if (!g_state.mission) { ReleaseSRWLockExclusive(&g_lock); return 0; }
    int capture = !g_state.capture_attempted;
    g_state.player = player;
    g_state.spawned = 1;
    g_state.ready = g_state.have_choice = g_state.active = 0;
    g_state.avatar = g_state.pack = 0;
    if (capture) g_state.capture_attempted = 1;
    ReleaseSRWLockExclusive(&g_lock);
    if (!capture) return 1;

    float baseline;
    const char* source = "type record";
    uint32_t avatar, pack;
    int equipped = g_descriptor && LocalAvatar(player, &avatar) ? LocalPack(avatar, &pack) : -1;
    if (equipped == 1)
    {
        uintptr_t descriptor = (uintptr_t)g_descriptor(pack);
        void* settings = g_settings ? g_settings((void*)descriptor) : NULL;
        if (!settings || !Read((uintptr_t)settings + offsetof(HfJumppack, launch_forward_ratio), &baseline, sizeof baseline) ||
            !isfinite(baseline))
        {
            g_api->log(mod, "Jump Pack Rework: could not read the equipped LIFT-850's forward ratio at the first local spawn.");
            return 1;
        }
        source = "equipped pack";
    }
    else
    {
        HfLiveValue value;
        const HfField field = HF_FIELD(Jumppack, launch_forward_ratio);
        if (!g_api->get_live(mod, HF_ENTITY_LIFT850_JUMP_PACK, &field, &value) ||
            value.now.type != HF_TYPE_F32 || !isfinite(value.now.number))
        {
            g_api->log(mod, "Jump Pack Rework: could not read the LIFT-850 forward ratio at the first local spawn.");
            return 1;
        }
        baseline = (float)value.now.number;
        if (equipped < 0)
            g_api->log(mod, "Jump Pack Rework: the equipped pack was unavailable at spawn; using its type record.");
    }
    AcquireSRWLockExclusive(&g_lock);
    g_state.baseline = baseline;
    g_state.captured = 1;
    ReleaseSRWLockExclusive(&g_lock);
    g_api->log(mod, "Jump Pack Rework: captured the first-spawn forward ratio %.6g from the %s.", baseline, source);
    return 1;
}

static void PlayerSpawn(HfMod* mod, const HfPlayerEvent* event, void* user)
{
    (void)user;
    if (event->local) LocalSpawn(mod, event->entity);
}

static void PlayerDown(HfMod* mod, const HfPlayerEvent* event, void* user)
{
    (void)mod; (void)user;
    if (!event->local) return;
    AcquireSRWLockExclusive(&g_lock);
    g_state.spawned = g_state.ready = g_state.have_choice = g_state.active = 0;
    g_state.avatar = g_state.pack = 0;
    ReleaseSRWLockExclusive(&g_lock);
}

static void GameLoaded(HfMod* mod, HfEvent event, void* user)
{
    (void)event; (void)user;
    g_game = g_api->module_base("game.dll", NULL);
    g_hooks_since = GetTickCount64();
    if (!g_game || HF_HOOK(mod, SetPlayerAvatar, SetAvatar, &g_set_avatar) ||
        HF_HOOK(mod, JumppackSettings, Settings, &g_settings) ||
        HF_HOOK(mod, JumppackFlight, Flight, &g_flight) ||
        HF_HOOK(mod, JumppackTakeOff, Takeoff, &g_takeoff))
    {
        g_api->log(mod, "Jump Pack Rework: required game hooks are unavailable.");
        InterlockedExchange(&g_hooks_ready, -1);
        return;
    }
    InterlockedExchange(&g_hooks_ready, 1);
    g_api->log(mod, "Jump Pack Rework: flight, takeoff, and player hooks registered.");
}

HF_MOD_EXPORT int hellforge_mod_init(const HfApi* api, HfMod* mod)
{
    if (api->version < 16 || strcmp(api->build_id(), "25480438"))
    {
        api->log(mod, "Jump Pack Rework: requires SDK 16 and game build 25480438.");
        return 1;
    }
    g_api = api; g_mod = mod;
    if (hf_on_mission_start(mod, MissionStart, NULL, 0) || hf_on_mission_end(mod, MissionEnd, NULL, 0) ||
        hf_on_player_spawn(mod, PlayerSpawn, NULL, 0) || hf_on_player_down(mod, PlayerDown, NULL, 0) ||
        hf_on_game_thread(mod, Tick, NULL) || hf_on_game_loaded(mod, GameLoaded, NULL))
    {
        api->log(mod, "Jump Pack Rework: could not register its lifecycle callbacks.");
        return 1;
    }
    return 0;
}
