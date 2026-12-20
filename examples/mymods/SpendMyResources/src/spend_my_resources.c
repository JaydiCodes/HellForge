#include "shop/shop_internal.h"

/* Private implementation units share one translation unit to preserve the standalone mod's build interface.
 * Compile this entry point, not the included implementation files separately. */
#include "gameplay/game_inventory.c"
#include "currency/wallet_runtime.c"
#include "compat/mods.c"
#include "compat/briefing_layout.c"
#include "compat/player_layout.c"
#include "gameplay/loadout.c"
#include "gameplay/kill_rewards.c"
#include "gameplay/extra_slot.c"
#include "gameplay/picker_catalogue.c"
#include "gameplay/picker_tint.c"
#include "gameplay/destroyer.c"
#include "gameplay/helldiver.c"
#include "gameplay/equipment.c"
#include "gameplay/railcannon.c"
#include "gameplay/eagle.c"
#include "gameplay/gatling.c"
#include "gameplay/stratagems.c"
#include "shop/ready_gate.c"
#include "gameplay/missions.c"
#include "currency/exchange.c"
#include "shop/purchases.c"
#include "config/live_config.c"
#include "public_api.c"
#include "shop/shop.c"

static void ContentReady(HfMod* mod, HfEvent event, void* user)
{
    if (ContentCatalogueReady()) return;
    const HfApi* api = HF_API(mod);
    for (size_t i = 0; i < PRICE_COUNT; ++i) loadout_price_keys[i] = kLoadoutPrices[i].name;
    loadout_price_count = PRICE_COUNT;
    modded_enemy_count = 0;
    const char* enemy_names[ENEMY_COUNT];
    for (size_t i = 0; i < ENEMY_COUNT; ++i) enemy_names[i] = kEnemies[i].name;
    char detail[256] = {};
    if (!SmrLoadModdedContent(mod, kLoadoutPrices, loadout_price_keys, &loadout_price_count,
            declared_prices, modded_enemies, &modded_enemy_count, declared_rewards, enemy_names, ENEMY_COUNT,
            detail, sizeof detail))
        api->log(mod, "Cannot load modded content: %s Modded content is disabled.", detail);
    else
        api->log(mod, "%s", detail);

    const SmrConfigInput input = ConfigCapture(CONFIG_KILLS);
    kill_rewards_ready = InitKillRewards(mod, &input);
    InterlockedExchange(&content_ready, 1);
}

