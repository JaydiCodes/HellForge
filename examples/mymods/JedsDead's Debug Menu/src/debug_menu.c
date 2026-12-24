#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "debug_menu.h"
#include "hellforge_content.h"
/* Shared with Spend My Resources: the reviewed player layouts, including Complex Operations' moved one. */
#include "compat/mods.c"
#include "compat/player_layout.c"

#define COUNT(array) (sizeof(array) / sizeof *(array))

static const DbgItem weaponItems[] = {
#include "debug_weapons.inc"
};
static const struct { uint32_t type; const char* name; } stratagemNames[] = {
#include "debug_stratagems.inc"
};
static const struct { uint64_t resource; const char* name; } entityNames[] = {
#include "debug_entities.inc"
};
static const struct { uint32_t type; const char* name; } projectileNames[] = {
#include "debug_projectiles.inc"
};
static const struct { uint64_t weapon, backpack, package; } backpacks[] = {
#include "debug_backpacks.inc"
};

/* Build 25480438, as reviewed for Spend My Resources' Extra Stratagem Slot (extra_slot.c, loadout.c). */
enum {
    NATIVE_PACKAGES = 0x1753080, STRATAGEM_TABLE_LEA = 0x175309C,
    NATIVE_GRANT = 0x66F190, NATIVE_GRANT_LIMIT = 0x66F28E, GRANT_OWNER = 0x33266D0,
    HUD_CELL = 0x346D538, HUD_READY = 0x24E334, HISTORY_CELL = 0x347CE50, HISTORY_COUNT = 0x2D200,
    RECORD_STRIDE = 0x1690, RECORD_LOADOUT = 0x38, MAX_RECORDS = 32,
    SLOTS = 0x188, SLOT_STRIDE = 0x30, SLOT_COUNT = 0x788, MAX_SLOTS = 32,
    VANILLA_STRATAGEMS = 149, DELIVERY_EAGLE = 0, DELIVERY_MISSION = 4, DELIVERY_REARM = 7,
    HUD_OFFENSIVE = 0, HUD_SUPPLY = 2, HUD_DEFENSIVE = 3, HUD_SPECIAL = 4, MOD_ITEMS = 256, MOD_NAMES = 512,
    DEPENDENCY_LIMIT = 32, PACKAGE_LIMIT = 128, HELD_LIMIT = 512, SEEN_LIMIT = 512, WATCH_LIMIT = 64
};
/* A pod that brings a weapon and its backpack; with a spawn count of 1 it brings the weapon alone. */
#define AIRBURST_RACK 0xCA6E81E2B3E22B18ull
#define SUPPORT_HELLPOD 0x73F8498BFFDCF415ull
#define PACKAGE_TIMEOUT 60.0f

typedef struct GrantEntry {
    uint32_t type, uses;
    uint8_t override_uses, mission_grant;
    uint8_t reserved[SLOT_STRIDE - 10];
} GrantEntry;
_Static_assert(sizeof(GrantEntry) == SLOT_STRIDE && offsetof(GrantEntry, mission_grant) == 9, "Native grant entry layout");

typedef struct Context {
    uintptr_t owner, loadout;
    uint32_t player, count, picks[MAX_SLOTS];
} Context;

typedef struct Watch { uint32_t entity; uint64_t resource; float delay; } Watch;

static HfMod* self;
static const HfApi* hf;
static uintptr_t game;
static uint32_t (*nativePackages)(uint64_t* out, uint32_t type, uint32_t unused, uint32_t level);
static void (*nativeGrant)(uintptr_t owner, uint32_t player, const GrantEntry* entries, uint32_t count);
static HfFn_RequestPackages requestPackages;
static HfFn_PackageHasLoaded packageLoaded;
static HfFn_WeaponProjectileType firedType;
static HfFn_EntityDescriptor describe;
static int prepared;
static const char* unavailable;

static uint64_t dropPayload[2];
static HfRef dropRack;
static uint32_t dropType, swapType;

/* Shared with the menu's thread, under lock. */
static SRWLOCK lock = SRWLOCK_INIT;
static DbgItem items[COUNT(weaponItems) + COUNT(stratagemNames) + MOD_ITEMS];
static size_t itemCount;
static struct { uint32_t type; const char* name; } modProjectiles[MOD_NAMES];
static size_t modProjectileCount;
static DbgItem requested;
static int hasRequest, requestReuse;
static DbgStatus status = {.entries = -1};
static DbgCheck checks[DBG_MAX_CHECKS];
static size_t checkCount;

