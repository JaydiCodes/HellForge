#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <stdlib.h>
#include "../src/debug_menu.c"

struct HfMod { const HfApi* api; };

enum { PEER = 77, PLAYER = 5, DROP = 150, SWAP = 153, ROUND_BASE = 276, ROUND_SWAP = 135, GUN = 900, SENTRY = 901, STALE = 902,
    MOD_SENTRY = 151, MOD_EAGLE = 152, MOD_RIFLE = 0x777 };
static uint8_t* image;
static uint8_t modSentry[400], modEagle[400], swap[400], rearm[400], drop[400], sentry[400], support[400], mission[400], mode[0x40], players[0xA00], local[0xC000], hudObject[0x24E340];
static uint8_t history[HISTORY_COUNT + 4], descriptor[16], packageMap[0x100 * 16];
static HfPackageSystem packageSystem = {packageMap, 0x100};
static HfHellpodRack rackRecord;
static HfLoadoutPackage weaponPackage;
static uint32_t playerMap[2] = {PLAYER, 0};
static void *modeCell = mode, *playerCell = players, *userCell = local, *systemCell = &packageSystem;
static uint32_t gameState = HF_STATE_SHIP, role = HF_SESSION_SOLO, fired = ROUND_SWAP, collectedItem;
static int resident, requests, grants, grantWorks = 1, swapped = 1, omitWeaponPackage, sharedRecord;
static HfTickCallback tick;
static HfEventCallback entitiesReady;
static int othersEdit;
static HfWeaponListener onWeapon;
static HfSpawnListener onSpawn;
static uint64_t entityDescriptors[3][2] = {{HF_ENTITY_AR61_TENDERIZER}, {HF_ENTITY_GATLING_SENTRY}, {1}};

