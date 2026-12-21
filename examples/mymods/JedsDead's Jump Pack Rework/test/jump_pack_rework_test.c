#include <stdarg.h>
#include <stdlib.h>

#include "jump_pack_rework.c"

struct HfMod { const HfApi* api; };
static HfApi api;
static HfMod mod = {&api};

enum { PLAYER = 17, AVATAR = 18, PACK = 19, OTHER = 20 };
static unsigned char game_image[0xACC700], player_manager[0x1400], local_user[sizeof(HfLocalUser)];
static unsigned char inventory[0x60], motion[0x48E0], jumper[0x58];
static unsigned char inventory_record[0x30], motion_record[0x84], flags[5];
static uint32_t inventory_buckets[8][2], motion_buckets[8][2], jumper_buckets[8][2];
static uintptr_t player_cell, local_cell, inventory_cell, motion_cell, jumper_cell, motion_descriptors[1];
static EntityDescriptor player_descriptor, remote_descriptor, avatar_descriptor, pack_descriptor, other_descriptor;
static HfJumppack pack_settings, other_settings;
static HfEventCallback loaded_callback;
static HfTickCallback tick_callback;
static HfFn_SetPlayerAvatar avatar_hook;
static HfFn_JumppackSettings settings_hook;
static HfFn_JumppackFlight flight_hook;
static HfFn_JumppackTakeOff takeoff_hook;
static uintptr_t unreadable;
static float live_ratio, observed, observed_other, nested_observed, observed_takeoff;
static int live_available, live_reads, use_resolver, nested, missing_logs, read_logs, pins_match;
static int recovery_logs, layout_logs, player_read_logs, player_network_logs;

#define CHECK(test) do { if (!(test)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #test); exit(1); } } while (0)
#define CLOSE(a, b) (fabsf((a) - (b)) < 0.00001f)

static void Put(void* address, const void* value, size_t size) { memcpy(address, value, size); }
static void Put32(void* address, uint32_t value) { Put(address, &value, sizeof value); }
static void Put64(void* address, uint64_t value) { Put(address, &value, sizeof value); }
static void PutPointer(void* address, uintptr_t value) { Put(address, &value, sizeof value); }

static void SetPlayerLayout(uint32_t count, uint32_t peers, uint32_t life, uint32_t descriptors, uint32_t capacity)
{
    uint32_t fields[PLAYER_FIELDS] = {count, peers, life, descriptors, 0x3A8, capacity};
    for (size_t i = 0; i < sizeof kPlayerWitnesses / sizeof kPlayerWitnesses[0]; ++i)
    {
        const PlayerWitness* witness = &kPlayerWitnesses[i];
        unsigned char* code = game_image + witness->rva;
        size_t width = witness->field == PLAYER_CAPACITY ? 1 : sizeof(uint32_t);
        Put(code, witness->code, witness->size);
        Put(code + witness->size, &fields[witness->field], width);
    }
}

static void SetPlayerSlot(uint32_t peers, uint32_t life, uint32_t descriptors, uint32_t index,
    uint64_t peer, uint32_t state, EntityDescriptor* descriptor)
{
    Put64(player_manager + peers + index * PLAYER_STRIDE, peer);
    Put32(player_manager + life + index * PLAYER_STRIDE, state);
    PutPointer(player_manager + descriptors + index * sizeof(uintptr_t), (uintptr_t)descriptor);
}

static void Map(unsigned char* header, uint32_t buckets[8][2], uint32_t key, uint32_t index)
{
    buckets[key % 8][0] = key;
    buckets[key % 8][1] = index;
    PutPointer(header, (uintptr_t)buckets);
    Put32(header + 8, 8);
    Put32(header + 12, 0);
    Put32(header + 16, 1);
}

static int ReadMemory(uintptr_t address, void* out, size_t size)
{
    if (!address || (unreadable && address <= unreadable && unreadable - address < size)) return 1;
    memcpy(out, (const void*)address, size);
    return 0;
}

static void Log(HfMod* unused, const char* format, ...)
{
    (void)unused;
    char text[512];
    va_list args;
    va_start(args, format);
    vsnprintf(text, sizeof text, format, args);
    va_end(args);
    if (strstr(text, "No settings resolver call")) ++missing_logs;
    if (strstr(text, "flight settings could not be read")) ++read_logs;
    if (strstr(text, "recovered the local spawn")) ++recovery_logs;
    if (strstr(text, "player-list layout is not reviewed")) ++layout_logs;
    if (strstr(text, "cannot read the player list")) ++player_read_logs;
    if (strstr(text, "cannot resolve the local avatar")) ++player_network_logs;
}

