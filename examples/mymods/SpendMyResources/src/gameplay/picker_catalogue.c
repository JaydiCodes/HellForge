enum { PICKER_RECORDS_PER_READ = 64 };

typedef struct PickerCatalogueEntry {
    uint32_t definition, key, item, parent_delta, unused[2];
} PickerCatalogueEntry;
_Static_assert(sizeof(PickerCatalogueEntry) == 0x18, "Native picker catalogue entry");

static int PickerItemId(const HfApi* api, uintptr_t manager, uint32_t key, PriceKind kind, uint32_t* item)
{
    uint32_t count;
    if (!manager || api->read(manager + inventory_layout->count, &count, sizeof count) ||
        count > inventory_layout->capacity) return 0;
    const uintptr_t entries = manager + inventory_layout->records + (uintptr_t)inventory_layout->capacity * INVENTORY_STRIDE;
    PickerCatalogueEntry batch[PICKER_RECORDS_PER_READ];
    for (uint32_t first = 0; first < count; )
    {
        uint32_t size = count - first < PICKER_RECORDS_PER_READ ? count - first : PICKER_RECORDS_PER_READ;
        if (api->read(entries + first * sizeof batch[0], batch, size * sizeof batch[0])) return 0;
        for (uint32_t i = 0; i < size; ++i)
        {
            if (batch[i].key != key) continue;
            PickerCatalogueEntry entry = batch[i];
            if (kind == PRICE_WEAPON && entry.parent_delta)
            {
                const uint32_t index = first + i;
                if (entry.parent_delta > index ||
                    api->read(entries + (index - entry.parent_delta) * sizeof entry, &entry, sizeof entry)) return 0;
            }
            *item = entry.item;
            return 1;
        }
        first += size;
    }
    return 0;
}

static int PickerPriceMatches(const HfApi* api, const AccessItem* price, PriceKind kind, uint32_t item)
{
    if (price->kind != kind) return 0;
    if (kind == PRICE_WEAPON) return price->id == item;
    HfStratagemSettings row;
    return ExtraRow(api, price->id, &row) && row.stable_id == item;
}