/* Game thread only. */
static DbgItem job;
static int working, jobPrepared, jobReuse;
static float jobSeconds, poll;
static uint64_t jobPackages[PACKAGE_LIMIT];
static size_t jobPackageCount;
static uint64_t heldPackages[HELD_LIMIT];
static size_t heldCount;
static Watch watches[WATCH_LIMIT];
static size_t watchCount;
static struct { uint64_t resource; int changed; } seen[SEEN_LIMIT];
static size_t seenCount;
static uint32_t heldEntity;
static uint64_t heldResource;
static int inMission;
/* The rounds from before any live edit: get_live's base is another mod's edit once there is one. */
static uint32_t baseRounds[COUNT(entityNames)], dominatorBase;
static struct { uint64_t resource; const char* name; } modEntities[MOD_NAMES];
static size_t modEntityCount;

static uintptr_t Pointer(uintptr_t at)
{
    uintptr_t value = 0;
    return at && !hf->read(at, &value, sizeof value) ? value : 0;
}

static int Read32(uintptr_t at, uint32_t* value) { return !hf->read(at, value, sizeof *value); }

static void Report(DbgState state, const char* format, ...)
{
    char text[sizeof status.message];
    va_list args;
    va_start(args, format);
    vsnprintf(text, sizeof text, format, args);
    va_end(args);
    AcquireSRWLockExclusive(&lock);
    const int changed = status.state != state || strcmp(status.message, text) != 0;
    status.state = state;
    memcpy(status.message, text, sizeof text);
    ReleaseSRWLockExclusive(&lock);
    if (changed) hf->log(self, "%s", text);
}

const DbgItem* DbgItems(size_t* count)
{
    AcquireSRWLockShared(&lock);
    *count = itemCount;
    ReleaseSRWLockShared(&lock);
    return items;
}

int DbgRequest(const DbgItem* item, int reuse)
{
    AcquireSRWLockExclusive(&lock);
    const int accepted = item && !hasRequest && status.available && status.state != DBG_WORKING;
    if (accepted)
    {
        requested = *item;
        requestReuse = reuse;
        hasRequest = 1;
    }
    ReleaseSRWLockExclusive(&lock);
    return accepted;
}

void DbgGetStatus(DbgStatus* out)
{
    AcquireSRWLockShared(&lock);
    *out = status;
    ReleaseSRWLockShared(&lock);
}

size_t DbgChecks(DbgCheck* out, size_t capacity)
{
    AcquireSRWLockShared(&lock);
    const size_t count = checkCount < capacity ? checkCount : capacity;
    memcpy(out, checks, count * sizeof *out);
    ReleaseSRWLockShared(&lock);
    return count;
}

void DbgClearChecks(void)
{
    AcquireSRWLockExclusive(&lock);
    checkCount = 0;
    ReleaseSRWLockExclusive(&lock);
}

const char* DbgProjectileName(uint32_t type)
{
    for (size_t i = 0; i < COUNT(projectileNames); ++i)
        if (projectileNames[i].type == type) return projectileNames[i].name;
    const char* name = NULL;
    AcquireSRWLockShared(&lock);
    for (size_t i = 0; !name && i < modProjectileCount; ++i)
        if (modProjectiles[i].type == type) name = modProjectiles[i].name;
    ReleaseSRWLockShared(&lock);
    return name;
}

static uintptr_t Row(uint32_t type, HfStratagemSettings* row)
{
    uintptr_t at;
    if (type > VANILLA_STRATAGEMS) at = hf->stratagem_row(type);
    else
    {
        /* The table the game's own code names, which HellForge may have moved. */
        const uintptr_t lea = game + STRATAGEM_TABLE_LEA;
        int32_t displacement;
        if (hf->read(lea + 3, &displacement, sizeof displacement)) return 0;
        at = Pointer(lea + 7 + displacement + (uintptr_t)type * sizeof(uintptr_t));
    }
    return at && !hf->read(at, row, sizeof *row) && row->type == type ? at : 0;
}

static void Prepare(void)
{
    if (prepared) return;
    prepared = 1;
    game = hf->module_base("game.dll", NULL);
    requestPackages = hf_fn_RequestPackages(self);
    packageLoaded = hf_fn_PackageHasLoaded(self);
    firedType = hf_fn_WeaponProjectileType(self);
    describe = hf_fn_EntityDescriptor(self);
    if (!game || !hf->code_matches(game + NATIVE_PACKAGES,
            "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 48 89 7C 24 20 41 56 48 83 EC 20 33 FF") ||
        !hf->code_matches(game + STRATAGEM_TABLE_LEA, "4C 8D 05") ||
        !hf->code_matches(game + STRATAGEM_TABLE_LEA + 7, "4C 8B F1 41 8B E9") ||
        !hf->code_matches(game + NATIVE_GRANT, "48 89 5C 24 20 48 89 4C 24 08 55 56 57 41 54 41 55") ||
        !hf->code_matches(game + NATIVE_GRANT_LIMIT, "83 FD 10 41 0F 43 ED") || !requestPackages || !packageLoaded)
    {
        unavailable = "This game build's stratagem code is not the reviewed one; nothing can be added.";
        hf->log(self, "%s", unavailable);
        return;
    }
    nativePackages = (uint32_t (*)(uint64_t*, uint32_t, uint32_t, uint32_t))(game + NATIVE_PACKAGES);
    nativeGrant = (void (*)(uintptr_t, uint32_t, const GrantEntry*, uint32_t))(game + NATIVE_GRANT);
}