static const char* Build(void) { return "25480438"; }
static uintptr_t Base(const char* name, size_t* size)
{
    (void)size;
    return !strcmp(name, "game.dll") ? (uintptr_t)game_image : 0;
}
static int CodeMatches(uintptr_t address, const char* pattern)
{
    (void)address; (void)pattern;
    return pins_match;
}
static int Subscribe(HfMod* unused, uint32_t kind, HfListener listener, void* user, int32_t priority)
{
    (void)unused; (void)kind; (void)listener; (void)user; (void)priority;
    return 1;
}
static int OnTick(HfMod* unused, HfTickCallback callback, void* user)
{
    (void)unused; (void)user;
    tick_callback = callback;
    return 1;
}
static int OnEvent(HfMod* unused, HfEvent event, HfEventCallback callback, void* user)
{
    (void)unused; (void)user;
    if (event == HF_EVENT_GAME_LOADED) loaded_callback = callback;
    return 0;
}
static uintptr_t Global(HfMod* unused, const char* name)
{
    (void)unused;
    if (!strcmp(name, "PlayerManager")) return (uintptr_t)&player_cell;
    if (!strcmp(name, "LocalUser")) return (uintptr_t)&local_cell;
    if (!strcmp(name, "InventoryManager")) return (uintptr_t)&inventory_cell;
    if (!strcmp(name, "MotionManager")) return (uintptr_t)&motion_cell;
    if (!strcmp(name, "JumppackManager")) return (uintptr_t)&jumper_cell;
    return 0;
}
static uint8_t* GameDescriptor(uint32_t entity)
{
    if (entity == AVATAR) return (uint8_t*)&avatar_descriptor;
    if (entity == PACK) return (uint8_t*)&pack_descriptor;
    if (entity == OTHER) return (uint8_t*)&other_descriptor;
    return NULL;
}
static uintptr_t Function(HfMod* unused, const char* name)
{
    (void)unused;
    return !strcmp(name, "EntityDescriptor") ? (uintptr_t)GameDescriptor : 0;
}
static uint32_t NetworkEntity(HfMod* unused, uint32_t network)
{
    (void)unused;
    return network == 7 || network == 0x8000 ? AVATAR : UINT32_MAX;
}
static int GetLive(HfMod* unused, HfRef target, const HfField* field, HfLiveValue* out)
{
    (void)unused;
    CHECK(target == HF_ENTITY_LIFT850_JUMP_PACK);
    CHECK(field->offset == offsetof(HfJumppack, launch_forward_ratio));
    ++live_reads;
    if (!live_available) return 0;
    memset(out, 0, sizeof *out);
    out->now.type = HF_TYPE_F32;
    out->now.number = live_ratio;
    out->base.number = 0.123;
    return HF_APPLIES_RESPAWN;
}
static void GameSetAvatar(void* manager, uint32_t player, uint32_t avatar)
{
    (void)manager; (void)player; (void)avatar;
}
static void* GameSettings(void* descriptor)
{
    const EntityDescriptor* entity = descriptor;
    return entity && entity->entity == OTHER ? &other_settings : &pack_settings;
}
static void GameFlight(void* manager, uint32_t index, float dt)
{
    if (!use_resolver) return;
    if (nested && index == 0)
    {
        nested = 0;
        flight_hook(manager, 1, dt);
    }
    float value = ((HfJumppack*)settings_hook(&pack_descriptor))->launch_forward_ratio;
    if (index == 1) nested_observed = value;
    else
    {
        observed = value;
        observed_other = ((HfJumppack*)settings_hook(&other_descriptor))->launch_forward_ratio;
    }
}
static void GameTakeoff(void* avatar_state, float dt)
{
    (void)avatar_state; (void)dt;
    if (use_resolver)
        observed_takeoff = ((HfJumppack*)settings_hook(&pack_descriptor))->launch_forward_ratio;
}
static int Hook(HfMod* unused, const char* name, void* detour, void** original, int32_t priority)
{
    (void)unused; (void)priority;
    if (!strcmp(name, "SetPlayerAvatar"))
    {
        avatar_hook = (HfFn_SetPlayerAvatar)detour;
        *original = (void*)GameSetAvatar;
    }
    else if (!strcmp(name, "JumppackSettings"))
    {
        settings_hook = (HfFn_JumppackSettings)detour;
        *original = (void*)GameSettings;
    }
    else if (!strcmp(name, "JumppackFlight"))
    {
        flight_hook = (HfFn_JumppackFlight)detour;
        *original = (void*)GameFlight;
    }
    else if (!strcmp(name, "JumppackTakeOff"))
    {
        takeoff_hook = (HfFn_JumppackTakeOff)detour;
        *original = (void*)GameTakeoff;
    }
    else return 1;
    return 0;
}

