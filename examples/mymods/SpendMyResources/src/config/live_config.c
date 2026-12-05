enum {
    CONFIG_PRICES, CONFIG_EXCHANGE, CONFIG_DESTROYER, CONFIG_HELLDIVER, CONFIG_EQUIPMENT,
    CONFIG_MODDED, CONFIG_KILLS, CONFIG_COUNT
};
static const char* const config_names[CONFIG_COUNT] = {
    "prices.json", "exchange-rates.json", "destroyer-upgrades.json", "helldiver-upgrades.json",
    "equipment-upgrades.json", "modded-content.json", "kill-rewards.json"
};
static struct {
    SmrConfigApplyState state;
    char message[384];
} config_apply[CONFIG_COUNT];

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
    return 0;
}

static int ReloadValues(size_t file, char* detail, size_t size)
{
    const char* names[SMR_MAX_RESTRICTED_ITEMS + ENEMY_COUNT + SMR_MAX_MODDED_ENEMIES];
    unsigned values[SMR_MAX_RESTRICTED_ITEMS + ENEMY_COUNT + SMR_MAX_MODDED_ENEMIES];
    int prices = file == CONFIG_PRICES;
    size_t builtin = prices ? PRICE_COUNT : ENEMY_COUNT;
    size_t count = prices ? loadout_price_count : ENEMY_COUNT + modded_enemy_count;
    for (size_t i = 0; i < count; ++i)
    {
        names[i] = prices ? loadout_price_keys[i] :
            i < ENEMY_COUNT ? kEnemies[i].name : modded_enemies[i - ENEMY_COUNT].key;
        values[i] = prices ? kLoadoutPrices[i].requisition :
            i < ENEMY_COUNT ? enemy_value[i] : modded_enemies[i - ENEMY_COUNT].value;
    }
    if (!SmrLoadLiveValues(prices, names, values, count, builtin, detail, size)) return 0;
    for (size_t i = 0; i < count; ++i)
        if (prices) kLoadoutPrices[i].requisition = values[i];
        else if (i < ENEMY_COUNT) enemy_value[i] = values[i];
        else modded_enemies[i - ENEMY_COUNT].value = values[i];
    return 1;
}

static int ReloadConfig(size_t i, char* detail, size_t size)
{
    switch (i)
    {
    case CONFIG_PRICES:
    case CONFIG_KILLS:
        return ReloadValues(i, detail, size);
    case CONFIG_EXCHANGE:
        return SmrLoadExchangeRates(exchange_points, detail, size);
    case CONFIG_DESTROYER:
        return SmrLoadUpgradeConfig(upgrade_tuning, detail, size);
    case CONFIG_HELLDIVER:
        return SmrLoadHelldiverConfig(helldiver_tuning, detail, size);
    case CONFIG_EQUIPMENT:
        return SmrLoadEquipmentConfig(kEquipmentGroups, EQUIPMENT_GROUP_COUNT, detail, size);
    default:
        snprintf(detail, size, "This configuration requires a game restart.");
        return 0;
    }
}

static void ApplyPendingConfigs(HfMod* mod)
{
    AcquireSRWLockShared(&shop_lock);
    int pending = 0;
    for (size_t i = 0; i < CONFIG_COUNT; ++i) pending |= config_apply[i].state == SMR_CONFIG_PENDING;
    ReleaseSRWLockShared(&shop_lock);
    if (!pending) return;

    /* Renderers retain pointers into the catalogues for a whole frame. Lock them before shop state. */
    AcquireSRWLockExclusive(&config_lock);
    AcquireSRWLockExclusive(&shop_lock);
    for (size_t i = 0; i < CONFIG_COUNT; ++i)
    {
        if (config_apply[i].state != SMR_CONFIG_PENDING) continue;
        const char* wait = NULL;
        if (shop_failed)
        {
            config_apply[i].state = SMR_CONFIG_FAILED;
            snprintf(config_apply[i].message, sizeof config_apply[i].message,
                "Saved, but the shop is disabled. Restart the game to apply changes.");
            HF_API(mod)->log(mod, "%s: %s", config_names[i], config_apply[i].message);
            continue;
        }
        if (!content_ready)
            wait = "Saved. Waiting for the mod content catalogue.";
        else if (HF_API(mod)->game_state(mod) != HF_STATE_SHIP)
            wait = "Saved. Waiting until you return to the ship.";
        else if (charge.state != CHARGE_IDLE || exchange.pending ||
            CheckoutGate() == CHECKOUT_CONFIRMED || CheckoutGate() == CHECKOUT_RESUME)
            wait = "Saved. Waiting for the current transaction or departure to finish.";
        else if (ConfigPurchaseHeld(i))
            wait = "Saved. Waiting for purchased upgrades to be consumed and for you to return to the ship.";
        if (wait)
        {
            snprintf(config_apply[i].message, sizeof config_apply[i].message, "%s", wait);
            continue;
        }
        char detail[256] = "";
        if ((i == CONFIG_HELLDIVER && !helldiver_config_loaded) ||
            (i == CONFIG_KILLS && !kill_rewards_ready))
        {
            config_apply[i].state = SMR_CONFIG_RESTART;
            snprintf(config_apply[i].message, sizeof config_apply[i].message,
                "Saved. Restart the game to enable hooks unavailable at startup.");
        }
        else if (ReloadConfig(i, detail, sizeof detail))
        {
            if (i == CONFIG_EQUIPMENT) equipment_config_loaded = 1;
            config_apply[i].state = SMR_CONFIG_APPLIED;
            snprintf(config_apply[i].message, sizeof config_apply[i].message, "Saved and applied on the ship.");
        }
        else
        {
            config_apply[i].state = SMR_CONFIG_FAILED;
            snprintf(config_apply[i].message, sizeof config_apply[i].message,
                "Saved, but could not apply: %s Existing runtime values are unchanged.", detail);
        }
        HF_API(mod)->log(mod, "%s: %s", config_names[i], config_apply[i].message);
    }
    ReleaseSRWLockExclusive(&shop_lock);
    ReleaseSRWLockExclusive(&config_lock);
}
