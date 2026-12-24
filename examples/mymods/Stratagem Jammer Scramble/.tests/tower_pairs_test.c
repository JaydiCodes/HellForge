#include <assert.h>
#include <stdio.h>
#include <windows.h>

static ULONGLONG clock_ms;
static ULONGLONG Clock(void) { return clock_ms; }
#define GetTickCount64 Clock
#include "../src/jammer_scramble.c"

struct HfMod { const HfApi* api; };

static uint8_t world[0xF3EF28 + 0x8A0], types[4096 * 32], area_settings[8 * 16 + 5 * 28];
static uint8_t blockers[0x48], areas[0x48], engine[0x408], manager[0x210], resources[0x90];
static uint64_t ref_rows[16][2];
static struct { uintptr_t entries; uint32_t capacity; } system_map;
static uintptr_t world_cell, blocker_cell, area_cell, engine_cell, system_cell;
static EntityDescriptor towers[] = {{JAMMER_TOWER, 25, 4, 7}, {JAMMER_TOWER, 26, 5, 8}, {1, 27, 6, 9}};
static EntityDescriptor mounts[8];
static uintptr_t blocker_rows[3], area_rows[8];
static uint8_t blocker_active[] = {1, 1, 1}, area_active[8];
static const float point[2][3] = {{30, 40, 5}, {35, 40, 5}};
static uint32_t state = HF_STATE_MISSION;
static int resident_package, resident_unit, package_calls, spawn_calls, remove_calls, authority = 1;
static uintptr_t unreadable;
static uint32_t hidden_entity, spawn_network = LOCAL_NETWORK_ID;
static uint32_t removed[8];
static const void* spawn_context[8];
static unsigned pulse_writes;
static float blocker_radius = 50;
static float base_radius = 50;
static unsigned base_writes;
static unsigned live_attempts;
static int refuse_live_update;

static uintptr_t Global(HfMod* mod, const char* name)
{
    (void)mod;
    return !strcmp(name, "EntityManager") ? (uintptr_t)&world_cell : 0;
}

static int Read(uintptr_t from, void* to, size_t size)
{
    if (from == unreadable) return 1;
    if (from == native.game + 0x3326568) from = (uintptr_t)&blocker_cell;
    else if (from == native.game + 0x33264B0) from = (uintptr_t)&area_cell;
    else if (from == native.game + 0x347CEB0) from = (uintptr_t)&system_cell;
    else if (from == native.exe + 0x1A10208) from = (uintptr_t)&engine_cell;
    memcpy(to, (const void*)from, size);
    return 0;
}

static int Write(uintptr_t to, const void* from, size_t size)
{
    assert(to == (uintptr_t)area_settings + 8 * 16 + 4 * 28 + 12 && size == sizeof(float));
    memcpy((void*)to, from, size);
    return 0;
}

static int SetLive(HfMod* mod, HfRef target, const HfField* field, const HfValue* value, uint32_t flags)
{
    (void)mod;
    assert(target == JAMMER_TOWER && !flags && !strcmp(field->component, "StratagemBlockerComponentData"));
    assert(field->offset == 12 && field->type == HF_TYPE_F32);
    ++live_attempts;
    if (refuse_live_update) return 0;
    if (value)
    {
        JammerSettings settings;
        JammerGetSettings(&settings);
        assert(value->type == HF_TYPE_F32 && value->number >= settings.minimum_radius &&
            value->number <= BlockRange(&settings, pulse_towers));
        blocker_radius = (float)value->number;
        ++pulse_writes;
    }
    else blocker_radius = base_radius;
    return HF_APPLIES_RESPAWN;
}

static int SetField(HfMod* mod, HfRef target, const HfField* field, const HfValue* value)
{
    (void)mod;
    assert(target == JAMMER_TOWER && field->offset == 12 && value->type == HF_TYPE_F32);
    ++base_writes;
    base_radius = (float)value->number;
    return 0;
}

