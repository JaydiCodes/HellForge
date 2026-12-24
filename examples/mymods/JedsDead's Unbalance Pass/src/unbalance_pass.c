#include "unbalance_pass.h"
#include "delta_mirror.h"
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>

#define COUNT(array) (sizeof(array) / sizeof(*(array)))
#define BLUNT_FORCE_MITIGATION 40u

typedef struct UnbalanceEdit {
    size_t section, target;
    const char* key;
    uint32_t timing, flags;
    HfRef ref;
    uint64_t package, package2;
    HfField field;
    HfStat stat;
    HfValue value;
} UnbalanceEdit;

#include "unbalance_stats.inc"

#define SWAP(entity, type, donor, label) { .key = label " / projectile", .ref = entity, .package = donor, \
    .field = HF_FIELD(ProjectileWeapon, projectile), .value = HF_U32(type) }
#define PATTERN_ROUND(entity, type, donor, label, round) { .key = label " / magazine round " #round, .ref = entity, \
    .package = donor, .field = HF_FIELD_AT(WeaponMagazine, pattern, round - 1), .value = HF_U32(type) }
/* These sentries fire their magazine's five-round pattern, tracer included, instead of the ProjectileWeapon round. */
#define SENTRY_SWAP(entity, type, donor, label) SWAP(entity, type, donor, label), \
    PATTERN_ROUND(entity, type, donor, label, 1), PATTERN_ROUND(entity, type, donor, label, 2), \
    PATTERN_ROUND(entity, type, donor, label, 3), PATTERN_ROUND(entity, type, donor, label, 4), \
    PATTERN_ROUND(entity, type, donor, label, 5)
#define ADJUDICATOR_PACKAGE 0xA66D7CF238070CA7ull
#define AUTOCANNON_PACKAGE 0x6AD7CC21015A5F85ull
#define DILIGENCE_PACKAGE 0x2404FA21FE49C32Dull
#define HEAVY_MACHINE_GUN_PACKAGE 0x902C54AFB4ED396Full
#define KNIGHT_PACKAGE 0x0601A2F91EC178A9ull
#define LIBERATOR_PACKAGE 0xDBD9381F9EA9788Full
static const UnbalanceEdit swapEdits[] = {
    SWAP(HF_ENTITY_AR11_ARBITRATOR, 276, LIBERATOR_PACKAGE, "AR-11 Arbitrator"),
    SWAP(HF_ENTITY_AR61_TENDERIZER, 135, ADJUDICATOR_PACKAGE, "AR-61 Tenderizer"),
    SWAP(HF_ENTITY_ARGL21_ONETWO, 135, ADJUDICATOR_PACKAGE, "AR/GL-21 One-Two"),
    SWAP(HF_ENTITY_M7S_SMG, 215, KNIGHT_PACKAGE, "M7S SMG"),
    SWAP(HF_ENTITY_MA5C_ASSAULT_RIFLE, 135, ADJUDICATOR_PACKAGE, "MA5C Assault Rifle"),
    SWAP(HF_ENTITY_R2_AMENDMENT, 305, DILIGENCE_PACKAGE, "R-2 Amendment"),
    SWAP(HF_ENTITY_SMG203_GALLANT, 276, LIBERATOR_PACKAGE, "SMG-203 Gallant"),
    SENTRY_SWAP(HF_ENTITY_GATLING_SENTRY, 275, HEAVY_MACHINE_GUN_PACKAGE, "Gatling Sentry"),
    SENTRY_SWAP(HF_ENTITY_AMG43_MACHINE_GUN_SENTRY, 135, ADJUDICATOR_PACKAGE, "Machine Gun Sentry"),
    SWAP(0xA32621E3BDE13379ull, 276, LIBERATOR_PACKAGE, "Guard Dog / gun"),
    SWAP(0x08F6089289C83D22ull, 275, HEAVY_MACHINE_GUN_PACKAGE, "Patriot Exosuit / right gun"),
    SWAP(0xE5F64DCC3BFE9DD1ull, 115, AUTOCANNON_PACKAGE, "Emancipator Exosuit / left gun"),
    SWAP(0xFF9878576A4C543Bull, 115, AUTOCANNON_PACKAGE, "Emancipator Exosuit / right gun"),
    SWAP(0x4DF41F84668D07FBull, 276, LIBERATOR_PACKAGE, "Supply FRV / gun"),
    SWAP(HF_ENTITY_SMG32_REPRIMAND, 135, ADJUDICATOR_PACKAGE, "SMG-32 Reprimand"),
    SWAP(HF_ENTITY_SMGFLAM34_STOKER, 215, KNIGHT_PACKAGE, "SMG/FLAM-34 Stoker"),
    SWAP(HF_ENTITY_GL21_GRENADE_LAUNCHER, 89, 0xF24CFA612428175Bull, "GL-21 Grenade Launcher"),
    SWAP(HF_ENTITY_RL77_AIRBURST_ROCKET_LAUNCHER, 36, 0x4B0DBC466E9DBCA1ull, "RL-77 Airburst Rocket Launcher"),
    { .key = "R-2124 Constitution / primary projectile", .ref = HF_ENTITY_R2124_CONSTITUTION,
      .package = DILIGENCE_PACKAGE, .field = HF_FIELD(WeaponRounds, primary_projectile), .value = HF_U32(305) },
    /* The standard-ammo delta wins over the Dominator's ProjectileWeapon record at construction. */
    { .key = "JAR-5 Dominator / standard-ammo projectile",
      .stat = {"EntityDelta", "321:0", 0xA103FE63AC6F7614ull, 91, 164784, HF_TYPE_U32},
      .package = 0x9514615D563612F1ull, .value = HF_U32(HF_PROJECTILE_P40K_BOLT_PISTOL) }
};
#undef SENTRY_SWAP
#undef PATTERN_ROUND
#undef SWAP