static void Velocity(float x, float y, float z)
{
    float value[3] = {x, y, z};
    Put(motion_record, value, sizeof value);
}
static void Equip(uint32_t entity) { Put32(inventory_record + 0x0C, entity); }
static void Update(void) { tick_callback(&mod, 0.016f, NULL); }
static void SimulateFlight(void) { flight_hook(jumper, 0, 0.016f); }

static void Setup(void)
{
    memset(&api, 0, sizeof api);
    memset(g_links, 0, sizeof g_links);
    memset(&g_state, 0, sizeof g_state);
    memset(game_image, 0, sizeof game_image);
    memset(player_manager, 0, sizeof player_manager);
    memset(local_user, 0, sizeof local_user);
    memset(inventory, 0, sizeof inventory);
    memset(motion, 0, sizeof motion);
    memset(jumper, 0, sizeof jumper);
    memset(inventory_record, 0, sizeof inventory_record);
    memset(motion_record, 0, sizeof motion_record);
    memset(flags, 0, sizeof flags);
    memset(inventory_buckets, 0, sizeof inventory_buckets);
    memset(motion_buckets, 0, sizeof motion_buckets);
    memset(jumper_buckets, 0, sizeof jumper_buckets);
    memset(&pack_settings, 0, sizeof pack_settings);
    memset(&other_settings, 0, sizeof other_settings);
    player_descriptor = (EntityDescriptor){0, PLAYER, 0, 0, 1};
    remote_descriptor = (EntityDescriptor){0, OTHER, 0, 0, 1};
    avatar_descriptor = (EntityDescriptor){0, AVATAR, 0, 0, 1};
    pack_descriptor = (EntityDescriptor){HF_ENTITY_LIFT850_JUMP_PACK, PACK, 0, 0, 0};
    other_descriptor = (EntityDescriptor){1, OTHER, 0, 0, 1};
    player_cell = (uintptr_t)player_manager;
    local_cell = (uintptr_t)local_user;
    inventory_cell = (uintptr_t)inventory;
    motion_cell = (uintptr_t)motion;
    jumper_cell = (uintptr_t)jumper;
    motion_descriptors[0] = (uintptr_t)&avatar_descriptor;
    Map(inventory + 0x28, inventory_buckets, AVATAR, 0);
    Map(motion + 0x48A0, motion_buckets, AVATAR, 0);
    Map(jumper + 0x20, jumper_buckets, PACK, 0);
    PutPointer(inventory + 0x50, (uintptr_t)inventory_record);
    Put32(motion + 0x4880, 1);
    PutPointer(motion + 0x48B8, (uintptr_t)motion_descriptors);
    PutPointer(motion + 0x48C8, (uintptr_t)motion_record);
    Put32(jumper + 0x14, 1);
    PutPointer(jumper + 0x50, (uintptr_t)flags);
    Equip(PACK);
    live_ratio = pack_settings.launch_forward_ratio = 0.6f;
    other_settings.launch_forward_ratio = 0.9f;
    live_available = use_resolver = pins_match = 1;
    live_reads = nested = missing_logs = read_logs = 0;
    recovery_logs = layout_logs = player_read_logs = player_network_logs = 0;
    unreadable = 0;
    loaded_callback = NULL; tick_callback = NULL;
    avatar_hook = NULL; settings_hook = NULL; flight_hook = NULL; takeoff_hook = NULL;
    g_descriptor = NULL; g_set_avatar = NULL; g_settings = NULL; g_flight = NULL; g_takeoff = NULL;
    g_context = NULL; g_depth = 0;
    g_game = 0; g_hooks_since = 0; g_motion_reviewed = 0;
    InterlockedExchange(&g_hooks_ready, 0);
    InterlockedExchange(&g_scopes, 0);
    InterlockedExchange(&g_overrides, 0);
    InterlockedExchange(&g_messages, 0);
    api.version = 16; api.size = sizeof api;
    api.log = Log; api.build_id = Build; api.read = ReadMemory; api.global = Global;
    api.module_base = Base; api.code_matches = CodeMatches; api.function = Function;
    api.get_live = GetLive; api.subscribe = Subscribe; api.on_game_thread = OnTick;
    api.on = OnEvent; api.hook_function = Hook; api.entity_of_network = NetworkEntity;
    CHECK(!hellforge_mod_init(&api, &mod));
    CHECK(loaded_callback && tick_callback);
    loaded_callback(&mod, HF_EVENT_GAME_LOADED, NULL);
    CHECK(avatar_hook && settings_hook && flight_hook && takeoff_hook);
    Update();
    MissionStart(&mod, NULL, NULL);
    avatar_hook(player_manager, PLAYER, AVATAR);
}