static void Log(HfMod* mod, const char* format, ...) {}
static uintptr_t Module(const char* name, size_t* size) { return (uintptr_t)image; }
static int Read(uintptr_t at, void* to, size_t size) { if (at < 0x10000) return 1; memcpy(to, (void*)at, size); return 0; }
static int Write(uintptr_t at, const void* from, size_t size) { memcpy((void*)at, from, size); return 0; }
static int Matches(uintptr_t at, const char* pattern) { return 1; }
static uint32_t State(HfMod* mod) { return gameState; }
static void Session(HfMod* mod, HfSession* out) { out->role = role; }
static uintptr_t DropRow(uint32_t type)
{
    return type == DROP ? (uintptr_t)drop : type == SWAP ? (uintptr_t)swap : type == MOD_SENTRY ? (uintptr_t)modSentry : type == MOD_EAGLE ? (uintptr_t)modEagle : 0;
}
static int Content(HfMod* mod, uint32_t index, HfContent* out)
{
    static const HfContent content[] = {
        {.kind = HF_KIND_STRATAGEM, .id = DROP, .mod = "self", .name = "drop"},
        {.kind = HF_KIND_STRATAGEM, .id = MOD_SENTRY, .mod = "other", .name = "other/sentry", .title = "Modded Sentry"},
        {.kind = HF_KIND_STRATAGEM, .id = MOD_EAGLE, .mod = "other", .name = "other/eagle"},
        {.kind = HF_KIND_PROJECTILE, .id = 400, .mod = "other", .name = "other/round"},
        {.kind = HF_KIND_ITEM, .id = 0x1234, .base = HF_ITEM_AR61_TENDERIZER, .entity = MOD_RIFLE, .mod = "other", .name = "other/rifle"},
        {.kind = HF_KIND_ITEM, .id = 0x1235, .base = HF_ITEM_G6_FRAG, .entity = 0x778, .mod = "other", .name = "other/grenade"}};
    if (index >= COUNT(content)) return 0;
    *out = content[index];
    return 1;
}
static int On(HfMod* mod, HfEvent event, HfEventCallback callback, void* user) { entitiesReady = callback; return 0; }
static HfRef Register(HfMod* mod, const HfEntityDef* def) { return 42; }
static uint32_t AddStratagem(HfMod* mod, const HfStratagem* def)
{
    if (!def->payload) return SWAP;
    assert(def->payload[0] == 42);
    return DROP;
}
static int OnTick(HfMod* mod, HfTickCallback callback, void* user) { tick = callback; return 1; }
static int Subscribe(HfMod* mod, uint32_t kind, HfListener listener, void* user, int32_t priority)
{
    if (kind == HF_ON_WEAPON) onWeapon = (HfWeaponListener)(void*)listener;
    if (kind == HF_ON_SPAWN) onSpawn = (HfSpawnListener)(void*)listener;
    return 0;
}
static void* Record(HfMod* mod, HfRef entity, const char* component, uint32_t layout, uint32_t size)
{
    if (strcmp(component, "LoadoutPackageComponentData")) return entity == 42 ? &rackRecord : NULL;
    weaponPackage.package = entity;
    return sharedRecord ? NULL : &weaponPackage;
}
static int GetStat(HfMod* mod, const HfStat* stat, HfLiveValue* out) { return 0; }
static int GetLive(HfMod* mod, HfRef target, const HfField* field, HfLiveValue* out)
{
    memset(out, 0, sizeof *out);
    if (!strcmp(field->component, "ProjectileWeaponComponentData"))
    {
        /* As in the loader, another mod's edit is the base. */
        out->base = (HfValue)HF_U32(othersEdit ? ROUND_SWAP : ROUND_BASE);
        out->mod = othersEdit ? "other" : NULL;
        out->now = (HfValue)HF_U32(swapped ? ROUND_SWAP : ROUND_BASE);
    }
    else return 0;
    return 1;
}
static uintptr_t Global(HfMod* mod, const char* name)
{
    return !strcmp(name, "GameMode") ? (uintptr_t)&modeCell : !strcmp(name, "PlayerManager") ? (uintptr_t)&playerCell :
        !strcmp(name, "LocalUser") ? (uintptr_t)&userCell : (uintptr_t)&systemCell;
}
static void RequestPackage(void* system, const uint64_t* ids, uint32_t count) { assert(count == 1 && *ids); ++requests; }
static uint32_t Loaded(uint64_t id) { return resident; }
static uint32_t Fired(uint64_t unused, uint32_t weapon) { return fired; }
static uint8_t* Describe(uint32_t entity) { return entity >= GUN && entity <= STALE ? (uint8_t*)entityDescriptors[entity - GUN] : NULL; }
static uintptr_t Function(HfMod* mod, const char* name)
{
    return !strcmp(name, "RequestPackages") ? (uintptr_t)RequestPackage : !strcmp(name, "PackageHasLoaded") ? (uintptr_t)Loaded :
        !strcmp(name, "WeaponProjectileType") ? (uintptr_t)Fired : (uintptr_t)Describe;
}

static uint8_t* Loadout(void) { return history + RECORD_LOADOUT; }
static uint32_t* Entries(void) { return (uint32_t*)(Loadout() + SLOT_COUNT); }
static uint32_t* Entry(uint32_t i) { return (uint32_t*)(Loadout() + SLOTS + i * SLOT_STRIDE); }

static uint32_t FakePackages(uint64_t* out, uint32_t type, uint32_t unused, uint32_t level)
{
    HfStratagemSettings row;
    assert(Row(type, &row));
    out[0] = 0x1000 + type;
    if (!row.loads_item) return 1;
    collectedItem = row.loads_item;
    if (omitWeaponPackage) return 1;
    for (size_t i = 0; i < COUNT(weaponItems); ++i) if (weaponItems[i].id == row.loads_item) out[1] = weaponItems[i].entity;
    if (row.loads_item == 0x1234) out[1] = MOD_RIFLE;
    return 2;
}
static void FakeGrant(uintptr_t owner, uint32_t player, const GrantEntry* entries, uint32_t count)
{
    assert(owner && player == PLAYER && count && count <= 2);
    ++grants;
    for (uint32_t i = 0; i < count; ++i)
    {
        assert(entries[i].mission_grant == 1 && !entries[i].override_uses);
        if (grantWorks) *Entry((*Entries())++) = entries[i].type;
    }
}