enum { EDIT_COUNT = COUNT(kUnbalanceEdits) + COUNT(swapEdits), ERROR_SIZE = 512 };
enum ReconcileResult { EDITS_OK, EDITS_WAITING, EDITS_REFUSED, EDITS_MISMATCH };
typedef struct AppliedEdit { HfValue value; int held, uncertain; } AppliedEdit;
typedef struct Change { size_t index; AppliedEdit wanted, previous; } Change;
typedef struct Request {
    UnbalanceSelection selection;
    int (*persist)(void*);
    void* user;
} Request;

static struct {
    atomic_flag lock;
    UnbalanceState status;
    char message[ERROR_SIZE];
    Request request;
} mailbox = { .lock = ATOMIC_FLAG_INIT, .status = UNBALANCE_WAITING };
static atomic_int mitigationState;
static atomic_int entitiesReloaded;
static UnbalanceSelection saved;
static AppliedEdit applied[EDIT_COUNT];
static Change changes[EDIT_COUNT];
static size_t weaponSection, mitigationEdit;
static int passiveHeld, ready, baselineMismatch, ship, refresh;
static float retryDelay, waiting = -1.0f;
static int waitingForRequest;

static void Lock(void)
{
    while (atomic_flag_test_and_set(&mailbox.lock)) {}
}

static void Unlock(void) { atomic_flag_clear(&mailbox.lock); }

const char* UnbalanceSectionName(size_t index)
{
    return index < COUNT(kUnbalanceSections) ? kUnbalanceSections[index] : NULL;
}

const UnbalanceTarget* UnbalanceTargetInfo(size_t index)
{
    return index < COUNT(kUnbalanceTargets) ? &kUnbalanceTargets[index] : NULL;
}

void UnbalanceDefaultSelection(UnbalanceSelection* selection)
{
    selection->enabled = selection->swaps = 1;
    selection->mitigation = UNBALANCE_DEFAULT_MITIGATION;
    memset(selection->sections, 1, sizeof selection->sections);
    memset(selection->targets, 1, sizeof selection->targets);
}

UnbalanceState UnbalanceStatus(char* error, size_t capacity)
{
    Lock();
    const UnbalanceState state = mailbox.status;
    if (error && capacity) snprintf(error, capacity, "%s", mailbox.message);
    Unlock();
    return state;
}