static size_t AddStratagemItem(size_t count, uint32_t type, const char* name, const char* mod)
{
    HfStratagemSettings row;
    if (count == COUNT(items) || type == dropType || type == swapType || !Row(type, &row) || !row.uses || !row.code_length ||
        row.code_length > 9 || row.delivery == DELIVERY_MISSION || row.delivery >= DELIVERY_REARM ||
        (row.hud_type != HUD_OFFENSIVE && row.hud_type != HUD_SUPPLY && row.hud_type != HUD_DEFENSIVE &&
            row.hud_type != HUD_SPECIAL)) return count;
    const DbgCategory category = row.hud_type == HUD_OFFENSIVE ? DBG_OFFENSE :
        row.hud_type == HUD_DEFENSIVE ? DBG_DEFENSE : DBG_SUPPORT;
    items[count] = (DbgItem){category, type, 0, name, mod};
    return count + 1;
}

/* An added weapon belongs where the one it copies does. Copies of throwables are left out: the pod cannot bring one. */
static size_t AddWeaponItem(size_t count, const HfContent* entry, const char* name)
{
    const uint64_t entity = entry->entity ? entry->entity : hf->weapon_entity((uint32_t)entry->id);
    for (size_t i = 0; entity && count < COUNT(items) && i < COUNT(weaponItems); ++i)
    {
        if (weaponItems[i].id != entry->base) continue;
        items[count] = (DbgItem){weaponItems[i].category, (uint32_t)entry->id, entity, name, entry->mod};
        return count + 1;
    }
    return count;
}

static void NameEntity(uint64_t resource, const char* name)
{
    if (!resource || modEntityCount == COUNT(modEntities)) return;
    modEntities[modEntityCount].resource = resource;
    modEntities[modEntityCount++].name = name;
}

/* Strings of mod content live as long as the session. */
static size_t AddModContent(size_t count, size_t* projectiles)
{
    HfContent entry = {.size = sizeof entry};
    for (uint32_t i = 0; hf->content(self, i, &entry); ++i, entry = (HfContent){.size = sizeof entry})
    {
        const char* name = entry.title && entry.title[0] ? entry.title : entry.name;
        if (entry.kind == HF_KIND_STRATAGEM) count = AddStratagemItem(count, (uint32_t)entry.id, name, entry.mod);
        else if (entry.kind == HF_KIND_ENTITY) NameEntity(entry.id, name);
        else if (entry.kind == HF_KIND_ITEM)
        {
            count = AddWeaponItem(count, &entry, name);
            NameEntity(entry.entity, name);
        }
        else if (entry.kind == HF_KIND_PROJECTILE && *projectiles < COUNT(modProjectiles))
        {
            modProjectiles[*projectiles].type = (uint32_t)entry.id;
            modProjectiles[(*projectiles)++].name = name;
        }
    }
    return count;
}

static void ListContent(void)
{
    if (!nativeGrant || itemCount > COUNT(weaponItems)) return;
    size_t count = COUNT(weaponItems), projectiles = 0;
    for (size_t i = 0; i < COUNT(stratagemNames); ++i)
        count = AddStratagemItem(count, stratagemNames[i].type, stratagemNames[i].name, NULL);
    const size_t vanilla = count;
    modEntityCount = 0;
    count = AddModContent(count, &projectiles);
    AcquireSRWLockExclusive(&lock);
    itemCount = count;
    modProjectileCount = projectiles;
    ReleaseSRWLockExclusive(&lock);
    hf->log(self, "Listed %u vanilla and %u modded weapons and stratagems.", (unsigned)vanilla, (unsigned)(count - vanilla));
}

static int ReadPicks(Context* context)
{
    if (!Read32(context->loadout + SLOT_COUNT, &context->count) || context->count > MAX_SLOTS) return 0;
    for (uint32_t i = 0; i < context->count; ++i)
        if (!Read32(context->loadout + SLOTS + i * SLOT_STRIDE, &context->picks[i])) return 0;
    return 1;
}

static uintptr_t FindLoadout(uint64_t peer)
{
    const uintptr_t history = Pointer(game + HISTORY_CELL);
    uint32_t count;
    if (!history || !Read32(history + HISTORY_COUNT, &count) || count > MAX_RECORDS) return 0;
    for (uint32_t i = 0; i < count; ++i)
    {
        const uintptr_t record = history + (uintptr_t)i * RECORD_STRIDE;
        if (Pointer(record) == peer) return record + RECORD_LOADOUT;
    }
    return 0;
}