static HfPlayerEvent LocalPlayer(void)
{
    HfPlayerEvent event = {0};
    event.entity = PLAYER;
    event.local = 1;
    return event;
}

static void TestTakeoff(void)
{
    Setup();
    HfPlayerEvent event = LocalPlayer();
    Equip(0);
    PlayerSpawn(&mod, &event, NULL);
    CHECK(live_reads == 1 && CLOSE(g_state.baseline, 0.6f));
    live_ratio = 0.2f;
    Equip(PACK);
    Velocity(0.049f, 0.0f, 0.0f);
    Update();
    SimulateFlight();
    CHECK(CLOSE(observed, 0.0f));
    Velocity(0.05f, 0.0f, 0.0f);
    Update();
    SimulateFlight();
    CHECK(CLOSE(observed, 0.0f));
    Velocity(0.051f, 0.0f, 0.0f);
    Update();
    SimulateFlight();
    CHECK(CLOSE(observed, 0.6f));
    Velocity(0.01f, 0.0f, 8.0f);
    Update();
    takeoff_hook(NULL, 0.016f);
    CHECK(CLOSE(observed_takeoff, 0.0f));
    nested = 1;
    SimulateFlight();
    CHECK(CLOSE(observed, 0.0f));
    CHECK(CLOSE(nested_observed, 0.6f));
    CHECK(CLOSE(observed_other, 0.9f));
    CHECK(CLOSE(pack_settings.launch_forward_ratio, 0.6f));

    flags[0] = 1;
    Velocity(5.0f, 0.0f, 0.0f);
    Update();
    SimulateFlight();
    CHECK(CLOSE(observed, 0.0f));
    flags[0] = 0;
    Update();
    takeoff_hook(NULL, 0.016f);
    CHECK(CLOSE(observed_takeoff, 0.6f));
    flags[0] = 1;
    Velocity(0.0f, 0.0f, 0.0f);
    Update();
    SimulateFlight();
    CHECK(CLOSE(observed, 0.6f));
    CHECK(CLOSE(pack_settings.launch_forward_ratio, 0.6f));
}

static void TestInstanceAndMission(void)
{
    Setup();
    HfPlayerEvent event = LocalPlayer();
    MissionEnd(&mod, NULL, NULL);
    PlayerSpawn(&mod, &event, NULL);
    CHECK(!g_state.capture_attempted);
    MissionStart(&mod, NULL, NULL);
    avatar_hook(player_manager, PLAYER, AVATAR);
    pack_settings.launch_forward_ratio = 0.73f;
    PlayerSpawn(&mod, &event, NULL);
    CHECK(live_reads == 0 && CLOSE(g_state.baseline, 0.73f));
    pack_settings.launch_forward_ratio = 0.92f;
    Velocity(0.0f, 1.0f, 0.0f);
    Update();
    SimulateFlight();
    CHECK(CLOSE(observed, 0.73f));
    PlayerDown(&mod, &event, NULL);
    PlayerSpawn(&mod, &event, NULL);
    Update();
    SimulateFlight();
    CHECK(CLOSE(observed, 0.73f));
    MissionEnd(&mod, NULL, NULL);
    MissionStart(&mod, NULL, NULL);
    avatar_hook(player_manager, PLAYER, AVATAR);
    PlayerSpawn(&mod, &event, NULL);
    Update();
    SimulateFlight();
    CHECK(CLOSE(observed, 0.92f));
}

