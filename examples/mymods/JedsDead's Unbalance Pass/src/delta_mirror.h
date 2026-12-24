#pragma once
#include <stdio.h>
#include <string.h>
#include "hellforge_mod.h"

/* set_stat edits the game's own entity delta table. When a mod adds an attachment, HellForge gives the game a grown copy
 * of that table, which the edit never reaches. These carry the value over to the table the game reads. */

typedef struct DeltaArray { uintptr_t at; uint32_t count, unknown; } DeltaArray;
enum { DELTA_KEYS, DELTA_SETTINGS, DELTA_COMPONENTS, DELTA_DELTAS, DELTA_DATA, DELTA_ARRAYS, DELTA_LIMIT = 64 };

/* The table's open addressing: a key is at key % slots or after it, before the first empty slot. */
static int DeltaSetting(const HfApi* api, const DeltaArray* keys, uint64_t resource, uint32_t setting[2], uintptr_t settings)
{
    struct { uint64_t key; uint32_t index, unknown; } row;
    if (!keys->count) return 0;
    uint32_t at = (uint32_t)(resource % keys->count);
    for (uint32_t probe = 0; probe < keys->count; ++probe, at = at + 1 == keys->count ? 0 : at + 1)
    {
        if (api->read(keys->at + at * sizeof row, &row, sizeof row) || !row.key) return 0;
        if (row.key == resource)
            return !api->read(settings + row.index * 8ull, setting, 8) && setting[0] <= DELTA_LIMIT;
    }
    return 0;
}

/* Where the table the game reads holds a stat's four bytes, or 0. */
static uintptr_t ActiveDelta(HfMod* mod, const HfStat* stat)
{
    const HfApi* api = HF_API(mod);
    DeltaArray arrays[DELTA_ARRAYS];
    uint32_t component, member, setting[2], wanted[3], delta[3];
    uintptr_t table = 0;
    if (api->size < offsetof(HfApi, global) + sizeof api->global || strcmp(stat->kind, "EntityDelta") ||
        sscanf(stat->component, "%u:%u", &component, &member) != 2) return 0;
    const uintptr_t manager = (uintptr_t)hf_global_EntityManager(mod);
    if (!manager || api->read(manager + offsetof(HfEntityManager, entity_deltas), &table, sizeof table) || !table ||
        api->read(table, arrays, sizeof arrays) ||
        !DeltaSetting(api, &arrays[DELTA_KEYS], stat->resource, setting, arrays[DELTA_SETTINGS].at)) return 0;
    for (uint32_t i = 0; i < setting[0]; ++i)
    {
        if (api->read(arrays[DELTA_COMPONENTS].at + (setting[1] + i) * 12ull, wanted, sizeof wanted)) return 0;
        for (uint32_t k = 0; wanted[0] == component && k < wanted[2] && k < DELTA_LIMIT; ++k)
        {
            if (api->read(arrays[DELTA_DELTAS].at + (wanted[1] + k) * 12ull, delta, sizeof delta)) return 0;
            if (delta[0] == member && delta[1] == 4) return arrays[DELTA_DATA].at + delta[2];
        }
    }
    return 0;
}

static void MirrorDelta(HfMod* mod, const HfStat* stat)
{
    const HfApi* api = HF_API(mod);
    HfLiveValue live;
    uint32_t bits, now;
    const uintptr_t at = ActiveDelta(mod, stat);
    if (!at || !api->get_stat(mod, stat, &live)) return;
    if (live.now.type == HF_TYPE_F32)
    {
        const float value = (float)live.now.number;
        memcpy(&bits, &value, sizeof bits);
    }
    else bits = live.now.type == HF_TYPE_I32 ? (uint32_t)(int32_t)live.now.number : (uint32_t)live.now.number;
    if (api->read(at, &now, sizeof now) || now == bits) return;
    const int failed = api->write(at, &bits, sizeof bits);
    api->log(mod, "%s %s of %016llx in the table the game reads: %08x -> %08x", failed ? "Could not carry over" : "Carried over",
        stat->component, (unsigned long long)stat->resource, now, bits);
}
