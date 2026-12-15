#pragma once
#include "../text/notices.h"
#include "shop.h"
#include "../access/access_items.h"
#include "../currency/currency_ledger.h"
#include <windows.h>
#include <stdio.h>
#include <string.h>

enum { DELIVERY_EAGLE = 0, DELIVERY_ORBITAL = 1, DELIVERY_MISSION = 4, DELIVERY_BARRAGE = 5, DELIVERY_REARM = 7 };
enum { HUD_MISSION = 1, HUD_SUPPORT = 2, HUD_DEFENSIVE = 3, HUD_SPECIAL = 4 };

static unsigned char access[SMR_MAX_RESTRICTED_ITEMS];
static unsigned char deployed_access[SMR_MAX_RESTRICTED_ITEMS];
static unsigned wallet;
static int inventory_ready;
static int shop_failed;
static size_t loadout_price_count = PRICE_COUNT;
static const char* loadout_price_keys[SMR_MAX_RESTRICTED_ITEMS];
static unsigned declared_prices[SMR_MAX_RESTRICTED_ITEMS];
static SmrModdedEnemy modded_enemies[SMR_MAX_MODDED_ENEMIES];
static size_t modded_enemy_count;
static unsigned declared_rewards[SMR_MAX_MODDED_ENEMIES];
static char shop_message[192] = SMR_TEXT_WAITING_FOR_INVENTORY;
static SRWLOCK shop_lock = SRWLOCK_INIT;
static SRWLOCK config_lock = SRWLOCK_INIT;
static int config_runtime_ready;
static volatile LONG content_ready;
static int ContentCatalogueReady(void) { return InterlockedCompareExchange(&content_ready, 0, 0) != 0; }
static const char* logs_folder;
static SmrItemSet checkout_equipped, ready_selection, checkout_stratagems, ready_stratagems;
static uint32_t checkout_items[SMR_EQUIPMENT_SLOTS], ready_items[SMR_EQUIPMENT_SLOTS];
static int checkout_valid;
enum { CHECKOUT_IDLE, CHECKOUT_REQUESTED, CHECKOUT_OPEN, CHECKOUT_CONFIRMED, CHECKOUT_RESUME };
static volatile LONG checkout_gate;
static LONG CheckoutGate(void) { return InterlockedCompareExchange(&checkout_gate, 0, 0); }
static SmrUpgrade upgrade_selected, upgrade_purchased;
static uint32_t extra_pick;
static SmrHelldiverPerk helldiver_selected[SMR_TIER_COUNT], helldiver_purchased[SMR_TIER_COUNT];
static SmrEquipmentCatalogue* equipment_catalogue;
static const SmrEquipmentGroup* equipment_groups;
static size_t equipment_group_count;
static unsigned equipment_selected[SMR_MAX_EQUIPMENT_GROUPS], equipment_purchased[SMR_MAX_EQUIPMENT_GROUPS];
typedef struct StratagemPicks {
    SmrStratagemEffect rows[SMR_MAX_STRATAGEM_UPGRADE_ROWS][SMR_TIER_COUNT];
} StratagemPicks;
static StratagemPicks stratagem_selected, stratagem_purchased;
static unsigned currency_amount[CURRENCY_COUNT], currency_cap[CURRENCY_COUNT];
static int exchange_ready, upgrade_funds_ready;
static struct {
    int pending;
    size_t from, to;
    unsigned batches;
} exchange;
static int wallet_adjusting;

enum { CHARGE_IDLE, CHARGE_QUEUED };
static struct {
    int state;
    SmrItemSet mask;
    unsigned gear_cost, upgrade_price[CURRENCY_COUNT];
    SmrUpgrade upgrade;
    uint32_t extra;
    SmrHelldiverPerk helldiver[SMR_TIER_COUNT];
    unsigned equipment[SMR_MAX_EQUIPMENT_GROUPS];
    StratagemPicks stratagems;
} charge;

static int TransactionInProgress(void)
{
    LONG gate = CheckoutGate();
    return charge.state != CHARGE_IDLE || exchange.pending || wallet_adjusting ||
        gate == CHECKOUT_CONFIRMED || gate == CHECKOUT_RESUME;
}

static int TierSelectionOpen(void)
{
    return CheckoutGate() == CHECKOUT_OPEN && charge.state == CHARGE_IDLE && !exchange.pending;
}

static void ShopMessage(HfMod* mod, const char* text);
static void StopShop(HfMod* mod, const char* text);
static void ApplyPendingConfigs(HfMod* mod);