static float CloneRadius(void)
{
    float radius;
    memcpy(&radius, area_settings + 8 * 16 + 4 * 28 + 12, sizeof radius);
    return radius;
}

static void CheckPulseDistribution(void)
{
    unsigned short_rolls = 0, long_rolls = 0;
    for (uint32_t i = 0; i < 4096; ++i)
    {
        const float radius = PulseRadius(&default_settings, 300, i << 20);
        assert(radius >= 50 && radius <= 300);
        short_rolls += radius < 100;
        long_rolls += radius > 250;
    }
    assert(short_rolls > 1400 && short_rolls < 1550 && long_rolls > 140 && long_rolls < 190);
    assert(PulseRadius(&default_settings, 300, 0) == 50 && PulseRadius(&default_settings, 300, UINT32_MAX) > 299);
}

static void Log(HfMod* mod, const char* fmt, ...) { (void)mod; (void)fmt; }
static uint32_t State(HfMod* mod) { (void)mod; return state; }
static int Authority(HfMod* mod, uint32_t id) { (void)mod; assert(id >= 81 && id < 89); return authority; }
static const void* Descriptor(uint32_t id) { return id >= 81 && id < 89 && id != hidden_entity ? &mounts[id - 81] : NULL; }
static const float* Position(uint32_t unit, int32_t node) { return node == 0 && unit >= 4 && unit <= 5 ? point[unit - 4] : NULL; }
static uint8_t UnitLoaded(uint64_t type, uint64_t id) { return resident_unit && type == UNIT_RESOURCE_TYPE && id == SCRAMBLER_UNIT; }
static int PackageLoaded(uint64_t id) { assert(id == scrambler_package); return resident_package; }

static void RequestPackage(uintptr_t system, const uint64_t* ids, uint32_t count)
{
    assert(system == (uintptr_t)&system_map && count == 1 && ids[0] == scrambler_package);
    ++package_calls;
}

static uint32_t* Request(uint32_t* entity, uint64_t type, SpawnRequest* request)
{
    const int i = spawn_calls++;
    assert(i < 8 && type == tower_mount && request->authority == 1 && request->network == LOCAL_NETWORK_ID);
    assert(request->pose[12] == 30 || request->pose[12] == 35);
    assert(request->pose[13] == 40 && request->pose[14] == 5);
    assert(request->context != NULL && request->options == NULL);
    spawn_context[i] = request->context;
    mounts[i] = (EntityDescriptor){type, 81u + (uint32_t)i, 11u + (uint32_t)i, spawn_network};
    area_active[i] = 1;
    *entity = mounts[i].entity;
    return entity;
}

static void Remove(void* owner, uint32_t id)
{
    assert(owner == world && id >= 81 && id < 89 && mounts[id - 81].resource == tower_mount);
    removed[remove_calls++] = id;
}

static void PutPtr(uint8_t* to, const void* at)
{
    const uintptr_t value = (uintptr_t)at;
    memcpy(to, &value, sizeof value);
}

static void Update(HfMod* mod)
{
    Tick(mod, 0, NULL);
    clock_ms += 100;
}

static void PublishForTest(const JammerSettings* settings)
{
    AcquireSRWLockExclusive(&settings_lock);
    live_settings = *settings;
    ReleaseSRWLockExclusive(&settings_lock);
}

