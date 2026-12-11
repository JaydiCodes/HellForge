#include "../src/jammer_scramble.c"
#include <assert.h>

struct HfMod { const HfApi* api; };

static int ReadFixture(uintptr_t address, void* out, size_t size)
{
    memcpy(out, (const void*)address, size);
    return 0;
}

int main(void)
{
    const HfApi api = {.read = ReadFixture};
    HfMod mod = {&api};
    uint8_t blockers[0x48] = {0}, units[0x70] = {0};
    uint8_t records[2 * 0x308] = {0};
    const uintptr_t blocker_base = (uintptr_t)blockers, unit_base = (uintptr_t)units;
    Entity descriptors[] = {{AUTOMATON_BLOCKER, 1, 0}, {AUTOMATON_BLOCKER, 2, 0}};
    const uintptr_t slots[] = {(uintptr_t)&descriptors[0], (uintptr_t)&descriptors[1]};
    uint8_t enabled[] = {1, 0};
    const EntityIndex entries[] = {{0, 0}, {1, 0}, {2, 1}, {0, 0}};
    const EntityMap map = {(uintptr_t)entries, 4, 0, 1};
    const uint32_t count = 2;
    const uintptr_t slots_at = (uintptr_t)slots, enabled_at = (uintptr_t)enabled, records_at = (uintptr_t)records;
    const Position second = {400.0f, 0.0f, 0.0f};
    memcpy(blockers + 0xC, &count, sizeof count);
    memcpy(blockers + 0x30, &slots_at, sizeof slots_at);
    memcpy(blockers + 0x40, &enabled_at, sizeof enabled_at);
    memcpy(units + 0x40, &map, offsetof(EntityMap, multiplier) + sizeof map.multiplier);
    memcpy(units + 0x68, &records_at, sizeof records_at);
    memcpy(records + 0x308 + 0x2E0, &second, sizeof second);

    assert(ActiveJammerInRange(&mod, blocker_base, unit_base, (Position){150, 0, 200}) == 1);
    assert(ActiveJammerInRange(&mod, blocker_base, unit_base, (Position){150, 0, 200.01f}) == 0);
    assert(ActiveJammerInRange(&mod, blocker_base, unit_base, second) == 0);
    enabled[1] = 1;
    assert(ActiveJammerInRange(&mod, blocker_base, unit_base, second) == 1);
    descriptors[1].resource = 42;
    assert(ActiveJammerInRange(&mod, blocker_base, unit_base, second) == 0);
    return 0;
}