static void Publish(UnbalanceState state, const char* message, int reply)
{
    Lock();
    if (reply || mailbox.status != UNBALANCE_PENDING)
    {
        mailbox.status = state;
        snprintf(mailbox.message, sizeof mailbox.message, "%s", message);
    }
    Unlock();
}

int UnbalanceRequest(const UnbalanceSelection* selection, int (*persist)(void*), void* user)
{
    if (selection == NULL || selection->mitigation < 0 || selection->mitigation > 100) return 0;
    Lock();
    const int available = mailbox.status != UNBALANCE_BLOCKED && mailbox.status != UNBALANCE_WAITING &&
        mailbox.status != UNBALANCE_PENDING;
    if (available)
    {
        mailbox.request = (Request){*selection, persist, user};
        mailbox.status = UNBALANCE_PENDING;
        mailbox.message[0] = '\0';
    }
    Unlock();
    return available;
}

UnbalanceMitigationState UnbalanceMitigationStatus(void)
{
    return (UnbalanceMitigationState)atomic_load(&mitigationState);
}

static const UnbalanceEdit* Edit(size_t index)
{
    return index < COUNT(kUnbalanceEdits) ? &kUnbalanceEdits[index] : &swapEdits[index - COUNT(kUnbalanceEdits)];
}

static int Enabled(const UnbalanceSelection* selection, size_t index)
{
    const UnbalanceEdit* edit = Edit(index);
    return selection->enabled && (index < COUNT(kUnbalanceEdits) ?
        selection->sections[edit->section] && selection->targets[edit->target] :
        selection->sections[weaponSection] && selection->swaps);
}

static AppliedEdit Wanted(const UnbalanceSelection* selection, size_t index, int solo)
{
    AppliedEdit wanted = {Edit(index)->value, Enabled(selection, index), 0};
    if (index == mitigationEdit && solo && selection->mitigation != UNBALANCE_DEFAULT_MITIGATION)
        wanted.value = (HfValue)HF_F32((100 - selection->mitigation) / 100.0);
    return wanted;
}

static int EqualValues(const HfValue* a, const HfValue* b)
{
    if (a->type != b->type) return 0;
    if (a->type == HF_TYPE_U64) return a->u64 == b->u64;
    if (a->type == HF_TYPE_F32) return (float)a->number == (float)b->number;
    return a->number == b->number;
}

static int Read(HfMod* mod, const UnbalanceEdit* edit, HfLiveValue* value)
{
    const HfApi* api = HF_API(mod);
    return edit->stat.kind ? api->get_stat(mod, &edit->stat, value) :
        api->get_live(mod, edit->ref, &edit->field, value);
}

static int Write(HfMod* mod, size_t index, const AppliedEdit* setting)
{
    const HfApi* api = HF_API(mod);
    const UnbalanceEdit* edit = Edit(index);
    const HfValue* value = setting->held ? &setting->value : NULL;
    if (!edit->stat.kind) return api->set_live(mod, edit->ref, &edit->field, value, edit->flags);
    const int timing = api->set_stat(mod, &edit->stat, value, edit->flags);
    if (timing) MirrorDelta(mod, &edit->stat);
    return timing;
}

static void Describe(char* error, size_t capacity, const char* reason, size_t index)
{
    const UnbalanceEdit* edit = Edit(index);
    if (index < COUNT(kUnbalanceEdits))
        snprintf(error, capacity, "%s: %s / %s / %s.", reason, kUnbalanceSections[edit->section],
            kUnbalanceTargets[edit->target].name, edit->key);
    else
        snprintf(error, capacity, "%s: projectile swaps / %s.", reason, edit->key);
}

/* An SDK reference edit can otherwise return timing while it waits for its package, before writing the value. */
static enum ReconcileResult PreparePackages(HfMod* mod, size_t count, char* error)
{
    enum ReconcileResult result = EDITS_OK;
    for (size_t i = 0; i < count; ++i)
    {
        if (!changes[i].wanted.held) continue;
        const size_t index = changes[i].index;
        const UnbalanceEdit* edit = Edit(index);
        const uint64_t packages[] = {edit->package, edit->package2};
        for (size_t p = 0; p < COUNT(packages); ++p)
        {
            if (!packages[p]) continue;
            const int state = HF_API(mod)->load_package(mod, packages[p]);
            if (state == HF_PACKAGE_RESIDENT) continue;
            if (!state)
            {
                Describe(error, ERROR_SIZE, "Donor package refused", index);
                return EDITS_REFUSED;
            }
            if (result == EDITS_OK) Describe(error, ERROR_SIZE, "Waiting for a donor package", index);
            result = EDITS_WAITING;
        }
    }
    return result;
}