static void TestMissedSpawnRecovery(void)
{
    Setup();
    SetPlayerLayout(0x84, 0x2C8, 0x2E0, 0xE8, 4);
    Put32(player_manager + 0x84, 1);
    Put64(local_user + offsetof(HfLocalUser, peer), 0x1234);
    SetPlayerSlot(0x2C8, 0x2E0, 0xE8, 0, 0x1234, 2, &player_descriptor);
    Equip(0);
    live_ratio = pack_settings.launch_forward_ratio = 0.1f;
    Update();
    CHECK(!g_state.spawned && !live_reads && !recovery_logs);

    Put32(player_manager + 0x2E0, 3);
    Update();
    CHECK(g_state.spawned && g_state.captured && live_reads == 1 && recovery_logs == 1);
    CHECK(CLOSE(g_state.baseline, 0.1f) && !g_state.ready);
    live_ratio = 0.9f;
    Equip(PACK);
    Velocity(0.0f, 0.0f, 0.0f);
    Update();
    SimulateFlight();
    CHECK(g_state.ready && CLOSE(observed, 0.0f) && CLOSE(pack_settings.launch_forward_ratio, 0.1f));

    HfPlayerEvent event = LocalPlayer();
    PlayerSpawn(&mod, &event, NULL);
    pack_settings.launch_forward_ratio = 0.75f;
    Velocity(1.0f, 0.0f, 0.0f);
    Update();
    SimulateFlight();
    CHECK(live_reads == 1 && CLOSE(observed, 0.1f) && CLOSE(pack_settings.launch_forward_ratio, 0.75f));

    PlayerDown(&mod, &event, NULL);
    Put32(player_manager + 0x2E0, 2);
    Update();
    CHECK(!g_state.spawned && recovery_logs == 1);
    Put32(player_manager + 0x2E0, 3);
    Update();
    SimulateFlight();
    CHECK(g_state.ready && recovery_logs == 2 && CLOSE(observed, 0.1f));
    CHECK(CLOSE(pack_settings.launch_forward_ratio, 0.75f));
}

static void TestRecoveryValidatesLocalPlayer(void)
{
    Setup();
    SetPlayerLayout(0x84, 0x878, 0x890, 0xE8, 8);
    Put64(local_user + offsetof(HfLocalUser, peer), 0x1234);
    SetPlayerSlot(0x878, 0x890, 0xE8, 0, 0x5678, 3, &remote_descriptor);
    SetPlayerSlot(0x878, 0x890, 0xE8, 4, 0x1234, 3, &player_descriptor);
    avatar_hook(player_manager, OTHER, AVATAR);
    Put32(player_manager + 0x84, 1);
    Update();
    CHECK(!g_state.spawned && !recovery_logs);

    Put32(player_manager + 0x84, 5);
    game_image[0x62C721] ^= 1;
    Update();
    Update();
    CHECK(!g_state.spawned && layout_logs == 1);
    game_image[0x62C721] ^= 1;
    game_image[0x62C733] ^= 1;
    Update();
    CHECK(!g_state.spawned && layout_logs == 1);
    game_image[0x62C733] ^= 1;
    Put32(player_manager + 0x84, 9);
    Update();
    CHECK(!g_state.spawned && player_read_logs == 1);
    Put32(player_manager + 0x84, 5);
    Put32(player_manager + 0x890 + 4 * PLAYER_STRIDE, 2);
    Update();
    CHECK(!g_state.spawned);
    Put32(player_manager + 0x890 + 4 * PLAYER_STRIDE, 3);
    avatar_hook(player_manager, PLAYER, 0);
    api.size = offsetof(HfApi, entity_of_network);
    Update();
    CHECK(!g_state.spawned && player_network_logs == 1);
    api.size = sizeof api;
    Put32(player_manager + 0x3A8 + 4 * 0x20, 0x8000);
    Update();
    CHECK(g_state.ready && g_state.player == PLAYER && recovery_logs == 1);
}