/* The deployed local player and its mission stratagem list. */
static int ReadContext(Context* context)
{
    const uintptr_t mode = (uintptr_t)hf_global_GameMode(self), players = (uintptr_t)hf_global_PlayerManager(self);
    const uintptr_t user = (uintptr_t)hf_global_LocalUser(self), hud = Pointer(game + HUD_CELL);
    const PlayerLayout* layout = FindPlayerLayout(self, game);
    uint32_t id, count, mapped, life = 0;
    uint8_t hudReady;
    context->owner = Pointer(game + GRANT_OWNER);
    if (!mode || !players || !user || !hud || !layout || !context->owner ||
        !Read32(mode + offsetof(HfGameMode, mode), &id) || id != 1 || !Pointer(mode + offsetof(HfGameMode, mission)) ||
        hf->read(hud + HUD_READY, &hudReady, 1) || hudReady != 1 ||
        !Read32(players + offsetof(HfPlayerManager, count), &count) || count > layout->capacity ||
        !Read32(players + 0xD8, &mapped) || !mapped || mapped > 4096) return 0;
    const uint64_t peer = Pointer(user + offsetof(HfLocalUser, peer));
    context->player = 0;
    for (uint32_t i = 0; peer && i < count; ++i)
    {
        if (Pointer(players + layout->peers + i * PLAYER_SLOT_PEER_STRIDE) != peer) continue;
        const uintptr_t descriptor = Pointer(players + PLAYER_SLOT_DESCRIPTOR + i * sizeof descriptor);
        if (!descriptor || !Read32(descriptor + 8, &context->player) ||
            !Read32(players + layout->lifecycle + i * PLAYER_SLOT_PEER_STRIDE, &life)) return 0;
        break;
    }
    if (!context->player || life != 3) return 0;
    const uintptr_t map = Pointer(players + 0xD0);
    int found = 0;
    for (uint32_t i = 0; map && !found && i < mapped; ++i)
    {
        uint32_t entity;
        if (!Read32(map + i * 8ull, &entity)) return 0;
        found = entity == context->player;
    }
    context->loadout = found ? FindLoadout(peer) : 0;
    return context->loadout && ReadPicks(context) && context->count && context->count <= DBG_MISSION_ENTRIES;
}

static int HasPick(const Context* context, uint32_t type)
{
    for (uint32_t i = 0; i < context->count; ++i)
        if (context->picks[i] == type) return 1;
    return 0;
}

static int HasPackage(uint64_t package)
{
    for (size_t i = 0; i < jobPackageCount; ++i)
        if (jobPackages[i] == package) return 1;
    return 0;
}

static int AddPackage(uint64_t package)
{
    if (HasPackage(package)) return 1;
    if (jobPackageCount == COUNT(jobPackages)) return 0;
    jobPackages[jobPackageCount++] = package;
    return 1;
}

static int AddPackages(uint32_t type, uint32_t level, uint32_t minimum, uint64_t wanted)
{
    uint64_t found[PACKAGE_LIMIT] = {0};
    const uint32_t count = nativePackages(found, type, 0, level);
    int listed = !wanted;
    if (count < minimum || count > COUNT(found))
    {
        hf->log(self, "Stratagem %u, level %u: the game named %u packages; %u to %u were expected.", type, level, count,
            minimum, (unsigned)COUNT(found));
        return 0;
    }
    for (uint32_t i = 0; i < count; ++i)
    {
        listed |= found[i] == wanted;
        if (found[i] && !AddPackage(found[i])) return 0;
    }
    return listed;
}

static int StratagemPackages(uintptr_t at, const HfStratagemSettings* row)
{
    struct { uint32_t level; uint8_t padding[20]; uint64_t package; } variants[DEPENDENCY_LIMIT];
    uint32_t levels, references;
    if (!Read32(at + 0x120, &levels) || levels > DEPENDENCY_LIMIT ||
        !Read32(at + 0x180, &references) || references > DEPENDENCY_LIMIT) return 0;
    if (levels && hf->read(Pointer(at + 0x118), variants, levels * sizeof variants[0])) return 0;
    /* The game names a package once, though a backpack's is both the row's own and a reference. */
    const uint32_t minimum = row->package || row->loads_item || references;
    if (!AddPackages(row->type, 0, minimum, 0)) return 0;
    for (uint32_t i = 0; i < levels; ++i)
        if (!AddPackages(row->type, variants[i].level, minimum, variants[i].package)) return 0;
    return 1;
}

static int Backpack(uint64_t weapon)
{
    for (size_t i = 0; i < COUNT(backpacks); ++i)
        if (backpacks[i].weapon == weapon) return (int)i;
    return -1;
}

/* The game's own collector knows what an item needs, its default customizations included. The row names the weapon only
 * for this call: the game releases the row's packages later and must find the ones it took. */
