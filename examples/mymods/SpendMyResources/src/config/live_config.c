enum {
    CONFIG_PRICES, CONFIG_EXCHANGE, CONFIG_DESTROYER, CONFIG_HELLDIVER, CONFIG_EQUIPMENT,
    CONFIG_MODDED, CONFIG_KILLS, CONFIG_STRATAGEM, CONFIG_COUNT
};
static const char* const config_names[CONFIG_COUNT] = {
    "prices.json", "exchange-rates.json", "destroyer-upgrades.json", "helldiver-upgrades.json",
    "equipment-upgrades.json", "modded-content.json", "kill-rewards.json", "stratagem-upgrades.json"
};
static struct {
    SmrConfigApplyState state;
    char message[384];
} config_apply[CONFIG_COUNT];
static char local_config[CONFIG_COUNT][SMR_CONFIG_SHARE_BYTES + 1];
static unsigned local_config_revision;
static volatile LONG share_host_config, using_host_config;

void SmrSetHostConfigSharing(int enabled) { InterlockedExchange(&share_host_config, enabled != 0); }
int SmrUsingHostConfig(void) { return InterlockedCompareExchange(&using_host_config, 0, 0) != 0; }

static SmrConfigInput ConfigCapture(size_t file)
{
    return (SmrConfigInput){NULL, local_config[file]};
}

/* Only the game thread queues and applies overrides; the saved files remain the base layer. */
typedef struct SessionValue { unsigned amount; int set; } SessionValue;
static SessionValue session_prices[SMR_MAX_RESTRICTED_ITEMS];
static SessionValue session_kills[ENEMY_COUNT + SMR_MAX_MODDED_ENEMIES];
static SessionValue session_rates[CURRENCY_COUNT];
static unsigned session_pending;

void SmrLockConfigRead(void) { AcquireSRWLockShared(&config_lock); }
void SmrUnlockConfigRead(void) { ReleaseSRWLockShared(&config_lock); }

static size_t ConfigIndex(const char* name)
{
    for (size_t i = 0; i < CONFIG_COUNT; ++i)
        if (!strcmp(config_names[i], name)) return i;
    return CONFIG_COUNT;
}

void SmrRequestConfigApply(HfMod* mod, const char* name)
{
    size_t i = ConfigIndex(name);
    if (i == CONFIG_COUNT)
    {
        HF_API(mod)->log(mod, "Cannot apply unknown configuration: %s.", name);
        return;
    }
    AcquireSRWLockExclusive(&shop_lock);
    config_apply[i].state = SMR_CONFIG_PENDING;
    const char* message = "Saved. Waiting for the next safe ship update.";
    if (!config_runtime_ready || shop_failed)
    {
        config_apply[i].state = SMR_CONFIG_FAILED;
        message = "Saved, but live application is unavailable. Restart the game to apply changes.";
    }
    else if (i == CONFIG_MODDED)
    {
        config_apply[i].state = SMR_CONFIG_RESTART;
        message = "Saved. Modded catalogue changes require a game restart.";
    }
    snprintf(config_apply[i].message, sizeof config_apply[i].message, "%s", message);
    ReleaseSRWLockExclusive(&shop_lock);
    HF_API(mod)->log(mod, "%s: %s", name, message);
}

SmrConfigApplyState SmrConfigApplyStatus(const char* name, char* result, size_t size)
{
    size_t i = ConfigIndex(name);
    if (i == CONFIG_COUNT)
    {
        snprintf(result, size, "Unknown configuration: %s.", name);
        return SMR_CONFIG_FAILED;
    }
    AcquireSRWLockShared(&shop_lock);
    SmrConfigApplyState state = config_apply[i].state;
    snprintf(result, size, "%s", config_apply[i].message);
    ReleaseSRWLockShared(&shop_lock);
    return state;
}

