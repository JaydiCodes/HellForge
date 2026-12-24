#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <stdarg.h>

#include "../src/unbalance_pass.c"

struct HfMod { const HfApi* api; };

static struct {
    int held;
    HfValue value, underlying;
} fields[EDIT_COUNT];
static unsigned setCalls, releaseCalls, passiveCalls, packageCalls, persisted;
static int canPersist = 1, canRegister = 1, packageState = HF_PACKAGE_LOADING, readable = 1;
static int canSetPassive = 1, leaveOnWrite;
static uint32_t gameState = HF_STATE_NONE;
static size_t unavailable = EDIT_COUNT, refuse = EDIT_COUNT, refuseRelease = EDIT_COUNT;
static HfTickCallback tick;
static HfEventCallback entitiesReady;
static HfPassives passives = {.want_armor = HF_PASSIVE_KIT, .want_second = HF_PASSIVE_KIT, .players = 1};
static char lastLog[ERROR_SIZE];

static void Log(HfMod* mod, const char* format, ...)
{
    va_list args;
    va_start(args, format);
    vsnprintf(lastLog, sizeof lastLog, format, args);
    va_end(args);
}

static int SetPassives(HfMod* mod, uint32_t armor, uint32_t second)
{
    ++passiveCalls;
    if (!canSetPassive) return 0;
    assert(armor == HF_PASSIVE_KIT);
    assert(second == HF_PASSIVE_KIT || second == BLUNT_FORCE_MITIGATION);
    passives.want_armor = armor;
    passives.want_second = second;
    passives.held = second != HF_PASSIVE_KIT;
    return 1;
}

static int GetPassives(HfMod* mod, HfPassives* out)
{
    *out = passives;
    return readable;
}

static int Register(HfMod* mod, HfTickCallback callback, void* user)
{
    if (!canRegister) return 0;
    tick = callback;
    return 1;
}

static uint32_t GameState(HfMod* mod) { return gameState; }

static int RegisterEvent(HfMod* mod, HfEvent event, HfEventCallback callback, void* user)
{
    assert(event == HF_EVENT_ENTITIES_READY);
    entitiesReady = callback;
    return 0;
}

static size_t LiveIndex(HfRef target, const HfField* field)
{
    for (size_t i = 0; i < EDIT_COUNT; ++i)
        if (&Edit(i)->field == field && !Edit(i)->stat.kind)
        {
            assert(Edit(i)->ref == target);
            return i;
        }
    assert(!"unknown live edit");
    return EDIT_COUNT;
}

static size_t StatIndex(const HfStat* stat)
{
    for (size_t i = 0; i < EDIT_COUNT; ++i)
        if (&Edit(i)->stat == stat && stat->kind) return i;
    assert(!"unknown stat edit");
    return EDIT_COUNT;
}

static int ReadField(size_t i, HfLiveValue* out)
{
    if (i == unavailable) return 0;
    out->now = fields[i].held ? fields[i].value : fields[i].underlying;
    out->base = fields[i].underlying;
    out->mod = fields[i].held ? "jedsdead.unbalance-pass" : NULL;
    return Edit(i)->timing ? Edit(i)->timing : HF_APPLIES_RESPAWN;
}

static int WriteField(size_t i, const HfValue* value, uint32_t flags)
{
    assert(flags == Edit(i)->flags && !(flags & HF_LIVE_BASE));
    if (value)
    {
        ++setCalls;
        assert(Edit(i)->value.type == value->type);
        if (i == refuse) return 0;
        fields[i].value = *value;
    }
    else
    {
        ++releaseCalls;
        if (i == refuseRelease) return 0;
    }
    fields[i].held = value != NULL;
    if (leaveOnWrite)
    {
        leaveOnWrite = 0;
        gameState = HF_STATE_PREPARE_MISSION;
    }
    return Edit(i)->timing ? Edit(i)->timing : HF_APPLIES_RESPAWN;
}

static int GetLive(HfMod* mod, HfRef target, const HfField* field, HfLiveValue* out)
{
    return ReadField(LiveIndex(target, field), out);
}