static int WeaponPackages(const DbgItem* weapon)
{
    const int pack = Backpack(weapon->entity);
    if (pack >= 0 && !AddPackage(backpacks[pack].package)) return 0;
    HfStratagemSettings row;
    const uintptr_t at = Row(dropType, &row);
    /* get_live has no 8-byte fields. A shared record is not given; a new package then shows the weapon was collected. */
    const HfLoadoutPackage* own = hf_record(self, weapon->entity, HfLoadoutPackage);
    const uint64_t package = own ? own->package : 0;
    const size_t before = jobPackageCount;
    if (!at) return 0;
    const uintptr_t cell = at + offsetof(HfStratagemSettings, loads_item);
    if (hf->write(cell, &weapon->id, sizeof weapon->id)) return 0;
    const int collected = AddPackages(dropType, 0, 1, 0);
    if (hf->write(cell, &row.loads_item, sizeof row.loads_item)) return 0;
    if (collected && (jobPackageCount > before || HasPackage(package))) return 1;
    hf->log(self, "%s: the game named no package for item %08x; its record names %016llx.", weapon->name, weapon->id,
        (unsigned long long)package);
    return package && AddPackage(package);
}

static int PackageMapHasRoom(uintptr_t system)
{
    uint32_t capacity, used = 0;
    const uintptr_t entries = Pointer(system);
    if (!entries || !Read32(system + offsetof(HfPackageSystem, capacity), &capacity) || capacity < 16 || capacity > 65536)
        return 0;
    for (uint32_t i = 0; i < capacity; ++i) used += Pointer(entries + i * 16ull) != 0;
    /* A full map makes the game write to address 0. */
    return used + jobPackageCount < capacity / 2;
}

/* Requested from the game directly: load_package allows 64 a session for all mods, and a full mod list uses most of them.
 * The references are kept, since what a dropped item still uses is not known. 1 resident, 0 loading, -1 refused. */
static int LoadPackages(void)
{
    const uintptr_t system = (uintptr_t)hf_global_PackageSystem(self);
    int ready = 1;
    if (!system || !PackageMapHasRoom(system)) return -1;
    for (size_t i = 0; i < jobPackageCount; ++i)
    {
        size_t k = 0;
        while (k < heldCount && heldPackages[k] != jobPackages[i]) ++k;
        if (k == heldCount)
        {
            if (heldCount == COUNT(heldPackages)) return -1;
            requestPackages((void*)system, &jobPackages[i], 1);
            heldPackages[heldCount++] = jobPackages[i];
        }
        if (!packageLoaded(jobPackages[i])) ready = 0;
    }
    return ready;
}

/* What the list needs for a stratagem: an Eagle cannot be rearmed without Eagle Rearm. Returns how many entries. */
static uint32_t GrantEntries(uint32_t type, const Context* context, GrantEntry entries[2])
{
    HfStratagemSettings row;
    uint32_t count = 0;
    if (!Row(type, &row)) return 0;
    if (row.delivery == DELIVERY_EAGLE && !HasPick(context, HF_STRATAGEM_EAGLE_REARM))
        entries[count++] = (GrantEntry){.type = HF_STRATAGEM_EAGLE_REARM, .mission_grant = 1};
    entries[count++] = (GrantEntry){.type = type, .mission_grant = 1};
    return count;
}

static int Grant(const Context* before, const GrantEntry* entries, uint32_t added)
{
    Context after;
    nativeGrant(before->owner, before->player, entries, added);
    if (!ReadContext(&after) || after.loadout != before->loadout || after.count != before->count + added ||
        memcmp(after.picks, before->picks, before->count * sizeof after.picks[0])) return 0;
    for (uint32_t i = 0; i < added; ++i)
        if (after.picks[before->count + i] != entries[i].type) return 0;
    return 1;
}

static int SetDrop(uint64_t weapon)
{
    HfHellpodRack* rack = hf_record(self, dropRack, HfHellpodRack);
    const int pack = Backpack(weapon);
    const uint64_t backpack = pack < 0 ? 0 : backpacks[pack].backpack;
    const uint32_t spawned = backpack ? 2 : 1;
    return rack && !hf->write((uintptr_t)&rack->slot0_item, &weapon, sizeof weapon) &&
        !hf->write((uintptr_t)&rack->slot1_item, &backpack, sizeof backpack) &&
        !hf->write((uintptr_t)&rack->spawn_count, &spawned, sizeof spawned);
}

/* A mod's stratagem is a vanilla row under a type of its own, so the Debug Stratagem becomes another by taking its row.
 * Its packages stay its own: the game releases what the row names later, and must find what it took. */