static void SetRow(uint8_t* row, uint32_t type, uint32_t hud)
{
    HfStratagemSettings settings = {.type = type, .uses = UINT32_MAX, .code_length = 5, .delivery = 2, .hud_type = hud};
    memcpy(row, &settings, sizeof settings);
}

/* Lays the reviewed cells and code out in an image the size the mod reads. */
static void BuildImage(void)
{
    image = calloc(1, HISTORY_CELL + 0x100);
    assert(image);
    SetRow(drop, DROP, HUD_SUPPLY);
    /* Its reference names the row's own package, which the game lists once. */
    ((HfStratagemSettings*)drop)->package = 0x1000 + DROP;
    *(uint32_t*)(drop + 0x180) = 1;
    SetRow(sentry, HF_STRATAGEM_AG16_GATLING_SENTRY, HUD_DEFENSIVE);
    SetRow(support, HF_STRATAGEM_M105_STALWART, HUD_SUPPLY);
    SetRow(mission, HF_STRATAGEM_RESUPPLY, 1);
    SetRow(swap, SWAP, HUD_DEFENSIVE);
    ((HfStratagemSettings*)swap)->package = 0x5555;
    SetRow(modSentry, MOD_SENTRY, HUD_DEFENSIVE);
    SetRow(modEagle, MOD_EAGLE, HUD_OFFENSIVE);
    ((HfStratagemSettings*)modEagle)->delivery = DELIVERY_EAGLE;
    SetRow(rearm, HF_STRATAGEM_EAGLE_REARM, 1);
    /* The table must be within a 32-bit displacement of the image, so it lives in unused room there. */
    uint8_t** table = (uint8_t**)(image + 0x3000000);
    table[HF_STRATAGEM_AG16_GATLING_SENTRY] = sentry;
    table[HF_STRATAGEM_M105_STALWART] = support;
    table[HF_STRATAGEM_RESUPPLY] = mission;
    table[HF_STRATAGEM_EAGLE_REARM] = rearm;
    const int32_t displacement = 0x3000000 - (STRATAGEM_TABLE_LEA + 7);
    memcpy(image + STRATAGEM_TABLE_LEA + 3, &displacement, 4);
    const uint32_t values[] = {kPlayerLayouts[0].peers, kPlayerLayouts[0].lifecycle, kPlayerLayouts[0].capacity,
        offsetof(HfPlayerManager, count), PLAYER_SLOT_DESCRIPTOR, PLAYER_SLOT_AVATAR_NETWORK};
    for (size_t i = 0; i < COUNT(kPlayerWitnesses); ++i)
    {
        const PlayerWitness* w = &kPlayerWitnesses[i];
        memcpy(image + w->rva, w->code, w->size);
        memcpy(image + w->rva + w->size, &values[w->field], w->field == PLAYER_FIELD_CAPACITY ? 1 : 4);
    }
    *(void**)(image + HUD_CELL) = hudObject;
    hudObject[HUD_READY] = 1;
    *(void**)(image + GRANT_OWNER) = image;
    *(void**)(image + HISTORY_CELL) = history;
    *(uint32_t*)(history + HISTORY_COUNT) = 1;
    *(uint64_t*)history = PEER;
    ((HfGameMode*)mode)->mode = 1;
    ((HfGameMode*)mode)->mission = mode;
    *(uint64_t*)(local + offsetof(HfLocalUser, peer)) = PEER;
    ((HfPlayerManager*)players)->count = 1;
    *(uint64_t*)(players + kPlayerLayouts[0].peers) = PEER;
    *(uint32_t*)(players + kPlayerLayouts[0].lifecycle) = 3;
    *(uint32_t*)(descriptor + 8) = PLAYER;
    *(void**)(players + PLAYER_SLOT_DESCRIPTOR) = descriptor;
    *(void**)(players + 0xD0) = playerMap;
    *(uint32_t*)(players + 0xD8) = 1;
}