static enum ReconcileResult Prepare(HfMod* mod, const UnbalanceSelection* selection, int solo,
    int verifyDeltas, size_t* count, char* error)
{
    *count = 0;
    for (size_t i = 0; i < EDIT_COUNT; ++i)
    {
        const AppliedEdit wanted = Wanted(selection, i, solo), previous = applied[i];
        const UnbalanceEdit* edit = Edit(i);
        const int changed = previous.uncertain || wanted.held != previous.held ||
            (wanted.held && !EqualValues(&wanted.value, &previous.value));
        const int checkDelta = verifyDeltas && wanted.held && edit->stat.kind;
        if (!changed && !checkDelta) continue;
        HfLiveValue live;
        if ((wanted.held || edit->stat.kind) && !Read(mod, edit, &live))
        {
            Describe(error, ERROR_SIZE, "Waiting for game data", i);
            return EDITS_WAITING;
        }
        /* set_live survives table reloads. set_stat attaches to the current address, not the identity. */
        if (!changed && (!checkDelta || live.mod || EqualValues(&live.now, &wanted.value))) continue;
        changes[(*count)++] = (Change){i, wanted, previous};
    }
    return PreparePackages(mod, *count, error);
}

/* The loader can replace the table again after the edits, which leaves their old values in the new copy. */
static void MirrorHeldDeltas(HfMod* mod)
{
    for (size_t i = 0; i < EDIT_COUNT; ++i)
        if (applied[i].held && Edit(i)->stat.kind) MirrorDelta(mod, &Edit(i)->stat);
}

static int IsOurPassive(const HfPassives* passives)
{
    return passives->want_armor == HF_PASSIVE_KIT && passives->want_second == BLUNT_FORCE_MITIGATION;
}

static int SetPassive(HfMod* mod, int wanted)
{
    if (!HF_API(mod)->set_passives(mod, HF_PASSIVE_KIT, wanted ? BLUNT_FORCE_MITIGATION : HF_PASSIVE_KIT))
        return 0;
    passiveHeld = wanted;
    return 1;
}

static int RollBack(HfMod* mod, size_t attempted, int oldPassive, char* error)
{
    int restored = 1;
    while (attempted)
    {
        const Change* change = &changes[--attempted];
        const size_t index = change->index;
        if (Write(mod, index, &change->previous)) applied[index] = change->previous;
        else
        {
            applied[index] = change->previous;
            applied[index].uncertain = 1;
            Describe(error, ERROR_SIZE, "Rollback refused", index);
            HF_API(mod)->log(mod, "%s", error);
            restored = 0;
        }
    }
    if (passiveHeld != oldPassive && !SetPassive(mod, oldPassive))
    {
        snprintf(error, ERROR_SIZE, "Rollback refused: Blunt-Force Mitigation / extra passive.");
        HF_API(mod)->log(mod, "%s", error);
        restored = 0;
    }
    return restored;
}