static void CheckRuntimeSettings(HfMod* mod)
{
    mounts[5] = (EntityDescriptor){0};
    Update(mod);
    blocker_active[0] = 1;
    Update(mod);
    Update(mod);
    assert(spawn_calls == 7 && remove_calls == 6 && CloneRadius() == 300);
    const uint32_t old_roll = pulse_rng;
    const uint64_t old_next = next_pulse;
    const float old_radius = blocker_radius;
    const unsigned old_writes = pulse_writes;
    JammerSettings changed = {25, 400, 80, 1500, 400};
    PublishForTest(&changed);
    Update(mod);
    assert(spawn_calls == 7 && remove_calls == 6 && CloneRadius() == 400);
    assert(base_writes == 0 && base_radius == 50 && pulse_writes == old_writes + 1);
    assert(pulse_rng == old_roll && next_pulse == old_next - 1000 + 1500);
    assert(fabsf(blocker_radius - (25 + (old_radius - 50) * 375 / 250)) < 0.001f);

    const float wide_radius = blocker_radius;
    changed.block_range = 100;
    PublishForTest(&changed);
    clock_ms -= 100;
    next_poll = 0;
    Update(mod);
    assert(CloneRadius() == 400 && pulse_rng == old_roll);
    assert(fabsf(blocker_radius - (25 + (wide_radius - 25) * 75 / 375)) < 0.001f);

    changed.pulse_ms = 250;
    PublishForTest(&changed);
    const uint64_t due = old_next - 1000 + 250, now = clock_ms;
    Update(mod);
    assert(spawn_calls == 7 && remove_calls == 6 && CloneRadius() == 400);
    assert(now >= due && pulse_rng != old_roll && next_pulse == now + 250 - (now - due) % 250);

    const uint32_t three = 3;
    towers[2].resource = 1;
    memcpy(blockers + 0xC, &three, sizeof three);
    Update(mod);
    assert(spawn_calls == 8 && remove_calls == 6 && CloneRadius() == 480);
    int surviving = 0;
    for (unsigned i = 0; i < MAX_TOWERS; ++i) surviving |= pairs[i].tower == 25 && pairs[i].mount == 87;
    assert(surviving);

    blocker_active[0] = blocker_active[1] = 0;
    Update(mod);
    assert(blocker_radius == 25 && base_writes == 0 && idle_clean);
    PublishForTest(&default_settings);
    Update(mod);
    assert(blocker_radius == 50 && base_writes == 0 && idle_clean);

    changed = (JammerSettings){10, 300, 0, 1000, 300};
    PublishForTest(&changed);
    refuse_live_update = 1;
    const unsigned previous_attempts = live_attempts;
    Update(mod);
    assert(live_attempts == previous_attempts + 1 && blocker_radius == 50);
    Update(mod);
    assert(live_attempts == previous_attempts + 1);
    refuse_live_update = 0;
    clock_ms = next_idle_retry;
    Update(mod);
    assert(live_attempts == previous_attempts + 2 && blocker_radius == 10 && base_writes == 0);
}

static void CheckOutwardPulse(HfMod* mod)
{
    JammerSettings settings = {50, 500, 60, 1000, 300, 1};
    PublishForTest(&settings);
    const uint64_t start = 1000000;
    for (unsigned cycle = 0; cycle < 3; ++cycle)
    {
        float previous = 0;
        for (unsigned step = 0; step < 10; ++step)
        {
            /* Late frames must still reach both ends of the range. */
            const uint64_t late = step ? cycle * 16 : 0;
            PulseBlocker(mod, start + cycle * 1000 + step * 100 + late, 1, &settings);
            assert(blocker_radius >= previous);
            if (!step) assert(blocker_radius == 50);
            if (step == 4 && !cycle) assert(fabsf(blocker_radius - 175) < 0.001f);
            previous = blocker_radius;
        }
        assert(blocker_radius == 300);
    }
    const unsigned held = live_attempts;
    PulseBlocker(mod, start + 2990, 1, &settings);
    assert(live_attempts == held);
    PulseBlocker(mod, start + 2995, 3, &settings);
    assert(live_attempts == held + 1 && blocker_radius == 420);

    settings.pulse_ms = 10000;
    PublishForTest(&settings);
    PulseBlocker(mod, start + 3000, 1, &settings);
    assert(blocker_radius > 50 && blocker_radius < 80);
    PulseBlocker(mod, start + 11900, 1, &settings);
    assert(blocker_radius == 300);
    PulseBlocker(mod, start + 12000, 1, &settings);
    assert(blocker_radius == 50);

    settings.outward_pulse = 0;
    PublishForTest(&settings);
    PulseBlocker(mod, start + 12100, 1, &settings);
    assert(next_pulse == start + 22100 && blocker_radius == PulseRadius(&settings, 300, pulse_rng));
    const unsigned random_writes = live_attempts;
    PulseBlocker(mod, start + 22000, 1, &settings);
    assert(live_attempts == random_writes);
    settings.outward_pulse = 1;
    PublishForTest(&settings);
    PulseBlocker(mod, start + 22050, 1, &settings);
    assert(blocker_radius == 50 && next_pulse == start + 32050);
}