static int SetSwap(uint32_t type)
{
    static const struct { size_t at, size; } kept[] = {
        {offsetof(HfStratagemSettings, type), 8}, {offsetof(HfStratagemSettings, code), 12},
        {offsetof(HfStratagemSettings, uses), 4}, {offsetof(HfStratagemSettings, cooldown), 4},
        {offsetof(HfStratagemSettings, package), 8}, {offsetof(HfStratagemSettings, loads_item), 4},
        {0x118, 12}, {0x178, 12}};
    HfStratagemSettings own, row;
    const uintptr_t at = Row(swapType, &own);
    if (!at || !Row(type, &row)) return 0;
    for (size_t i = 0; i < COUNT(kept); ++i)
        memcpy((uint8_t*)&row + kept[i].at, (const uint8_t*)&own + kept[i].at, kept[i].size);
    return !hf->write(at, &row, sizeof row);
}

static int Reuses(uint32_t type)
{
    HfStratagemSettings row;
    return jobReuse && swapType && Row(type, &row) && row.delivery != DELIVERY_EAGLE;
}

static void Finish(DbgState state, const char* message)
{
    working = 0;
    Report(state, "%s: %s", job.name, message);
}

static void Work(float dt)
{
    const int weapon = job.category < DBG_SUPPORT;
    const uint32_t type = weapon ? dropType : job.id;
    jobSeconds += dt;
    if (!jobPrepared)
    {
        HfStratagemSettings row;
        const uintptr_t at = Row(type, &row);
        jobPackageCount = 0;
        if (!at || !StratagemPackages(at, &row) || (weapon && !WeaponPackages(&job)))
        {
            Finish(DBG_FAILED, "the game did not name the assets it needs.");
            return;
        }
        jobPrepared = 1;
    }
    const int loaded = LoadPackages();
    if (loaded < 0) { Finish(DBG_FAILED, "no room for its assets. Restart the game to free them."); return; }
    if (!loaded)
    {
        if (jobSeconds > PACKAGE_TIMEOUT) Finish(DBG_FAILED, "its assets did not load within 60 seconds.");
        return;
    }
    Context context;
    if (!ReadContext(&context))
    {
        if (jobSeconds > PACKAGE_TIMEOUT) Finish(DBG_FAILED, "the deployed Helldiver could not be read.");
        return;
    }
    if (weapon && !SetDrop(job.entity)) { Finish(DBG_FAILED, "the Debug Drop pod could not be changed."); return; }
    const int reuse = !weapon && Reuses(type);
    const uint32_t slot = reuse ? swapType : type;
    if (reuse && !SetSwap(type)) { Finish(DBG_FAILED, "the Debug Stratagem could not be changed."); return; }
    if (!HasPick(&context, slot))
    {
        GrantEntry entries[2];
        const uint32_t added = GrantEntries(slot, &context, entries);
        if (context.count + added > DBG_MISSION_ENTRIES)
        {
            Finish(DBG_FAILED, "the mission list has no room (16 at most). Start a new mission to clear it.");
            return;
        }
        if (!added || !Grant(&context, entries, added)) { Finish(DBG_FAILED, "the game did not add the stratagem."); return; }
    }
    Finish(DBG_READY, weapon ? "loaded in the Debug Drop. Call it with left x5." :
        reuse ? "set as the Debug Stratagem. Call it with right x5." : "on your stratagem list. Call it as usual.");
}

static uint32_t BaseRound(uint64_t resource)
{
    for (size_t i = 0; i < COUNT(entityNames); ++i)
        if (entityNames[i].resource == resource) return baseRounds[i];
    return 0;
}

static int ReadDominator(HfLiveValue* live)
{
    /* The Dominator takes its round from its standard ammunition's delta. */
    static const HfStat stat = {"EntityDelta", "321:0", 0xA103FE63AC6F7614ull, 91, 164784, HF_TYPE_U32};
    return hf->get_stat(self, &stat, live);
}

/* The round a mod wants fired. 1 when a mod changed it, 0 when no record of it is changed. */
static int ExpectedRound(uint64_t resource, uint32_t* base, uint32_t* expected)
{
    static const HfField fields[] = {HF_FIELD(WeaponRounds, primary_projectile), HF_FIELD(ProjectileWeapon, projectile)};
    HfLiveValue live;
    *base = *expected = 0;
    if (resource == HF_ENTITY_JAR5_DOMINATOR && ReadDominator(&live))
    {
        *base = dominatorBase ? dominatorBase : (uint32_t)live.base.number;
        *expected = (uint32_t)live.now.number;
        if (live.mod || *base != *expected) return 1;
    }
    for (size_t i = 0; i < COUNT(fields); ++i)
    {
        if (!hf->get_live(self, resource, &fields[i], &live) || !live.now.number) continue;
        const uint32_t was = (uint32_t)live.base.number, now = (uint32_t)live.now.number;
        if (live.mod || was != now)
        {
            const uint32_t original = BaseRound(resource);
            *base = original ? original : was;
            *expected = now;
            return 1;
        }
        if (!*expected) *base = *expected = now;
    }
    return 0;
}