static void TestRecoveryAfterInvalidSpawnEntity(void)
{
    Setup();
    SetPlayerLayout(0x84, 0x2C8, 0x2E0, 0xE8, 4);
    Put32(player_manager + 0x84, 1);
    Put64(local_user + offsetof(HfLocalUser, peer), 0x1234);
    SetPlayerSlot(0x2C8, 0x2E0, 0xE8, 0, 0x1234, 3, &player_descriptor);
    HfPlayerEvent event = LocalPlayer();
    event.entity = 0;
    PlayerSpawn(&mod, &event, NULL);
    CHECK(g_state.spawned && g_state.captured && live_reads == 1);
    Update();
    CHECK(g_state.ready && g_state.player == PLAYER && recovery_logs == 1 && live_reads == 1);

    Setup();
    SetPlayerLayout(0x84, 0x2C8, 0x2E0, 0xE8, 4);
    Put32(player_manager + 0x84, 1);
    Put64(local_user + offsetof(HfLocalUser, peer), 0x1234);
    SetPlayerSlot(0x2C8, 0x2E0, 0xE8, 0, 0x1234, 3, &player_descriptor);
    event = LocalPlayer();
    PlayerSpawn(&mod, &event, NULL);
    avatar_hook(player_manager, PLAYER, 0);
    avatar_hook(player_manager, OTHER, AVATAR);
    SetPlayerSlot(0x2C8, 0x2E0, 0xE8, 0, 0x1234, 3, &remote_descriptor);
    pack_settings.launch_forward_ratio = 0.9f;
    Velocity(1.0f, 0.0f, 0.0f);
    Update();
    SimulateFlight();
    CHECK(g_state.ready && g_state.player == OTHER && recovery_logs == 1);
    CHECK(CLOSE(observed, 0.6f) && CLOSE(pack_settings.launch_forward_ratio, 0.9f));
}

static void TestUnavailableData(void)
{
    Setup();
    HfPlayerEvent event = LocalPlayer();
    Equip(0);
    live_available = 0;
    PlayerSpawn(&mod, &event, NULL);
    Equip(PACK);
    live_available = 1;
    PlayerSpawn(&mod, &event, NULL);
    Update();
    SimulateFlight();
    CHECK(!g_state.ready && live_reads == 1 && CLOSE(observed, 0.6f));

    Setup();
    pack_settings.launch_forward_ratio = NAN;
    PlayerSpawn(&mod, &event, NULL);
    CHECK(!g_state.captured);

    Setup();
    PlayerSpawn(&mod, &event, NULL);
    Velocity(1.0f, 0.0f, 0.0f);
    unreadable = (uintptr_t)motion_record;
    Update();
    SimulateFlight();
    CHECK(!g_state.ready && CLOSE(observed, 0.6f));
    unreadable = 0;
    flags[0] = 1;
    Update();
    SimulateFlight();
    CHECK(!g_state.ready && CLOSE(observed, 0.6f));
    flags[0] = 0;
    Update();
    CHECK(g_state.ready);
    unreadable = (uintptr_t)&pack_settings;
    SimulateFlight();
    CHECK(CLOSE(observed, 0.6f) && read_logs == 1);
}

static void TestOtherPackAndDiagnostics(void)
{
    Setup();
    HfPlayerEvent event = LocalPlayer();
    PlayerSpawn(&mod, &event, NULL);
    pack_descriptor.resource = 1;
    Update();
    SimulateFlight();
    CHECK(!g_state.ready && CLOSE(observed, 0.6f));
    pack_descriptor.resource = HF_ENTITY_LIFT850_JUMP_PACK;
    Update();
    use_resolver = 0;
    SimulateFlight();
    flags[0] = 1;
    Update();
    SimulateFlight();
    flags[0] = 0;
    Update();
    CHECK(missing_logs == 1);
}

static void TestDeferredMotionLayout(void)
{
    Setup();
    HfPlayerEvent event = LocalPlayer();
    PlayerSpawn(&mod, &event, NULL);
    HfFn_JumppackFlight pending = g_flight;
    g_flight = NULL;
    Update();
    CHECK(!g_state.ready);
    g_flight = pending;
    pins_match = 0;
    Update();
    CHECK(!g_state.ready);
    pins_match = 1;
    Update();
    SimulateFlight();
    CHECK(g_state.ready && CLOSE(observed, 0.0f));
}

int main(void)
{
    TestTakeoff();
    TestInstanceAndMission();
    TestMissedSpawnRecovery();
    TestRecoveryValidatesLocalPlayer();
    TestRecoveryAfterInvalidSpawnEntity();
    TestUnavailableData();
    TestOtherPackAndDiagnostics();
    TestDeferredMotionLayout();
    puts("Jump Pack Rework tests passed.");
    return 0;
}
