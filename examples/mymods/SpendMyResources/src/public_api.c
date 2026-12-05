static HfMod* public_mod;
static volatile LONG public_game_thread;
static int shop_tick_active;

static int32_t PublicAccess(void)
{
    DWORD thread = (DWORD)InterlockedCompareExchange(&public_game_thread, 0, 0);
    if (!thread) return SMR_API_NOT_READY;
    if (thread != GetCurrentThreadId()) return SMR_API_WRONG_THREAD;
    if (shop_tick_active || wallet_adjusting) return SMR_API_BUSY;
    AcquireSRWLockShared(&shop_lock);
    int ready = config_runtime_ready && !shop_failed;
    ReleaseSRWLockShared(&shop_lock);
    return ready ? SMR_API_APPLIED : SMR_API_NOT_READY;
}

static int32_t PublicBadArgument(const char* reason)
{
    HF_API(public_mod)->log(public_mod, "Spend My Resources API: %s", reason);
    return SMR_API_INVALID_ARGUMENT;
}

static int32_t AdjustLiveWallet(uint32_t currency, int64_t delta, uint32_t state)
{
    HfMod* mod = public_mod;
    const HfApi* api = HF_API(mod);
    uintptr_t manager = game_base ? Inventory(api) : 0;
    if (!manager || manager != ledger_manager || !ledger_open) return SMR_API_NOT_READY;

    uint32_t id = kCurrencies[currency].id;
    unsigned before, cap = 0, after;
    uintptr_t record = ItemRecord(api, manager, id, &before);
    if (!record || (delta > 0 && api->read(record + 0x18, &cap, sizeof cap))) return SMR_API_NOT_READY;
    int64_t next = before + delta;
    if (next < 0) return SMR_API_INSUFFICIENT_FUNDS;
    if (delta > 0 && (next > UINT32_MAX || (cap && next > cap))) return SMR_API_CAP_EXCEEDED;

    if (delta > 0) inventory_add(manager, id, (uint32_t)delta, 0, NULL, 0);
    else inventory_remove(manager, id, (uint32_t)-delta);
    char detail[128], message[192];
    if (!ItemRecord(api, manager, id, &after) || after != (unsigned)next)
        snprintf(detail, sizeof detail, "Runtime wallet change failed verification; ledger unchanged.");
    else if (SaveTransaction(api, manager, detail, sizeof detail))
    {
        AcquireSRWLockExclusive(&shop_lock);
        wallet = ledger_wallet.amount[REQUISITION_SLIPS];
        if (state == HF_STATE_SHIP) memcpy(currency_amount, ledger_wallet.amount, sizeof currency_amount);
        ReleaseSRWLockExclusive(&shop_lock);
        api->log(mod, "Public wallet: %s updated from %u to %u.", kCurrencies[currency].name, before, after);
        return SMR_API_APPLIED;
    }
    snprintf(message, sizeof message, "Public wallet adjustment stopped. %s Shop disabled; do not retry.", detail);
    StopShop(mod, message);
    return SMR_API_WALLET_FAILED;
}

static int32_t PublicAdjustWallet(uint32_t currency, int64_t delta)
{
    int32_t access = PublicAccess();
    if (access != SMR_API_APPLIED) return access;
    if (currency >= CURRENCY_COUNT || !delta || delta < -(int64_t)UINT32_MAX || delta > UINT32_MAX)
        return PublicBadArgument("Wallet adjustment requires a known currency and a nonzero 32-bit magnitude.");
    uint32_t state = HF_API(public_mod)->game_state(public_mod);
    if (state != HF_STATE_SHIP && state != HF_STATE_MISSION) return SMR_API_NOT_READY;

    AcquireSRWLockExclusive(&shop_lock);
    int busy = TransactionInProgress();
    if (!busy) wallet_adjusting = 1;
    ReleaseSRWLockExclusive(&shop_lock);
    if (busy) return SMR_API_BUSY;
    int32_t result = AdjustLiveWallet(currency, delta, state);
    AcquireSRWLockExclusive(&shop_lock);
    wallet_adjusting = 0;
    ReleaseSRWLockExclusive(&shop_lock);
    return result;
}

static int32_t PublicSetRate(uint32_t currency, uint32_t points)
{
    int32_t access = PublicAccess();
    if (access != SMR_API_APPLIED) return access;
    if (currency >= CURRENCY_COUNT || !points)
        return PublicBadArgument("Exchange rates require a known currency and nonzero points.");
    session_rates[currency] = (SessionValue){points, 1};
    session_pending |= 1u << CONFIG_EXCHANGE;
    return SMR_API_QUEUED;
}

static int32_t PublicSetNamedValue(size_t file, const char* key, uint32_t amount)
{
    int32_t access = PublicAccess();
    if (access != SMR_API_APPLIED) return access;
    if (!key || !*key) return PublicBadArgument("Prices and kill rewards require a configuration key.");
    if (!ContentCatalogueReady() || (file == CONFIG_KILLS && !kill_rewards_ready)) return SMR_API_NOT_READY;

    for (size_t i = 0; i < ConfigValueCount(file); ++i)
    {
        const char* name = ConfigValueKey(file, i);
        if (!name || strcmp(name, key)) continue;
        unsigned limit = file == CONFIG_PRICES ? SmrMaxLoadoutPrice(i, PRICE_COUNT) : SMR_KILL_MAX_VALUE;
        if (amount > limit) return PublicBadArgument("Price or kill reward exceeds the configuration limit.");
        SessionValue* values = file == CONFIG_PRICES ? session_prices : session_kills;
        values[i] = (SessionValue){amount, 1};
        session_pending |= 1u << file;
        return SMR_API_QUEUED;
    }
    HF_API(public_mod)->log(public_mod, "%s: Unknown Spend My Resources API key: %s.", config_names[file], key);
    return SMR_API_UNKNOWN_KEY;
}

static int32_t PublicSetKillReward(const char* enemy, uint32_t amount)
{
    return PublicSetNamedValue(CONFIG_KILLS, enemy, amount);
}

static int32_t PublicSetPrice(const char* item, uint32_t amount)
{
    return PublicSetNamedValue(CONFIG_PRICES, item, amount);
}

HF_MOD_EXPORT const SmrApiV1* smr_get_api_v1(void)
{
    static const SmrApiV1 api = {PublicAdjustWallet, PublicSetRate, PublicSetKillReward, PublicSetPrice};
    return &api;
}