static enum ReconcileResult Reconcile(HfMod* mod, const UnbalanceSelection* selection, const Request* request,
    const HfPassives* passives, int solo, int verifyDeltas, char* error)
{
    size_t count;
    const enum ReconcileResult prepared = Prepare(mod, selection, solo, verifyDeltas, &count, error);
    if (prepared != EDITS_OK) return prepared;

    const int wanted = Enabled(selection, mitigationEdit);
    if (passiveHeld && !IsOurPassive(passives)) passiveHeld = 0;
    const int oldPassive = passiveHeld;
    if (wanted && passives->held && !passiveHeld)
    {
        snprintf(error, ERROR_SIZE, "Another mod is controlling the local armor passives.");
        return EDITS_REFUSED;
    }
    const HfApi* api = HF_API(mod);
    if (api->game_state(mod) != HF_STATE_SHIP)
    {
        snprintf(error, ERROR_SIZE, "No changes made: you left the Destroyer.");
        return EDITS_REFUSED;
    }
    size_t attempted = 0;
    while (attempted < count)
    {
        const Change* change = &changes[attempted++];
        const size_t index = change->index;
        if (!Write(mod, index, &change->wanted))
        {
            Describe(error, ERROR_SIZE, "Game refused the change", index);
            /* A refused live edit leaves its old layer intact. Extra-stat layers can change before the write fails. */
            if (!Edit(index)->stat.kind) --attempted;
            break;
        }
        applied[index] = change->wanted;
    }
    if (!error[0] && wanted != passiveHeld && !SetPassive(mod, wanted))
        snprintf(error, ERROR_SIZE, "Game refused Blunt-Force Mitigation / extra passive.");
    if (!error[0] && api->game_state(mod) != HF_STATE_SHIP)
        snprintf(error, ERROR_SIZE, "You left the Destroyer before the change was saved.");
    if (!error[0] && request && request->persist && !request->persist(request->user))
        snprintf(error, ERROR_SIZE, "Could not save the settings. Previous choices kept.");

    if (!error[0]) return EDITS_OK;
    char rollback[ERROR_SIZE];
    if (RollBack(mod, attempted, oldPassive, rollback)) return EDITS_REFUSED;
    const size_t used = strlen(error);
    snprintf(error + used, ERROR_SIZE - used, " %s", rollback);
    return EDITS_MISMATCH;
}

/* The slider is an alternate value of the generated perk edit, not a separate live layer. */
static void SyncMitigation(HfMod* mod, const HfPassives* passives, int readable)
{
    if (!applied[mitigationEdit].held)
    {
        atomic_store(&mitigationState, UNBALANCE_MITIGATION_OFF);
        return;
    }
    const int solo = readable && passives->players == 1;
    const AppliedEdit wanted = Wanted(&saved, mitigationEdit, solo);
    const UnbalanceEdit* edit = Edit(mitigationEdit);
    const UnbalanceMitigationState state = solo ? UNBALANCE_SOLO :
        readable && passives->players > 1 ? UNBALANCE_COOP : UNBALANCE_MITIGATION_WAITING;
    if (state != UNBALANCE_MITIGATION_WAITING && !applied[mitigationEdit].uncertain &&
        !EqualValues(&wanted.value, &applied[mitigationEdit].value))
    {
        HfLiveValue live;
        if (!Read(mod, edit, &live))
        {
            atomic_store(&mitigationState, UNBALANCE_MITIGATION_WAITING);
            return;
        }
        if (!Write(mod, mitigationEdit, &wanted))
        {
            atomic_store(&mitigationState, solo ? UNBALANCE_REFUSED : UNBALANCE_RESTORE_REFUSED);
            return;
        }
        applied[mitigationEdit] = wanted;
    }
    atomic_store(&mitigationState, applied[mitigationEdit].uncertain ? UNBALANCE_RESTORE_REFUSED : state);
}

static void EntitiesReady(HfMod* mod, HfEvent event, void* user)
{
    atomic_store(&entitiesReloaded, 1);
}