static void Run(int polls) { while (polls--) tick(self, 0.26f, NULL); }
static const DbgItem* Find(DbgCategory category, uint32_t id)
{
    size_t count;
    const DbgItem* list = DbgItems(&count);
    for (size_t i = 0; i < count; ++i) if (list[i].category == category && list[i].id == id) return &list[i];
    return NULL;
}
static DbgState Status(void) { DbgStatus s; DbgGetStatus(&s); return s.state; }
static void Reset(uint32_t count) { *Entries() = count; for (uint32_t i = 0; i < count; ++i) *Entry(i) = 200 + i; }

int main(void)
{
    BuildImage();
    static HfApi api;
    api = (HfApi){.version = HF_MOD_SDK_VERSION, .size = sizeof api, .log = Log, .module_base = Module, .read = Read,
        .write = Write, .code_matches = Matches, .game_state = State, .session = Session, .stratagem_row = DropRow,
        .register_entity = Register, .add_stratagem = AddStratagem, .on_game_thread = OnTick, .subscribe = Subscribe,
        .record = Record, .get_live = GetLive, .get_stat = GetStat, .global = Global, .function = Function, .content = Content, .on = On};
    HfMod mod = {&api};
    assert(!DbgInit(&api, &mod) && tick && onWeapon && onSpawn);
    Reset(6);
    swapped = 0;
    entitiesReady(&mod, HF_EVENT_ENTITIES_READY, NULL);
    swapped = othersEdit = 1;

    /* On the ship: rows are sorted by section, mission rows left out, and nothing can be requested. */
    Run(1);
    const DbgItem* gatling = Find(DBG_DEFENSE, HF_STRATAGEM_AG16_GATLING_SENTRY);
    const DbgItem* tenderizer = Find(DBG_PRIMARY, HF_ITEM_AR61_TENDERIZER);
    assert(gatling && tenderizer && tenderizer->entity == HF_ENTITY_AR61_TENDERIZER);
    assert(Find(DBG_SUPPORT, HF_STRATAGEM_M105_STALWART) && !Find(DBG_SUPPORT, HF_STRATAGEM_RESUPPLY));
    assert(Find(DBG_SIDEARM, HF_ITEM_P2_PEACEMAKER) && Find(DBG_PRIMARY, HF_ITEM_AR23_LIBERATOR));
    assert(!DbgRequest(tenderizer, 0));
    nativePackages = FakePackages;
    nativeGrant = FakeGrant;

    /* A weapon: nothing reaches the pod before its assets are in, and the row gets its own item back. */
    gameState = HF_STATE_MISSION;
    Run(1);
    assert(DbgRequest(tenderizer, 0) && !DbgRequest(gatling, 0));
    Run(3);
    assert(Status() == DBG_WORKING && requests == 2 && !grants && !rackRecord.slot0_item);
    assert(collectedItem == HF_ITEM_AR61_TENDERIZER && !((HfStratagemSettings*)drop)->loads_item);
    resident = 1;
    Run(1);
    assert(Status() == DBG_READY && grants == 1 && *Entry(6) == DROP && rackRecord.slot0_item == HF_ENTITY_AR61_TENDERIZER);

    /* Another weapon reuses the drop; a stratagem already listed is not added twice. */
    assert(DbgRequest(Find(DBG_SIDEARM, HF_ITEM_P2_PEACEMAKER), 0));
    Run(1);
    assert(Status() == DBG_READY && grants == 1 && requests == 3 && rackRecord.slot0_item == HF_ENTITY_P2_PEACEMAKER);
    for (int i = 0; i < 2; ++i) { assert(DbgRequest(gatling, 0)); Run(1); }
    assert(Status() == DBG_READY && grants == 2 && *Entry(7) == HF_STRATAGEM_AG16_GATLING_SENTRY);

    /* Mod content is listed and works like the game's; an Eagle brings its rearm. The drop itself is not offered. */
    const DbgItem* modRifle = Find(DBG_PRIMARY, 0x1234);
    const DbgItem* sentryOfMod = Find(DBG_DEFENSE, MOD_SENTRY);
    assert(modRifle && modRifle->entity == MOD_RIFLE && !strcmp(modRifle->mod, "other") && !Find(DBG_SUPPORT, DROP));
    assert(sentryOfMod && !strcmp(sentryOfMod->name, "Modded Sentry") && !strcmp(DbgProjectileName(400), "other/round"));
    assert(DbgRequest(modRifle, 0)); Run(1);
    assert(Status() == DBG_READY && rackRecord.slot0_item == MOD_RIFLE && rackRecord.spawn_count == 1 && !rackRecord.slot1_item);
    assert(DbgRequest(sentryOfMod, 0)); Run(1);
    assert(Status() == DBG_READY && *Entry(8) == MOD_SENTRY);
    assert(DbgRequest(Find(DBG_OFFENSE, MOD_EAGLE), 0)); Run(1);
    assert(Status() == DBG_READY && *Entry(9) == HF_STRATAGEM_EAGLE_REARM && *Entry(10) == MOD_EAGLE && *Entries() == 11);

    /* The Debug Stratagem takes one slot, whatever it becomes, and keeps its identity and packages. */
    const HfStratagemSettings* shared = (const HfStratagemSettings*)swap;
    ((HfStratagemSettings*)support)->icon = 0x99;
    ((HfStratagemSettings*)support)->package = 0x6666;
    ((HfStratagemSettings*)support)->cooldown = 300;
    assert(DbgRequest(sentryOfMod, 1)); Run(1);
    assert(Status() == DBG_READY && *Entries() == 12 && *Entry(11) == SWAP && shared->hud_type == HUD_DEFENSIVE);
    assert(DbgRequest(Find(DBG_SUPPORT, HF_STRATAGEM_M105_STALWART), 1)); Run(1);
    assert(Status() == DBG_READY && *Entries() == 12 && shared->type == SWAP && shared->icon == 0x99 &&
        shared->hud_type == HUD_SUPPLY && shared->package == 0x5555 && !shared->cooldown);
    assert(DbgRequest(Find(DBG_OFFENSE, MOD_EAGLE), 1)); Run(1);
    assert(Status() == DBG_READY && *Entries() == 12 && shared->icon == 0x99);

    /* A weapon with a backpack brings it; the next weapon does not. */
    assert(DbgRequest(Find(DBG_SUPPORT_WEAPON, HF_ITEM_RL77_AIRBURST_ROCKET_LAUNCHER), 0)); Run(1);
    assert(Status() == DBG_READY && rackRecord.slot0_item == HF_ENTITY_RL77_AIRBURST_ROCKET_LAUNCHER &&
        rackRecord.slot1_item == HF_ENTITY_AIRBURST_ROCKET_BACKPACK && rackRecord.spawn_count == 2);
    int packageHeld = 0;
    for (size_t i = 0; i < heldCount; ++i) packageHeld |= heldPackages[i] == 0xE12F82D7C0C7BC63ull;
    assert(packageHeld);
    assert(DbgRequest(tenderizer, 0)); Run(1);
    assert(rackRecord.spawn_count == 1 && !rackRecord.slot1_item);
    const int grantsBefore = grants, requestsBefore = requests;

    /* Refusals leave the pod and the list alone. */
    const uint64_t kept = rackRecord.slot0_item;
    omitWeaponPackage = 1;
    assert(DbgRequest(tenderizer, 0)); Run(1);
    assert(Status() == DBG_READY && HasPackage(HF_ENTITY_AR61_TENDERIZER) && !((HfStratagemSettings*)drop)->loads_item);
    sharedRecord = 1;
    assert(DbgRequest(tenderizer, 0)); Run(1);
    assert(Status() == DBG_FAILED && rackRecord.slot0_item == kept);
    omitWeaponPackage = 0;
    assert(DbgRequest(tenderizer, 0)); Run(1);
    assert(Status() == DBG_READY && rackRecord.slot0_item == HF_ENTITY_AR61_TENDERIZER);
    sharedRecord = 0;
    Reset(DBG_MISSION_ENTRIES);
    assert(DbgRequest(gatling, 0)); Run(1);
    assert(Status() == DBG_FAILED && grants == grantsBefore);
    Reset(6);
    grantWorks = 0;
    assert(DbgRequest(gatling, 0)); Run(1);
    assert(Status() == DBG_FAILED && *Entries() == 6);
    grantWorks = 1;
    memset(packageMap, 1, sizeof packageMap);
    assert(DbgRequest(gatling, 0)); Run(1);
    assert(Status() == DBG_FAILED && requests == requestsBefore);
    memset(packageMap, 0, sizeof packageMap);
    role = HF_SESSION_HOST;
    Run(1);
    assert(!DbgRequest(gatling, 0) && Status() == DBG_FAILED);
    role = HF_SESSION_SOLO;

    /* Held weapon: a fired swap, one the game ignores, and no swap. */
    DbgCheck list[DBG_MAX_CHECKS];
    const HfWeaponEvent hold = {.entity = GUN, .resource = HF_ENTITY_AR61_TENDERIZER};
    onWeapon(&mod, &hold, NULL);
    Run(1);
    assert(DbgChecks(list, DBG_MAX_CHECKS) == 1 && list[0].result == DBG_SWAP_OK && list[0].held &&
        list[0].base == ROUND_BASE && list[0].fired == ROUND_SWAP);
    fired = ROUND_BASE;
    Run(1);
    assert(DbgChecks(list, DBG_MAX_CHECKS) == 1 && list[0].result == DBG_SWAP_WRONG);
    const HfWeaponEvent nothing = {0};
    onWeapon(&mod, &nothing, NULL);

    /* A spawned gun a mod changed is checked once it settles; one that is gone is not asked about. */
    const HfSpawnEvent spawn = {.entity = SENTRY, .resource = HF_ENTITY_GATLING_SENTRY, .authority = 1};
    const HfSpawnEvent gone = {.entity = STALE, .resource = HF_ENTITY_AMG43_MACHINE_GUN_SENTRY, .authority = 1};
    onSpawn(&mod, &spawn, NULL);
    onSpawn(&mod, &gone, NULL);
    Run(2);
    assert(DbgChecks(list, DBG_MAX_CHECKS) == 1);
    Run(4);
    assert(DbgChecks(list, DBG_MAX_CHECKS) == 2 && list[0].resource == HF_ENTITY_GATLING_SENTRY && !list[0].held &&
        list[0].result == DBG_SWAP_WRONG && !list[1].held);
    swapped = othersEdit = 0;
    onWeapon(&mod, &hold, NULL);
    Run(1);
    assert(DbgChecks(list, DBG_MAX_CHECKS) == 2 && list[0].result == DBG_SWAP_UNCHANGED);

    /* Leaving the mission drops the work in progress. */
    resident = 0;
    assert(DbgRequest(gatling, 0));
    Run(1);
    assert(Status() == DBG_WORKING);
    gameState = HF_STATE_SHIP;
    Run(1);
    assert(Status() == DBG_IDLE && !working && !DbgRequest(gatling, 0));
    puts("PASS debug menu: drops, grants, refusals and projectile checks");
    return 0;
}