static int ConfigPurchaseHeld(size_t i)
{
    if (i == CONFIG_DESTROYER) return upgrade_purchased || upgraded_count;
    if (i == CONFIG_HELLDIVER)
        return HelldiverAny(helldiver_purchased) || helldiver_applied || helldiver_edit_count;
    if (i == CONFIG_EQUIPMENT)
        for (size_t group = 0; group < EQUIPMENT_GROUP_COUNT; ++group)
            if (equipment_purchased[group] || equipment_applied[group]) return 1;
    if (i == CONFIG_STRATAGEM) return StratagemPicksAny(&stratagem_purchased);
    return 0;
}

static size_t ConfigValueCount(size_t file)
{
    return file == CONFIG_PRICES ? loadout_price_count : ENEMY_COUNT + modded_enemy_count;
}

static const char* ConfigValueKey(size_t file, size_t i)
{
    if (file == CONFIG_PRICES) return loadout_price_keys[i];
    return i < ENEMY_COUNT ? kEnemies[i].name : modded_enemies[i - ENEMY_COUNT].key;
}

static unsigned* ConfigValue(size_t file, size_t i)
{
    if (file == CONFIG_PRICES) return &kLoadoutPrices[i].requisition;
    return i < ENEMY_COUNT ? &enemy_value[i] : &modded_enemies[i - ENEMY_COUNT].value;
}

static int ReloadValues(size_t file, char* detail, size_t size, const SmrConfigInput* input)
{
    const char* names[SMR_MAX_RESTRICTED_ITEMS + ENEMY_COUNT + SMR_MAX_MODDED_ENEMIES];
    const char* enemy_titles[SMR_MAX_MODDED_ENEMIES];
    unsigned values[SMR_MAX_RESTRICTED_ITEMS + ENEMY_COUNT + SMR_MAX_MODDED_ENEMIES];
    int prices = file == CONFIG_PRICES;
    size_t builtin = prices ? PRICE_COUNT : ENEMY_COUNT;
    size_t count = ConfigValueCount(file);
    if (!prices)
        for (size_t i = 0; i < modded_enemy_count; ++i) enemy_titles[i] = modded_enemies[i].name;
    for (size_t i = 0; i < count; ++i)
    {
        names[i] = ConfigValueKey(file, i);
        values[i] = i < builtin ? 0 : prices ? declared_prices[i] : declared_rewards[i - ENEMY_COUNT];
    }
    if (!SmrLoadLiveValues(prices, names, values, count, builtin, prices ? NULL : enemy_titles, detail, size, input))
        return 0;
    for (size_t i = 0; i < count; ++i) *ConfigValue(file, i) = values[i];
    return 1;
}

static int ReloadConfig(size_t i, char* detail, size_t size, const SmrConfigInput* input)
{
    switch (i)
    {
    case CONFIG_PRICES:
    case CONFIG_KILLS:
        return ReloadValues(i, detail, size, input);
    case CONFIG_EXCHANGE:
        return SmrLoadExchangeRates(exchange_points, detail, size, input);
    case CONFIG_DESTROYER:
        return SmrLoadUpgradeConfig(upgrade_tuning, detail, size, input);
    case CONFIG_HELLDIVER:
        return SmrLoadHelldiverConfig(helldiver_tuning, detail, size, input);
    case CONFIG_EQUIPMENT:
        return SmrLoadEquipmentConfig(kEquipmentGroups, EQUIPMENT_GROUP_COUNT, detail, size, input);
    case CONFIG_STRATAGEM:
        return SmrLoadStratagemConfig(&stratagem_tuning, detail, size, input);
    default:
        snprintf(detail, size, "This configuration requires a game restart.");
        return 0;
    }
}

static void ApplySessionValues(size_t file)
{
    if (file == CONFIG_EXCHANGE)
        for (size_t i = 0; i < CURRENCY_COUNT; ++i)
            if (session_rates[i].set) exchange_points[i] = session_rates[i].amount;
    if (file == CONFIG_PRICES || file == CONFIG_KILLS)
    {
        const SessionValue* values = file == CONFIG_PRICES ? session_prices : session_kills;
        for (size_t i = 0; i < ConfigValueCount(file); ++i)
            if (values[i].set) *ConfigValue(file, i) = values[i].amount;
    }
}