static int SetLive(HfMod* mod, HfRef target, const HfField* field, const HfValue* value, uint32_t flags)
{
    return WriteField(LiveIndex(target, field), value, flags);
}

static int GetStat(HfMod* mod, const HfStat* stat, HfLiveValue* out)
{
    return ReadField(StatIndex(stat), out);
}

static int SetStat(HfMod* mod, const HfStat* stat, const HfValue* value, uint32_t flags)
{
    return WriteField(StatIndex(stat), value, flags);
}

static int LoadPackage(HfMod* mod, uint64_t package)
{
    assert(package != 0);
    ++packageCalls;
    return packageState;
}

/* The replacement table the loader gives the game: set_stat never writes it. */
enum { DELTA_ROWS = 64, DELTA_SLOTS = 23 };
static struct { uint64_t key; uint32_t index, unknown; } deltaKeys[DELTA_SLOTS];
static uint32_t deltaSettings[DELTA_ROWS][2], deltaComponents[DELTA_ROWS][3], deltaRows[DELTA_ROWS][3];
static uint32_t deltaData[DELTA_ROWS];
static size_t deltaOwner[DELTA_ROWS];
static uint32_t deltaCount;
static DeltaArray deltaTable[DELTA_ARRAYS];
static HfEntityManager entityManager;

static uint32_t Bits(const HfValue* value)
{
    uint32_t bits = (uint32_t)value->number;
    const float number = (float)value->number;
    if (value->type == HF_TYPE_F32) memcpy(&bits, &number, sizeof bits);
    return bits;
}

/* One component setting per edit, those of one attachment in a row; keys collide and wrap around. */
static void BuildDeltas(void)
{
    memset(deltaKeys, 0, sizeof deltaKeys);
    deltaCount = 0;
    uint32_t settings = 0;
    for (size_t first = 0; first < EDIT_COUNT; ++first)
    {
        const HfStat* stat = &Edit(first)->stat;
        int known = !stat->kind;
        for (size_t i = 0; i < first && !known; ++i)
            known = Edit(i)->stat.kind && Edit(i)->stat.resource == stat->resource;
        if (known) continue;
        deltaSettings[settings][1] = deltaCount;
        for (size_t i = first; i < EDIT_COUNT; ++i)
        {
            const HfStat* other = &Edit(i)->stat;
            if (!other->kind || other->resource != stat->resource) continue;
            uint32_t component = 0, member = 0;
            assert(deltaCount < DELTA_ROWS && sscanf(other->component, "%u:%u", &component, &member) == 2);
            memcpy(deltaComponents[deltaCount], (uint32_t[]){component, deltaCount, 1}, 12);
            memcpy(deltaRows[deltaCount], (uint32_t[]){member, 4, deltaCount * 4}, 12);
            deltaData[deltaCount] = Bits(&fields[i].underlying);
            deltaOwner[deltaCount++] = i;
        }
        deltaSettings[settings][0] = deltaCount - deltaSettings[settings][1];
        assert(settings < DELTA_SLOTS);
        size_t slot = stat->resource % DELTA_SLOTS;
        while (deltaKeys[slot].key) slot = (slot + 1) % DELTA_SLOTS;
        deltaKeys[slot].key = stat->resource;
        deltaKeys[slot].index = settings++;
    }
    const uintptr_t at[] = {(uintptr_t)deltaKeys, (uintptr_t)deltaSettings, (uintptr_t)deltaComponents, (uintptr_t)deltaRows,
        (uintptr_t)deltaData};
    for (int i = 0; i < DELTA_ARRAYS; ++i) deltaTable[i].at = at[i];
    deltaTable[DELTA_KEYS].count = DELTA_SLOTS;
    entityManager.entity_deltas = deltaTable;
}

static void CheckDeltas(void)
{
    assert(deltaCount);
    for (uint32_t i = 0; i < deltaCount; ++i)
    {
        const size_t edit = deltaOwner[i];
        assert(deltaData[i] == Bits(fields[edit].held ? &fields[edit].value : &fields[edit].underlying));
    }
}

