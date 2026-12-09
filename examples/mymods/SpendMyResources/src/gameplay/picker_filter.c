enum {
    PICKER_APPEND = 0x18D43A0, PICKER_WEAPON_CALL = 0x18D7C1E, PICKER_STRATAGEM_CALL = 0x18D8C75,
    PICKER_CALL_SIZE = 5, PICKER_RECORDS_PER_READ = 64
};

typedef struct PickerCatalogueEntry {
    uint32_t definition, key, item, parent_delta, unused[2];
} PickerCatalogueEntry;
_Static_assert(sizeof(PickerCatalogueEntry) == 0x18, "Native picker catalogue entry");

static HfMod* picker_filter_mod;
static void (*picker_append)(void*, uint32_t, uint32_t, uint8_t, uint8_t);
static SmrPickerFilter picker_filter;
static int picker_read_warned;

SmrPickerFilter SmrGetPickerFilter(void)
{
    AcquireSRWLockShared(&shop_lock);
    SmrPickerFilter state = shop_failed ? SMR_PICKER_FILTER_UNAVAILABLE : picker_filter;
    ReleaseSRWLockShared(&shop_lock);
    return state;
}

void SmrTogglePickerFilter(void)
{
    AcquireSRWLockExclusive(&shop_lock);
    if (!shop_failed && picker_filter != SMR_PICKER_FILTER_UNAVAILABLE)
        picker_filter = picker_filter == SMR_PICKER_SHOW_PRICED ? SMR_PICKER_HIDE_PRICED : SMR_PICKER_SHOW_PRICED;
    ReleaseSRWLockExclusive(&shop_lock);
}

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

static int PickerItemPriced(HfMod* mod, PriceKind kind, uint32_t item)
{
    int priced = 0;
    AcquireSRWLockShared(&shop_lock);
    for (size_t i = 0; i < loadout_price_count && !priced; ++i)
    {
        const AccessItem* price = &kLoadoutPrices[i];
        if (price->kind != kind || !price->requisition) continue;
        if (kind == PRICE_WEAPON) priced = price->id == item;
        else
        {
            HfStratagemSettings row;
            priced = ExtraRow(HF_API(mod), price->id, &row) && row.stable_id == item;
        }
    }
    ReleaseSRWLockShared(&shop_lock);
    return priced;
}

static void AppendPickerCard(uintptr_t caller, void* list, uint32_t key, uint32_t section, uint8_t enabled, uint8_t blocked)
{
    const int weapon = caller == game_base + PICKER_WEAPON_CALL + PICKER_CALL_SIZE;
    const int stratagem = caller == game_base + PICKER_STRATAGEM_CALL + PICKER_CALL_SIZE;
    if ((weapon || stratagem) && SmrGetPickerFilter() == SMR_PICKER_HIDE_PRICED && SmrLoadoutOpen(picker_filter_mod))
    {
        const HfApi* api = HF_API(picker_filter_mod);
        const PriceKind kind = weapon ? PRICE_WEAPON : PRICE_STRATAGEM;
        uint32_t item;
        if (PickerItemId(api, Inventory(api), key, kind, &item))
        {
            if (PickerItemPriced(picker_filter_mod, kind, item)) return;
        }
        else if (!picker_read_warned)
        {
            picker_read_warned = 1;
            api->log(picker_filter_mod, "Priced items filter: could not resolve a briefing card; leaving it visible.");
        }
    }
    picker_append(list, key, section, enabled, blocked);
}

static __attribute__((noinline)) void PickerAppend(void* list, uint32_t key, uint32_t section, uint8_t enabled, uint8_t blocked)
{
    AppendPickerCard((uintptr_t)__builtin_return_address(0), list, key, section, enabled, blocked);
}

static void InitPickerFilter(HfMod* mod)
{
    const HfApi* api = HF_API(mod);
    if (!api->code_matches(game_base + PICKER_APPEND, "40 53 48 83 EC 20 44 8B 99 84 29 09 00 41 8B D8") ||
        !api->code_matches(game_base + PICKER_WEAPON_CALL - 14, "8B 55 04 41 B1 01 48 8B CB 44 88 5C 24 20 E8 7D C7 FF FF") ||
        !api->code_matches(game_base + PICKER_STRATAGEM_CALL - 10, "44 8B 43 F4 8B 17 88 44 24 20 E8 26 B7 FF FF") ||
        !api->code_matches(game_base + EXTRA_TABLE_LEA, "4C 8D 05"))
    {
        api->log(mod, "Priced items filter unavailable: native briefing code does not match the reviewed build.");
        return;
    }
    picker_filter_mod = mod;
    if (api->hook(mod, game_base + PICKER_APPEND, (void*)PickerAppend, (void**)&picker_append))
    {
        api->log(mod, "Priced items filter unavailable: could not hook the briefing card appender.");
        return;
    }
    AcquireSRWLockExclusive(&shop_lock);
    picker_filter = SMR_PICKER_SHOW_PRICED;
    ReleaseSRWLockExclusive(&shop_lock);
}