static const char* EntityName(uint64_t resource)
{
    for (size_t i = 0; i < COUNT(entityNames); ++i)
        if (entityNames[i].resource == resource) return entityNames[i].name;
    for (size_t i = 0; i < modEntityCount; ++i)
        if (modEntities[i].resource == resource) return modEntities[i].name;
    return NULL;
}

static void KeepBaseRounds(HfMod* mod, HfEvent event, void* user)
{
    for (size_t i = 0; i < COUNT(entityNames); ++i)
    {
        uint32_t base, expected;
        ExpectedRound(entityNames[i].resource, &base, &expected);
        baseRounds[i] = base;
    }
}

static void KeepDominatorBase(void)
{
    HfLiveValue live;
    if (!dominatorBase && ReadDominator(&live) && !live.mod) dominatorBase = (uint32_t)live.base.number;
}

/* 0 once the entity is gone or its id names something else. */
static int CheckEntity(uint32_t entity, uint64_t resource, int held)
{
    uint64_t current;
    const uint8_t* descriptor = firedType && describe ? describe(entity) : NULL;
    if (!descriptor || hf->read((uintptr_t)descriptor, &current, sizeof current) || current != resource) return 0;
    DbgCheck check = {.resource = resource, .held = held};
    const int changed = ExpectedRound(resource, &check.base, &check.expected);
    if (!check.expected) return 1;
    check.fired = firedType(0, entity);
    check.result = !check.fired ? DBG_SWAP_UNRESOLVED : !changed ? DBG_SWAP_UNCHANGED :
        check.fired == check.expected ? DBG_SWAP_OK : DBG_SWAP_WRONG;
    const char* name = EntityName(resource);
    if (name) snprintf(check.name, sizeof check.name, "%s", name);
    else snprintf(check.name, sizeof check.name, "%016llx", (unsigned long long)resource);

    AcquireSRWLockExclusive(&lock);
    size_t i = 0;
    while (i < checkCount && checks[i].resource != resource) ++i;
    const int fresh = i == checkCount || checks[i].fired != check.fired || checks[i].expected != check.expected ||
        checks[i].result != check.result;
    if (i == checkCount && checkCount < COUNT(checks)) ++checkCount;
    if (i == COUNT(checks)) i = COUNT(checks) - 1;
    memmove(&checks[1], &checks[0], i * sizeof checks[0]);
    if (held) for (size_t k = 1; k < checkCount; ++k) checks[k].held = 0;
    checks[0] = check;
    ReleaseSRWLockExclusive(&lock);
    if (fresh)
    {
        static const char* const results[] = {"unchanged", "swap OK", "SWAP NOT FIRED", "round not resolved"};
        hf->log(self, "projectile check: %s: base %u, record %u, fires %u: %s",
            check.name, check.base, check.expected, check.fired, results[check.result]);
    }
    return 1;
}

static void OnWeapon(HfMod* mod, const HfWeaponEvent* event, void* user)
{
    heldEntity = event->entity;
    heldResource = event->resource;
    if (event->entity) return;
    AcquireSRWLockExclusive(&lock);
    for (size_t i = 0; i < checkCount; ++i) checks[i].held = 0;
    ReleaseSRWLockExclusive(&lock);
}

static int Changed(uint64_t resource)
{
    for (size_t i = 0; i < seenCount; ++i)
        if (seen[i].resource == resource) return seen[i].changed;
    uint32_t base, expected;
    const int changed = ExpectedRound(resource, &base, &expected);
    if (seenCount < COUNT(seen))
    {
        seen[seenCount].resource = resource;
        seen[seenCount++].changed = changed;
    }
    return changed;
}

/* Sentry, drone and vehicle guns are never held: the ones a mod changed are checked as they appear. */
static void OnSpawn(HfMod* mod, const HfSpawnEvent* event, void* user)
{
    if (inMission && event->authority && watchCount < COUNT(watches) && Changed(event->resource))
        watches[watchCount++] = (Watch){event->entity, event->resource, 1.0f};
}

static void TickWatches(float dt)
{
    for (size_t i = 0; i < watchCount;)
    {
        if ((watches[i].delay -= dt) > 0) { ++i; continue; }
        const Watch watch = watches[i];
        watches[i] = watches[--watchCount];
        CheckEntity(watch.entity, watch.resource, 0);
    }
}

static void EnterOrLeave(int mission)
{
    inMission = mission;
    seenCount = watchCount = 0;
    heldEntity = 0;
    if (working) Finish(DBG_FAILED, "stopped, the mission ended.");
    AcquireSRWLockExclusive(&lock);
    status.available = 0;
    status.entries = -1;
    hasRequest = 0;
    ReleaseSRWLockExclusive(&lock);
    if (!mission && status.state != DBG_IDLE) Report(DBG_IDLE, "%s", "Start a solo mission to use this.");
}