static int ReadMemory(uintptr_t at, void* to, size_t size)
{
    if (at < 0x10000) return 1;
    memcpy(to, (const void*)at, size);
    return 0;
}

static int WriteMemory(uintptr_t at, const void* from, size_t size)
{
    assert(at >= (uintptr_t)deltaData && at + size <= (uintptr_t)(deltaData + DELTA_ROWS));
    memcpy((void*)at, from, size);
    return 0;
}

static uintptr_t Global(HfMod* mod, const char* name)
{
    static HfEntityManager* cell = &entityManager;
    assert(!strcmp(name, "EntityManager"));
    return (uintptr_t)&cell;
}

static int Persist(void* context)
{
    assert(gameState == HF_STATE_SHIP && context == &persisted);
    ++persisted;
    return canPersist;
}

static HfApi api = {
    .version = 9, .size = sizeof api, .log = Log, .get_passives = GetPassives, .set_passives = SetPassives,
    .get_live = GetLive, .set_live = SetLive, .get_stat = GetStat, .set_stat = SetStat, .game_state = GameState,
    .load_package = LoadPackage, .on_game_thread = Register, .on = RegisterEvent,
    .read = ReadMemory, .write = WriteMemory, .global = Global
};
static HfMod mod = {&api};

static void Step(void) { tick(&mod, 0.25f, NULL); }

static void Submit(const UnbalanceSelection* selection, UnbalanceState result)
{
    assert(UnbalanceRequest(selection, Persist, &persisted));
    assert(!UnbalanceRequest(selection, Persist, &persisted));
    Step();
    assert(UnbalanceStatus(NULL, 0) == result);
}

static void CheckFields(const UnbalanceSelection* selection, int solo)
{
    for (size_t i = 0; i < EDIT_COUNT; ++i)
    {
        const AppliedEdit wanted = Wanted(selection, i, solo);
        assert(fields[i].held == wanted.held);
        if (wanted.held) assert(EqualValues(&fields[i].value, &wanted.value));
    }
    assert(passives.held == Enabled(selection, mitigationEdit));
}

/* Every round of the pattern must be the swapped one: a slot left out keeps firing the stock round. */
static void CheckSentry(HfRef sentry, uint32_t type)
{
    unsigned rounds = 0;
    for (size_t i = 0; i < EDIT_COUNT; ++i)
    {
        const UnbalanceEdit* edit = Edit(i);
        const size_t first = offsetof(HfWeaponMagazine, pattern);
        if (edit->ref != sentry || !edit->field.component ||
            strcmp(edit->field.component, "WeaponMagazineComponentData") || edit->field.offset < first ||
            edit->field.offset >= offsetof(HfWeaponMagazine, first_projectile)) continue;
        assert(edit->field.size == 4 && fields[i].held && fields[i].value.number == type && edit->package);
        rounds |= 1u << ((edit->field.offset - first) / 4);
    }
    assert(rounds == 0x1F);
}