static int ApplySavedConfig(size_t i, HfMod* mod)
{
    int applied = 0;
    char detail[256] = "";
    const SmrConfigInput input = ConfigCapture(i);
    if ((i == CONFIG_HELLDIVER && !helldiver_config_loaded) ||
        (i == CONFIG_KILLS && !kill_rewards_ready))
    {
        config_apply[i].state = SMR_CONFIG_RESTART;
        snprintf(config_apply[i].message, sizeof config_apply[i].message,
            "Saved. Restart the game to enable hooks unavailable at startup.");
    }
    else if (ReloadConfig(i, detail, sizeof detail, &input))
    {
        ++local_config_revision;
        if (i == CONFIG_EQUIPMENT) equipment_config_loaded = 1;
        if (i == CONFIG_STRATAGEM) stratagem_config_loaded = 1;
        config_apply[i].state = SMR_CONFIG_APPLIED;
        snprintf(config_apply[i].message, sizeof config_apply[i].message, "Saved and applied on the ship.");
        applied = 1;
    }
    else
    {
        config_apply[i].state = SMR_CONFIG_FAILED;
        snprintf(config_apply[i].message, sizeof config_apply[i].message,
            "Saved, but could not apply: %s Existing runtime values are unchanged.", detail);
    }
    HF_API(mod)->log(mod, "%s: %s", config_names[i], config_apply[i].message);
    return applied;
}

#include "host_config.c"

static void ApplyPendingConfigs(HfMod* mod)
{
    AcquireSRWLockShared(&shop_lock);
    int pending = 0;
    for (size_t i = 0; i < CONFIG_COUNT; ++i) pending |= config_apply[i].state == SMR_CONFIG_PENDING;
    ReleaseSRWLockShared(&shop_lock);
    UpdateHostConfig(mod);
    if (!pending && !session_pending) return;

    /* Renderers retain pointers into the catalogues for a whole frame. Lock them before shop state. */
    AcquireSRWLockExclusive(&config_lock);
    AcquireSRWLockExclusive(&shop_lock);
    for (size_t i = 0; i < CONFIG_COUNT; ++i)
    {
        int saved = config_apply[i].state == SMR_CONFIG_PENDING;
        unsigned bit = 1u << i;
        int overridden = (session_pending & bit) != 0;
        if (!saved && !overridden) continue;
        const char* wait = NULL;
        if (shop_failed)
        {
            if (saved)
            {
                config_apply[i].state = SMR_CONFIG_FAILED;
                snprintf(config_apply[i].message, sizeof config_apply[i].message,
                    "Saved, but the shop is disabled. Restart the game to apply changes.");
                HF_API(mod)->log(mod, "%s: %s", config_names[i], config_apply[i].message);
            }
            if (overridden)
                HF_API(mod)->log(mod, "%s: Session overrides refused because the shop is disabled.", config_names[i]);
            session_pending &= ~bit;
            continue;
        }
        if (SmrUsingHostConfig())
            wait = "Saved. Your settings apply after the host stops sharing or you leave the lobby.";
        else if (!ContentCatalogueReady())
            wait = "Saved. Waiting for the mod content catalogue.";
        else if (HF_API(mod)->game_state(mod) != HF_STATE_SHIP)
            wait = "Saved. Waiting until you return to the ship.";
        else if (TransactionInProgress() || (overridden && CheckoutGate() != CHECKOUT_IDLE))
            wait = "Saved. Waiting for the current transaction or departure to finish.";
        else if (ConfigPurchaseHeld(i))
            wait = "Saved. Waiting for purchased upgrades to be consumed and for you to return to the ship.";
        if (wait)
        {
            if (saved) snprintf(config_apply[i].message, sizeof config_apply[i].message, "%s", wait);
            continue;
        }
        int reloaded = saved && ApplySavedConfig(i, mod);
        if (reloaded || overridden) ApplySessionValues(i);
        if (overridden)
        {
            session_pending &= ~bit;
            HF_API(mod)->log(mod, "%s: Applied session overrides on the ship.", config_names[i]);
        }
    }
    ReleaseSRWLockExclusive(&shop_lock);
    ReleaseSRWLockExclusive(&config_lock);
}