int SmrInit(const HfApi* api, HfMod* mod)
{
    if (api->version < 16 || strcmp(api->build_id(), "25480438") != 0 ||
        api->size < offsetof(HfApi, global) + sizeof api->global || !api->code_matches || !api->global ||
        !api->on_game_thread || !api->read || !api->module_base || !api->logs_folder)
    {
        api->log(mod, "Resource shop requires SDK 16 and game build 25480438");
        return 1;
    }
    logs_folder = api->logs_folder(mod);
    if (!logs_folder || !logs_folder[0])
    {
        api->log(mod, "Cannot find the session logs folder.");
        return 1;
    }
    char detail[256];
    SmrEnsureConfigFiles(mod);
    const char* names[PRICE_COUNT];
    unsigned prices[PRICE_COUNT];
    for (size_t i = 0; i < PRICE_COUNT; ++i) names[i] = kLoadoutPrices[i].name;
    const SmrConfigInput prices_input = ConfigCapture(CONFIG_PRICES);
    if (!SmrLoadPrices(names, prices, PRICE_COUNT, detail, sizeof detail, &prices_input))
    {
        api->log(mod, "Cannot load prices.json: %s Shop not enabled.", detail);
        if (SmrConfigAttention()[0])
        {
            StopShop(mod, SMR_TEXT_CONFIG_RECOVERY_SHOP_DISABLED);
            return 0;
        }
        return 1;
    }
    for (size_t i = 0; i < PRICE_COUNT; ++i) kLoadoutPrices[i].requisition = prices[i];
    api->log(mod, "Loaded prices.json (%u built-in items).", (unsigned)PRICE_COUNT);
    const SmrConfigInput exchange_input = ConfigCapture(CONFIG_EXCHANGE);
    if (!SmrLoadExchangeRates(exchange_points, detail, sizeof detail, &exchange_input))
        api->log(mod, "Cannot load exchange-rates.json: %s Using default exchange rates.", detail);
    else
        api->log(mod, "Loaded exchange-rates.json.");
    const SmrConfigInput mission_input = ConfigCapture(CONFIG_MISSION);
    if (!SmrLoadMissionRewards(&mission_time_rate, detail, sizeof detail, &mission_input))
    {
        mission_time_rate = 0;
        api->log(mod, "Cannot load mission-rewards.json: %s Mission time bonus disabled.", detail);
    }
    else
        api->log(mod, "Loaded mission-rewards.json.");
    detail[0] = '\0';
    const SmrConfigInput destroyer_input = ConfigCapture(CONFIG_DESTROYER);
    if (!SmrLoadUpgradeConfig(upgrade_tuning, detail, sizeof detail, &destroyer_input))
        api->log(mod, "Cannot load destroyer-upgrades.json: %s Destroyer upgrades disabled.", detail);
    else
        api->log(mod, "Loaded destroyer-upgrades.json.%s%s", detail[0] ? " " : "", detail);
    detail[0] = '\0';
    const SmrConfigInput helldiver_input = ConfigCapture(CONFIG_HELLDIVER);
    helldiver_config_loaded = SmrLoadHelldiverConfig(helldiver_tuning, detail, sizeof detail, &helldiver_input);
    if (!helldiver_config_loaded)
        api->log(mod, "Cannot load helldiver-upgrades.json: %s Helldiver upgrades disabled.", detail);
    else
        api->log(mod, "Loaded helldiver-upgrades.json.%s%s", detail[0] ? " " : "", detail);
    const SmrConfigInput equipment_input = ConfigCapture(CONFIG_EQUIPMENT);
    equipment_config_loaded = LoadEquipment(detail, sizeof detail, &equipment_input);
    if (!equipment_config_loaded)
        api->log(mod, "Cannot load equipment-upgrades.json: %s Equipment upgrades disabled.", detail);
    else
        api->log(mod, "Loaded equipment-upgrades.json.");
    const SmrConfigInput stratagem_input = ConfigCapture(CONFIG_STRATAGEM);
    stratagem_config_loaded = SmrLoadStratagemConfig(&stratagem_tuning, detail, sizeof detail, &stratagem_input);
    if (!stratagem_config_loaded)
        api->log(mod, "Cannot load stratagem-upgrades.json: %s Stratagem upgrades disabled.", detail);
    else
        api->log(mod, "Loaded stratagem-upgrades.json.");
    if (hf_on_entities_ready(mod, ContentReady, NULL) ||
        hf_on_spawn(mod, EnemySpawned, NULL, 0) || hf_on_kill(mod, EnemyKilled, NULL, 0) ||
        hf_on_state(mod, UpgradeStateChanged, NULL, 0) ||
        (helldiver_config_loaded &&
            (hf_on_damage_pre(mod, HelldiverDamagePre, NULL, 0) || hf_on_weapon(mod, HelldiverWeapon, NULL, 0))) ||
        hf_on_mission_start(mod, MissionStart, NULL, 0) ||
        hf_on_mission_end(mod, MissionEnd, NULL, 0) ||
        hf_on_player_spawn(mod, PlayerSpawn, NULL, 0) ||
        hf_on_game_thread(mod, ShopTick, NULL))
        return 1;
    InitRailcannon(mod);
    InitEagles(mod);
    InitGatling(mod);
    InitEagleUses(mod);
    AcquireSRWLockExclusive(&shop_lock);
    config_runtime_ready = 1;
    ReleaseSRWLockExclusive(&shop_lock);
    return 0;
}