static void Tick(HfMod* mod, float dt, void* user)
{
    const uint32_t state = hf->game_state(mod);
    const int mission = state == HF_STATE_MISSION;
    if (mission != inMission) EnterOrLeave(mission);
    KeepDominatorBase();
    if (state != HF_STATE_SHIP && !mission) return;
    poll -= dt;
    TickWatches(dt);
    if (poll > 0) return;
    const float step = 0.25f;
    poll = step;
    Prepare();
    ListContent();
    if (!mission) return;
    if (heldEntity && !CheckEntity(heldEntity, heldResource, 1)) heldEntity = 0;

    HfSession session = {0};
    hf->session(mod, &session);
    Context context;
    const int solo = session.role == HF_SESSION_SOLO, readable = nativeGrant && ReadContext(&context);
    AcquireSRWLockExclusive(&lock);
    status.available = nativeGrant && dropType && solo;
    status.entries = readable ? (int)context.count : -1;
    const int start = hasRequest && !working && status.available;
    if (start)
    {
        job = requested;
        jobReuse = requestReuse;
        working = 1;
        jobPrepared = 0;
        jobSeconds = 0;
    }
    hasRequest = 0;
    ReleaseSRWLockExclusive(&lock);
    if (start) Report(DBG_WORKING, "%s: loading its assets...", job.name);
    else if (!working && (!solo || !nativeGrant || !dropType))
        Report(DBG_FAILED, "%s", !solo ? "Solo missions only." : unavailable ? unavailable :
            "The Debug Drop could not be registered; see this mod's log.");
    if (working && !solo) Finish(DBG_FAILED, "stopped, solo missions only.");
    if (working) Work(step);
}

static int RegisterDrop(void)
{
    static HfSet set[] = {{HF_FIELD(HellpodRack, slot0_item), HF_U64(HF_ENTITY_M105_STALWART)},
        {HF_FIELD(HellpodRack, slot1_item), HF_U64(0)}, {HF_FIELD(HellpodRack, slot2_item), HF_U64(0)},
        {HF_FIELD(HellpodRack, slot3_item), HF_U64(0)}, {HF_FIELD(HellpodRack, spawn_count), HF_U32(1)}, {{0}}};
    static const HfEntityDef rack = {.size = sizeof rack, .name = "jedsdead/debug_menu/drop_rack", .base = AIRBURST_RACK,
        .own_all = 1, .set = set, .title = "Debug Drop"};
    dropRack = hf->register_entity(self, &rack);
    if (!dropRack) return 0;
    dropPayload[0] = dropRack;
    dropPayload[1] = SUPPORT_HELLPOD;
    const HfStratagem drop = {.size = sizeof drop, .base = HF_STRATAGEM_RL77_AIRBURST_ROCKET_LAUNCHER,
        .name = "jedsdead/debug_menu/drop", .title = "Debug Drop",
        .description = "Delivers the weapon picked in JedsDead's Debug Menu.", .code = DBG_DROP_CODE,
        .cooldown = 1.0f, .uses = -1, .payload = dropPayload, .payload_count = COUNT(dropPayload)};
    dropType = hf->add_stratagem(self, &drop);
    return dropType != 0;
}

static void RegisterSwap(void)
{
    const HfStratagem swap = {.size = sizeof swap, .base = HF_STRATAGEM_AMG43_MACHINE_GUN_SENTRY,
        .name = "jedsdead/debug_menu/swap", .title = "Debug Stratagem",
        .description = "Becomes the stratagem picked in JedsDead's Debug Menu.", .code = DBG_SWAP_CODE,
        .cooldown = 1.0f, .uses = -1};
    swapType = hf->add_stratagem(self, &swap);
    if (!swapType) hf->log(self, "The Debug Stratagem could not be registered; each pick is added to the list instead.");
}

int DbgInit(const HfApi* api, HfMod* mod)
{
    hf = api;
    self = mod;
    if (api->version < 16 || api->size < offsetof(HfApi, global) + sizeof api->global)
    {
        api->log(mod, "The Debug Menu needs mod SDK 16.");
        return 1;
    }
    memcpy(items, weaponItems, sizeof weaponItems);
    itemCount = COUNT(weaponItems);
    snprintf(status.message, sizeof status.message, "Start a solo mission to use this.");
    if (!RegisterDrop()) api->log(mod, "The Debug Drop could not be registered; the menu cannot deliver anything.");
    RegisterSwap();
    if (!api->on_game_thread(mod, Tick, NULL))
    {
        api->log(mod, "The Debug Menu could not register its game-thread update.");
        return 1;
    }
    if (api->on(mod, HF_EVENT_ENTITIES_READY, KeepBaseRounds, NULL))
        api->log(mod, "The projectile checks cannot tell a changed round's original.");
    if (hf_on_weapon(mod, OnWeapon, NULL, 0) | hf_on_spawn(mod, OnSpawn, NULL, 0))
        api->log(mod, "Some projectile checks are unavailable: an event could not be subscribed to.");
    return 0;
}