static void Tick(HfMod* mod, float dt, void* user)
{
    const HfApi* api = HF_API(mod);
    Request request;
    Lock();
    const int pending = mailbox.status == UNBALANCE_PENDING;
    if (pending) request = mailbox.request;
    Unlock();
    const int onShip = api->game_state(mod) == HF_STATE_SHIP;
    if (onShip != ship)
    {
        ship = onShip;
        refresh = onShip && ready;
        retryDelay = 0;
        waiting = -1.0f;
    }
    if (pending && !onShip)
    {
        Publish(baselineMismatch ? UNBALANCE_MISMATCH : UNBALANCE_REJECTED,
            "No changes made: you left the Destroyer.", 1);
        retryDelay = 0;
        waiting = -1.0f;
        return;
    }
    if (waitingForRequest != pending)
    {
        waitingForRequest = pending;
        waiting = -1.0f;
        retryDelay = 0;
    }
    if (waiting >= 0) waiting += dt;
    retryDelay -= dt;
    if (retryDelay > 0) return;
    retryDelay = 0.25f;
    if (onShip && atomic_exchange(&entitiesReloaded, 0) && ready) refresh = 1;
    HfPassives passives = {0};
    const int readable = api->get_passives(mod, &passives);
    if (onShip && (pending || !ready || refresh))
    {
        char error[ERROR_SIZE] = {0};
        const enum ReconcileResult result = Reconcile(mod, pending ? &request.selection : &saved, pending ? &request : NULL,
            &passives, readable && passives.players == 1, refresh, error);
        if (result == EDITS_WAITING)
        {
            if (waiting < 0) waiting = 0;
            if (waiting < 30.0f)
            {
                if (pending) Publish(UNBALANCE_PENDING, error, 1);
                else if (!ready) Publish(UNBALANCE_WAITING, error, 0);
                return;
            }
            const size_t used = strlen(error);
            snprintf(error + used, ERROR_SIZE - used, " Readiness timed out; no new changes were applied.");
        }
        waiting = -1.0f;
        ready = 1;
        refresh = 0;
        if (result == EDITS_OK)
        {
            if (pending) saved = request.selection;
            baselineMismatch = 0;
            Publish(pending ? UNBALANCE_ACCEPTED : UNBALANCE_READY, "", pending);
        }
        else
        {
            if (!pending || result == EDITS_MISMATCH) baselineMismatch = 1;
            api->log(mod, "%s", error);
            Publish(baselineMismatch ? UNBALANCE_MISMATCH : UNBALANCE_REJECTED, error, pending);
            return;
        }
    }
    if (onShip && ready) MirrorHeldDeltas(mod);
    if (ready) SyncMitigation(mod, &passives, readable);
}

int UnbalanceInit(const HfApi* api, HfMod* mod, const UnbalanceSelection* selection, int staleStats)
{
    if (api->version < 9 || api->size < offsetof(HfApi, set_stat) + sizeof api->set_stat || !api->set_stat ||
        !api->get_stat || !api->load_package || !api->game_state || !api->set_passives || !api->get_passives ||
        !api->set_live || !api->get_live || !api->on_game_thread)
    {
        api->log(mod, "UnBalance Pass requires the SDK 9 game-thread, game-state, passive and live stats APIs.");
        return 1;
    }
    if (staleStats)
    {
        const char* reason = "An installed hellforge-stats.json may already be active. Remove it and restart before using live controls.";
        Publish(UNBALANCE_BLOCKED, reason, 0);
        api->log(mod, "%s", reason);
        return 0;
    }
    weaponSection = UNBALANCE_SECTION_COUNT;
    mitigationEdit = COUNT(kUnbalanceEdits);
    for (size_t i = 0; i < COUNT(kUnbalanceSections); ++i)
        if (!strcmp(kUnbalanceSections[i], "weapons")) weaponSection = i;
    for (size_t i = 0; i < COUNT(kUnbalanceEdits); ++i)
    {
        const UnbalanceEdit* edit = &kUnbalanceEdits[i];
        if (!strcmp(kUnbalanceSections[edit->section], "perks") &&
            !strcmp(kUnbalanceTargets[edit->target].name, "Blunt-Force Mitigation") &&
            !strcmp(edit->key, "perk.knock_prone_resistance")) mitigationEdit = i;
    }
    if (weaponSection == UNBALANCE_SECTION_COUNT || mitigationEdit == COUNT(kUnbalanceEdits))
    {
        api->log(mod, "UnBalance Pass: generated weapons or mitigation definitions are missing.");
        return 1;
    }
    saved = *selection;
    Publish(UNBALANCE_WAITING, "Waiting for the Destroyer and its game data.", 0);
    if (!api->on_game_thread(mod, Tick, NULL))
    {
        api->log(mod, "UnBalance Pass: could not register the game-thread update.");
        return 1;
    }
    if (api->on && api->on(mod, HF_EVENT_ENTITIES_READY, EntitiesReady, NULL))
        api->log(mod, "UnBalance Pass: entity reload events unavailable; checking again on returning to the Destroyer.");
    return 0;
}