int main(void)
{
    UnbalanceSelection selection;
    UnbalanceDefaultSelection(&selection);
    selection.swaps = 0;
    api.size = offsetof(HfApi, set_stat);
    assert(UnbalanceInit(&api, &mod, &selection, 0) != 0);
    api.size = sizeof api;
    api.set_stat = NULL;
    assert(UnbalanceInit(&api, &mod, &selection, 0) != 0);
    api.set_stat = SetStat;
    canRegister = 0;
    assert(UnbalanceInit(&api, &mod, &selection, 0) != 0);
    canRegister = 1;
    assert(UnbalanceInit(&api, &mod, &selection, 1) == 0 && !tick);
    char error[ERROR_SIZE];
    assert(UnbalanceStatus(error, sizeof error) == UNBALANCE_BLOCKED);
    assert(strstr(error, "hellforge-stats.json") && strstr(error, "restart"));

    assert(UnbalanceInit(&api, &mod, &selection, 0) == 0 && tick);
    size_t weaponEdits[2] = {EDIT_COUNT, EDIT_COUNT}, delta = EDIT_COUNT;
    for (size_t i = 0; i < COUNT(kUnbalanceEdits); ++i)
    {
        const UnbalanceEdit* edit = Edit(i);
        if (edit->section == weaponSection && !edit->stat.kind && weaponEdits[1] == EDIT_COUNT)
        {
            if (weaponEdits[0] == EDIT_COUNT) weaponEdits[0] = i;
            else if (edit->target != Edit(weaponEdits[0])->target) weaponEdits[1] = i;
        }
        if (edit->stat.kind) delta = i;
        fields[i].underlying.type = edit->value.type;
        fields[i].underlying.number = 0.7;
    }
    for (size_t i = COUNT(kUnbalanceEdits); i < EDIT_COUNT; ++i)
        fields[i].underlying = (HfValue){.type = Edit(i)->value.type, .number = 177};
    BuildDeltas();
    assert(delta < EDIT_COUNT && weaponEdits[1] < EDIT_COUNT);
    Step();
    assert(!setCalls && !packageCalls && !passiveCalls && UnbalanceStatus(NULL, 0) == UNBALANCE_WAITING);
    gameState = HF_STATE_SHIP;
    unavailable = delta;
    Step();
    assert(!setCalls && UnbalanceStatus(error, sizeof error) == UNBALANCE_WAITING);
    assert(strstr(error, Edit(delta)->key));
    unavailable = EDIT_COUNT;
    Step();
    assert(!setCalls && packageCalls && UnbalanceStatus(NULL, 0) == UNBALANCE_WAITING);
    packageState = HF_PACKAGE_RESIDENT;
    Step();
    assert(UnbalanceStatus(NULL, 0) == UNBALANCE_READY && setCalls == COUNT(kUnbalanceEdits));
    CheckFields(&selection, 1);
    assert(UnbalanceMitigationStatus() == UNBALANCE_SOLO);
    Step();
    assert(setCalls == COUNT(kUnbalanceEdits) && !releaseCalls);

    UnbalanceSelection changed = selection;
    changed.swaps = 1;
    packageState = 0;
    Submit(&changed, UNBALANCE_REJECTED);
    assert(UnbalanceStatus(error, sizeof error) == UNBALANCE_REJECTED && strstr(error, "Donor package refused"));
    CheckFields(&selection, 1);
    packageState = HF_PACKAGE_RESIDENT;
    Submit(&changed, UNBALANCE_ACCEPTED);
    selection = changed;
    CheckFields(&selection, 1);
    assert(setCalls == EDIT_COUNT);
    CheckDeltas();
    int dominator = 0;
    for (uint32_t i = 0; i < deltaCount; ++i)
        dominator |= deltaOwner[i] == EDIT_COUNT - 1 && deltaData[i] == HF_PROJECTILE_P40K_BOLT_PISTOL;
    assert(dominator);
    BuildDeltas(); /* another replacement copies the old values */
    Step();
    CheckDeltas();
    CheckSentry(HF_ENTITY_GATLING_SENTRY, 275);
    CheckSentry(HF_ENTITY_AMG43_MACHINE_GUN_SENTRY, 135);

    changed.targets[Edit(weaponEdits[0])->target] = 0;
    Submit(&changed, UNBALANCE_ACCEPTED);
    CheckFields(&changed, 1);
    changed.sections[weaponSection] = 0;
    Submit(&changed, UNBALANCE_ACCEPTED);
    CheckFields(&changed, 1);
    assert(!fields[EDIT_COUNT - 1].held);
    changed.sections[weaponSection] = 1;
    Submit(&changed, UNBALANCE_ACCEPTED);
    CheckFields(&changed, 1);
    assert(!fields[weaponEdits[0]].held && fields[weaponEdits[1]].held && fields[EDIT_COUNT - 1].held);
    changed.swaps = 0;
    Submit(&changed, UNBALANCE_ACCEPTED);
    assert(!fields[EDIT_COUNT - 1].held);
    changed.swaps = 1;
    Submit(&changed, UNBALANCE_ACCEPTED);

    changed.mitigation = 95;
    Submit(&changed, UNBALANCE_ACCEPTED);
    assert(fields[mitigationEdit].value.number == 0.05);
    gameState = HF_STATE_MISSION;
    Step();
    CheckFields(&changed, 1);
    readable = 0;
    Step();
    assert(fields[mitigationEdit].value.number == 0.05);
    readable = 1;
    passives.players = 2;
    Step();
    assert(UnbalanceMitigationStatus() == UNBALANCE_COOP);
    assert(EqualValues(&fields[mitigationEdit].value, &Edit(mitigationEdit)->value));
    passives.players = 1;
    Step();
    assert(UnbalanceMitigationStatus() == UNBALANCE_SOLO && fields[mitigationEdit].value.number == 0.05);

    selection = changed;
    changed.enabled = 0;
    unsigned previousPersisted = persisted, previousReleased = releaseCalls;
    Submit(&changed, UNBALANCE_REJECTED);
    assert(persisted == previousPersisted && releaseCalls == previousReleased);
    CheckFields(&selection, 1);

    fields[delta].held = 0; /* The loader owns component reloads; the fixture relocates an extra stat. */
    gameState = HF_STATE_SHIP;
    Step();
    CheckFields(&selection, 1);
    fields[delta].held = 0;
    assert(entitiesReady);
    entitiesReady(&mod, HF_EVENT_ENTITIES_READY, NULL);
    assert(!fields[delta].held);
    Step();
    CheckFields(&selection, 1);
    assert(UnbalanceRequest(&changed, Persist, &persisted));
    gameState = HF_STATE_NONE;
    Step();
    assert(UnbalanceStatus(error, sizeof error) == UNBALANCE_REJECTED && strstr(error, "left the Destroyer"));
    assert(persisted == previousPersisted && releaseCalls == previousReleased);

    gameState = HF_STATE_SHIP;
    leaveOnWrite = 1;
    Submit(&changed, UNBALANCE_REJECTED);
    assert(persisted == previousPersisted);
    CheckFields(&selection, 1);
    gameState = HF_STATE_SHIP;

    canPersist = 0;
    Submit(&changed, UNBALANCE_REJECTED);
    assert(persisted == previousPersisted + 1);
    CheckFields(&selection, 1);
    canPersist = 1;
    Submit(&changed, UNBALANCE_ACCEPTED);
    CheckFields(&changed, 1);
    CheckDeltas();
    assert(UnbalanceMitigationStatus() == UNBALANCE_MITIGATION_OFF);
    HfLiveValue value;
    assert(ReadField(mitigationEdit, &value) && value.now.number == 0.7);

    refuse = weaponEdits[1];
    Submit(&selection, UNBALANCE_REJECTED);
    assert(UnbalanceStatus(error, sizeof error) == UNBALANCE_REJECTED && strstr(error, Edit(refuse)->key));
    CheckFields(&changed, 1);

    refuseRelease = 0;
    Submit(&selection, UNBALANCE_MISMATCH);
    assert(UnbalanceStatus(error, sizeof error) == UNBALANCE_MISMATCH && strstr(error, "Rollback refused"));
    assert(fields[0].held);
    refuse = refuseRelease = EDIT_COUNT;
    Submit(&changed, UNBALANCE_ACCEPTED);
    CheckFields(&changed, 1);
    Submit(&selection, UNBALANCE_ACCEPTED);
    CheckFields(&selection, 1);

    changed = selection;
    changed.targets[Edit(mitigationEdit)->target] = 0;
    canSetPassive = 0;
    Submit(&changed, UNBALANCE_REJECTED);
    CheckFields(&selection, 1);
    canSetPassive = 1;
    passives.players = 2;
    Submit(&changed, UNBALANCE_ACCEPTED);
    CheckFields(&changed, 0);
    assert(UnbalanceMitigationStatus() == UNBALANCE_MITIGATION_OFF);
    puts("reversible live edits, projectile swaps and mitigation tests passed");
    return 0;
}
