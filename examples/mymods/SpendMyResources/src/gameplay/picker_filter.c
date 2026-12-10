/* Kept for reuse; only the shop fixture includes this unit while filtering is disconnected. */
enum {
    PICKER_APPEND = 0x18D43A0, PICKER_WEAPON_CALL = 0x18D7C1E, PICKER_STRATAGEM_CALL = 0x18D8C75,
    PICKER_CALL_SIZE = 5
};

typedef enum SmrPickerFilter {
    SMR_PICKER_FILTER_UNAVAILABLE, SMR_PICKER_SHOW_PRICED, SMR_PICKER_HIDE_PRICED
} SmrPickerFilter;

static HfMod* picker_filter_mod;
static void (*picker_append)(void*, uint32_t, uint32_t, uint8_t, uint8_t);
static SmrPickerFilter picker_filter;
static int picker_read_warned;

static SmrPickerFilter SmrGetPickerFilter(void)
{
    AcquireSRWLockShared(&shop_lock);
    SmrPickerFilter state = shop_failed ? SMR_PICKER_FILTER_UNAVAILABLE : picker_filter;
    ReleaseSRWLockShared(&shop_lock);
    return state;
}

static void SmrTogglePickerFilter(void)
{
    AcquireSRWLockExclusive(&shop_lock);
    if (!shop_failed && picker_filter != SMR_PICKER_FILTER_UNAVAILABLE)
        picker_filter = picker_filter == SMR_PICKER_SHOW_PRICED ? SMR_PICKER_HIDE_PRICED : SMR_PICKER_SHOW_PRICED;
    ReleaseSRWLockExclusive(&shop_lock);
}

static int PickerItemPriced(HfMod* mod, PriceKind kind, uint32_t item)
{
    const HfApi* api = HF_API(mod);
    int priced = 0;
    AcquireSRWLockShared(&shop_lock);
    for (size_t i = 0; i < loadout_price_count && !priced; ++i)
        priced = kLoadoutPrices[i].requisition && PickerPriceMatches(api, &kLoadoutPrices[i], kind, item);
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

static uintptr_t PickerAppendThunk(void)
{
    SYSTEM_INFO system;
    GetSystemInfo(&system);
    uintptr_t align = system.dwAllocationGranularity - 1;
    uintptr_t limit = game_base + PICKER_WEAPON_CALL + PICKER_CALL_SIZE + INT32_MAX;
    for (uintptr_t at = game_base; at <= limit;)
    {
        MEMORY_BASIC_INFORMATION region;
        if (!VirtualQuery((void*)at, &region, sizeof region)) break;
        uintptr_t end = (uintptr_t)region.BaseAddress + region.RegionSize;
        uintptr_t next = (at + align) & ~align;
        if (region.State == MEM_FREE && next <= limit && next < end && end - next >= system.dwPageSize)
        {
            uint8_t code[14] = {0xFF, 0x25};
            uintptr_t destination = (uintptr_t)PickerAppend;
            memcpy(code + 6, &destination, sizeof destination);
            void* thunk = VirtualAlloc((void*)next, sizeof code, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
            if (thunk)
            {
                DWORD old;
                memcpy(thunk, code, sizeof code);
                if (VirtualProtect(thunk, sizeof code, PAGE_EXECUTE_READ, &old) &&
                    FlushInstructionCache(GetCurrentProcess(), thunk, sizeof code)) return (uintptr_t)thunk;
                VirtualFree(thunk, 0, MEM_RELEASE);
                break;
            }
        }
        if (end <= at) break;
        at = end;
    }
    return 0;
}

static uint32_t PickerCallOffset(uintptr_t call, uintptr_t destination)
{
    return (uint32_t)(destination - (call + PICKER_CALL_SIZE));
}

static int PickerCallsNative(const HfApi* api, uintptr_t call)
{
    uint8_t opcode;
    uint32_t offset;
    return !api->read(call, &opcode, sizeof opcode) && opcode == 0xE8 &&
        !api->read(call + 1, &offset, sizeof offset) && offset == PickerCallOffset(call, game_base + PICKER_APPEND);
}

static void InitPickerFilter(HfMod* mod)
{
    const HfApi* api = HF_API(mod);
    uintptr_t weapon = game_base + PICKER_WEAPON_CALL, stratagem = game_base + PICKER_STRATAGEM_CALL;
    if (!api->write_u32_if ||
        !api->code_matches(game_base + PICKER_APPEND, "40 53 48 83 EC 20 44 8B 99 84 29 09 00 41 8B D8") ||
        !api->code_matches(game_base + PICKER_WEAPON_CALL - 14, "8B 55 04 41 B1 01 48 8B CB 44 88 5C 24 20 E8 7D C7 FF FF") ||
        !api->code_matches(game_base + PICKER_STRATAGEM_CALL - 10, "44 8B 43 F4 8B 17 88 44 24 20 E8 26 B7 FF FF") ||
        !PickerCallsNative(api, weapon) || !PickerCallsNative(api, stratagem) ||
        !api->code_matches(game_base + EXTRA_TABLE_LEA, "4C 8D 05"))
    {
        api->log(mod, "Priced items filter unavailable: native briefing code does not match the reviewed build.");
        return;
    }
    picker_filter_mod = mod;
    picker_append = (void (*)(void*, uint32_t, uint32_t, uint8_t, uint8_t))(game_base + PICKER_APPEND);
    /* Leave the shared appender intact so other mods can recognize it for the Armory. */
    uintptr_t thunk = PickerAppendThunk();
    if (!thunk)
    {
        api->log(mod, "Priced items filter unavailable: could not allocate a briefing call target.");
        return;
    }
    uint32_t weapon_native = PickerCallOffset(weapon, game_base + PICKER_APPEND);
    uint32_t weapon_thunk = PickerCallOffset(weapon, thunk);
    if (api->write_u32_if(mod, weapon + 1, weapon_native, weapon_thunk))
    {
        VirtualFree((void*)thunk, 0, MEM_RELEASE);
        api->log(mod, "Priced items filter unavailable: could not redirect the briefing weapon call.");
        return;
    }
    if (api->write_u32_if(mod, stratagem + 1, PickerCallOffset(stratagem, game_base + PICKER_APPEND),
        PickerCallOffset(stratagem, thunk)))
    {
        if (api->write_u32_if(mod, weapon + 1, weapon_thunk, weapon_native))
            api->log(mod, "Priced items filter: weapon call could not be restored; it will pass through.");
        api->log(mod, "Priced items filter unavailable: could not redirect the briefing stratagem call.");
        return;
    }
    AcquireSRWLockExclusive(&shop_lock);
    picker_filter = SMR_PICKER_SHOW_PRICED;
    ReleaseSRWLockExclusive(&shop_lock);
    api->log(mod, "Priced items filter installed at briefing call sites; shared Armory appender unchanged.");
}