int main(void)
{
    CheckPulseDistribution();
    pulse_rng = UINT32_C(0x12345678);
    const HfApi api = {.size = sizeof api, .log = Log, .read = Read, .write = Write, .set_field = SetField,
        .set_live = SetLive, .game_state = State, .global = Global, .is_authority = Authority};
    HfMod mod = {&api};
    native.game = 1;
    native.exe = 2;
    native.spawn = Request;
    native.describe = Descriptor;
    native.unit_loaded = UnitLoaded;
    native.position = Position;
    native.remove = Remove;
    native.request_package = RequestPackage;
    native.package_loaded = PackageLoaded;

    tower_mount = UINT64_C(0xABCD);
    world_cell = (uintptr_t)world;
    blocker_cell = (uintptr_t)blockers;
    area_cell = (uintptr_t)areas;
    engine_cell = (uintptr_t)engine;
    system_cell = (uintptr_t)&system_map;
    PutPtr(world + 0xF12EA0, types);
    PutPtr(world + 0xF12508, area_settings);
    PutPtr(engine + 0x400, manager);
    PutPtr(manager + 0x208, resources);
    system_map.entries = (uintptr_t)ref_rows;
    system_map.capacity = 16;
    for (unsigned i = 0; i < 12; ++i) ref_rows[i][0] = i + 1;
    memcpy(types + (tower_mount & 4095) * 32, &tower_mount, sizeof tower_mount);
    const uint32_t three = 3, eight = 8;
    memcpy(blockers + 0xC, &three, sizeof three);
    memcpy(areas + 0xC, &eight, sizeof eight);
    for (unsigned i = 0; i < 3; ++i) blocker_rows[i] = (uintptr_t)&towers[i];
    for (unsigned i = 0; i < 8; ++i) area_rows[i] = (uintptr_t)&mounts[i];
    PutPtr(blockers + 0x30, blocker_rows);
    PutPtr(blockers + 0x40, blocker_active);
    PutPtr(areas + 0x30, area_rows);
    PutPtr(areas + 0x40, area_active);

    AreaIndex index[2] = {{SCRAMBLER_MOUNT, 0, 0}, {tower_mount, 0, 0}};
    memcpy(area_settings, index, sizeof index);
    const float vanilla_radius = 150;
    memcpy(area_settings + 8 * 16 + 12, &vanilla_radius, sizeof vanilla_radius);
    memcpy(area_settings + 8 * 16 + 4 * 28 + 12, &vanilla_radius, sizeof vanilla_radius);

    Update(&mod);
    assert(package_calls == 0 && spawn_calls == 0 && pulse_writes == 1);
    const float first_pulse = blocker_radius;
    index[1].record = 4;
    memcpy(area_settings, index, sizeof index);
    Update(&mod);
    assert(package_calls == 0 && spawn_calls == 0);
    ref_rows[11][0] = 0;
    Update(&mod);
    Update(&mod);
    assert(package_calls == 1 && spawn_calls == 0);
    resident_unit = 1;
    Update(&mod);
    assert(spawn_calls == 0);
    resident_unit = 0;
    resident_package = 1;
    Update(&mod);
    assert(spawn_calls == 0);
    resident_unit = 1;
    Update(&mod);
    Update(&mod);
    assert(spawn_calls == 2 && remove_calls == 0 && spawn_context[0] != spawn_context[1]);
    assert(CloneRadius() == 360);
    assert(!memcmp(&vanilla_radius, area_settings + 8 * 16 + 12, sizeof vanilla_radius));

    authority = 0;
    blocker_active[0] = 0;
    Update(&mod);
    assert(remove_calls == 0 && CloneRadius() == 300 && pulse_writes == 2);
    assert(fabsf(blocker_radius - (50 + (first_pulse - 50) * 250 / 310)) < 0.001f);
    authority = 1;
    clock_ms = 950;
    Update(&mod);
    assert(remove_calls == 1 && removed[0] == 81);
    clock_ms = 999;
    Tick(&mod, 0, NULL);
    assert(pulse_writes == 2);
    clock_ms = 1000;
    blocker_active[0] = 1;
    Update(&mod);
    assert(spawn_calls == 2 && remove_calls == 1 && CloneRadius() == 360);
    assert(pulse_writes == 3 && blocker_radius != first_pulse);
    const float second_pulse = blocker_radius;
    mounts[0] = (EntityDescriptor){SCRAMBLER_MOUNT, 81, 11, 15};
    area_active[0] = 0;
    towers[2].resource = JAMMER_TOWER;
    Update(&mod);
    assert(spawn_calls == 3 && remove_calls == 1 && CloneRadius() == 420);
    assert(fabsf(blocker_radius - (50 + (second_pulse - 50) * 370 / 310)) < 0.001f);
    assert(!memcmp(&vanilla_radius, area_settings + 8 * 16 + 12, sizeof vanilla_radius));

    const uint32_t one = 1;
    memcpy(blockers + 0xC, &one, sizeof one);
    Update(&mod);
    assert(remove_calls == 2 && removed[1] == 82 && CloneRadius() == 300);
    assert(fabsf(blocker_radius - (50 + (second_pulse - 50) * 250 / 310)) < 0.001f);
    state = HF_STATE_PREPARE_SHIP;
    Update(&mod);
    assert(remove_calls == 3 && removed[2] == 83);
    assert(package_calls == 1 && blocker_radius == 50);

    mounts[1] = mounts[2] = (EntityDescriptor){0};
    Update(&mod);
    state = HF_STATE_MISSION;
    hidden_entity = 84;
    spawn_network = 1234;
    Update(&mod);
    Update(&mod);
    assert(spawn_calls == 4 && remove_calls == 3);
    blocker_active[0] = 0;
    Update(&mod);
    assert(spawn_calls == 4 && remove_calls == 3);
    hidden_entity = 0;
    unreadable = (uintptr_t)&mounts[3];
    Update(&mod);
    assert(remove_calls == 3);
    unreadable = 0;
    authority = 0;
    Update(&mod);
    assert(remove_calls == 3);
    authority = 1;
    Update(&mod);
    assert(remove_calls == 4 && removed[3] == 84);

    mounts[3] = (EntityDescriptor){0};
    Update(&mod);
    blocker_active[0] = 1;
    spawn_network = LOCAL_NETWORK_ID;
    Update(&mod);
    Update(&mod);
    assert(spawn_calls == 5);
    mounts[4].network = 4321;
    blocker_active[0] = 0;
    Update(&mod);
    assert(remove_calls == 5 && removed[4] == 85);

    mounts[4] = (EntityDescriptor){0};
    Update(&mod);
    blocker_active[0] = 1;
    hidden_entity = 86;
    Update(&mod);
    blocker_active[0] = 0;
    hidden_entity = 0;
    mounts[5].resource = SCRAMBLER_MOUNT;
    Update(&mod);
    assert(remove_calls == 5);
    mounts[5].resource = tower_mount;
    Update(&mod);
    assert(remove_calls == 6 && removed[5] == 86);
    CheckRuntimeSettings(&mod);
    CheckOutwardPulse(&mod);
    puts("Tower pair tests passed");
}
