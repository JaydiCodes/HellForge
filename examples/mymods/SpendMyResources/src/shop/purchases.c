int SmrTakeCheckoutRequest(void)
{
    return InterlockedCompareExchange(&checkout_gate, CHECKOUT_OPEN, CHECKOUT_REQUESTED) == CHECKOUT_REQUESTED;
}

static void ClearUpgradeSelection(void)
{
    upgrade_selected = SMR_UPGRADE_NONE;
    memset(helldiver_selected, 0, sizeof helldiver_selected);
    memset(equipment_selected, 0, sizeof equipment_selected);
    memset(&stratagem_selected, 0, sizeof stratagem_selected);
    if (upgrade_purchased != SMR_UPGRADE_EXTRA_SLOT) SetExtraSelection(NULL);
}

void SmrFinishCheckout(int ready)
{
    if (ready) InterlockedCompareExchange(&checkout_gate, CHECKOUT_RESUME, CHECKOUT_CONFIRMED);
    else
    {
        AcquireSRWLockExclusive(&shop_lock);
        ClearUpgradeSelection();
        InterlockedExchange(&checkout_gate, CHECKOUT_IDLE);
        ReleaseSRWLockExclusive(&shop_lock);
    }
}

int SmrCheckoutComplete(void) { return CheckoutGate() == CHECKOUT_CONFIRMED; }

static int UpgradeAffordable(const unsigned price[CURRENCY_COUNT], const unsigned balance[CURRENCY_COUNT])
{
    for (size_t i = COMMON_SAMPLES; i < CURRENCY_COUNT; ++i)
        if (balance[i] < price[i]) return 0;
    return 1;
}

static void AddUpgradePrice(unsigned total[CURRENCY_COUNT], const unsigned add[CURRENCY_COUNT])
{
    for (size_t i = 0; i < CURRENCY_COUNT; ++i)
        total[i] = total[i] > UINT32_MAX - add[i] ? UINT32_MAX : total[i] + add[i];
}

static int CheckoutUpgradePrice(SmrUpgrade upgrade, const SmrHelldiverPerk perks[SMR_TIER_COUNT],
    const unsigned equipment[SMR_MAX_EQUIPMENT_GROUPS], const StratagemPicks* stratagems, unsigned price[CURRENCY_COUNT])
{
    unsigned helldiver[CURRENCY_COUNT];
    int destroyer = UpgradePrice(upgrade, price), any = HelldiverPrice(perks, helldiver);
    AddUpgradePrice(price, helldiver);
    for (size_t i = 0; i < equipment_group_count; ++i)
        if (equipment[i])
        {
            AddUpgradePrice(price, equipment_groups[i].choices[equipment[i] - 1].price);
            any = 1;
        }
    for (size_t i = 0; i < STRATAGEM_UPGRADE_COUNT; ++i)
        for (size_t tier = 0; tier < SMR_TIER_COUNT; ++tier)
            if (stratagems->rows[i][tier])
            {
                unsigned option_price[CURRENCY_COUNT];
                for (size_t c = 0; c < CURRENCY_COUNT; ++c)
                    option_price[c] = SmrStratagemPrice(&stratagem_tuning, i, tier, stratagems->rows[i][tier], c);
                AddUpgradePrice(price, option_price);
                any = 1;
            }
    return destroyer || any;
}

static int CheckoutPending(void)
{
    return charge.state != CHARGE_IDLE || exchange.pending || wallet_adjusting || SmrCheckoutComplete();
}

int SmrClearUpgradeSelection(HfMod* mod)
{
    int on_ship = HF_API(mod)->game_state(mod) == HF_STATE_SHIP;
    AcquireSRWLockExclusive(&shop_lock);
    int allowed = on_ship && TierSelectionOpen() && !wallet_adjusting;
    if (allowed) ClearUpgradeSelection();
    ReleaseSRWLockExclusive(&shop_lock);
    if (!allowed) ShopMessage(mod, SMR_TEXT_UPGRADE_CLEAR_UNAVAILABLE);
    return allowed;
}

static SmrCheckoutAction CheckoutAction(unsigned gear_cost, int upgrade, const unsigned price[CURRENCY_COUNT], int pending)
{
    if (!checkout_valid || pending) return SMR_CHECKOUT_BLOCKED;
    uint64_t requisition = SmrRequisitionDue(gear_cost, price);
    if (!requisition && !upgrade) return SMR_CHECKOUT_CONTINUE;
    if (shop_failed || (requisition && (!inventory_ready || wallet < requisition)) ||
        (upgrade && (!upgrade_funds_ready || !UpgradeAffordable(price, currency_amount))))
        return SMR_CHECKOUT_BLOCKED;
    return SMR_CHECKOUT_PURCHASE;
}

static const SmrExtraChoice* SavedExtra(const SmrSavedUpgrades* saved)
{
    const SmrExtraChoice* found = NULL;
    for (size_t i = 0; i < extra_option_count; ++i)
    {
        const SmrExtraChoice* choice = &extra_options[i];
        int match = saved->extra <= SMR_VANILLA_STRATAGEM_MAX ? choice->type == saved->extra :
            choice->type > SMR_VANILLA_STRATAGEM_MAX && saved->extra_stable &&
                choice->stable_id == saved->extra_stable;
        if (!match) continue;
        if (found) return NULL;
        found = choice;
    }
    return found;
}

int SmrApplyUpgradeLoadout(HfMod* mod, const SmrSavedUpgrades* saved, unsigned* skipped)
{
    if (!saved || !skipped || saved->equipment_count > SMR_MAX_EQUIPMENT_GROUPS ||
        saved->stratagem_count > SMR_MAX_STRATAGEM_UPGRADE_ROWS * SMR_TIER_COUNT ||
        (saved->equipment_count && !saved->equipment) || (saved->stratagem_count && !saved->stratagems))
        return 0;
    *skipped = 0;
    int on_ship = HF_API(mod)->game_state(mod) == HF_STATE_SHIP;
    AcquireSRWLockExclusive(&shop_lock);
    if (!on_ship || !checkout_valid || shop_failed || !TierSelectionOpen())
    {
        ReleaseSRWLockExclusive(&shop_lock);
        return 0;
    }

    ClearUpgradeSelection();

    if (saved->destroyer)
    {
        const SmrExtraChoice* extra = saved->destroyer == SMR_UPGRADE_EXTRA_SLOT ? SavedExtra(saved) : NULL;
        if (upgrade_purchased)
        {
            if (upgrade_purchased != saved->destroyer ||
                (saved->destroyer == SMR_UPGRADE_EXTRA_SLOT &&
                    (saved->extra <= SMR_VANILLA_STRATAGEM_MAX ? extra_pick != saved->extra :
                        !saved->extra_stable || extra_pick_stable != saved->extra_stable)))
                ++*skipped;
        }
        else if (!SmrGetUpgradeTuning(saved->destroyer) ||
            (saved->destroyer == SMR_UPGRADE_EXTRA_SLOT && !extra))
            ++*skipped;
        else
        {
            upgrade_selected = saved->destroyer;
            SetExtraSelection(extra);
        }
    }
    for (int tier = 0; tier < SMR_TIER_COUNT; ++tier)
    {
        const SmrHelldiverPerk perk = saved->helldiver[tier];
        if (!perk) continue;
        if (helldiver_purchased[tier])
        {
            if (helldiver_purchased[tier] != perk) ++*skipped;
        }
        else if (!SmrGetHelldiverTuning(perk) || SmrPerkTier(perk) != tier)
            ++*skipped;
        else helldiver_selected[tier] = perk;
    }
    for (size_t p = 0; p < saved->equipment_count; ++p)
    {
        const SmrSavedEquipmentPick* pick = &saved->equipment[p];
        if (!ContainsPick(checkout_items, SMR_WEAPON_UPGRADE_SLOTS, pick->item)) continue;
        size_t group = 0, choice = 0;
        for (; equipment_config_loaded && group < equipment_group_count; ++group)
            if (equipment_groups[group].item == pick->item && equipment_groups[group].tier_id == pick->tier)
            {
                for (; pick->choice && choice < equipment_groups[group].count; ++choice)
                    if (!strcmp(equipment_groups[group].choices[choice].key, pick->choice)) break;
                break;
            }
        if (group == equipment_group_count || !equipment_config_loaded ||
            choice == equipment_groups[group].count || !pick->choice)
            ++*skipped;
        else if (equipment_purchased[group])
        {
            if (equipment_purchased[group] != choice + 1) ++*skipped;
        }
        else equipment_selected[group] = (unsigned)choice + 1;
    }
    const SmrItemSet equipped = WithExtraStratagem(checkout_stratagems);
    for (size_t p = 0; p < saved->stratagem_count; ++p)
    {
        const SmrSavedStratagemPick* pick = &saved->stratagems[p];
        if (pick->type >= SMR_MAX_RESTRICTED_ITEMS)
        {
            ++*skipped;
            continue;
        }
        if (!SmrItemSetHas(&equipped, pick->type)) continue;
        size_t row = 0;
        for (; row < STRATAGEM_UPGRADE_COUNT; ++row)
            if (kStratagemUpgrades[row].type == pick->type) break;
        if (!stratagem_config_loaded || row == STRATAGEM_UPGRADE_COUNT || (unsigned)pick->tier >= SMR_TIER_COUNT ||
            !kStratagemUpgrades[row].first[pick->tier] ||
            pick->effect < kStratagemUpgrades[row].first[pick->tier] ||
            pick->effect > kStratagemUpgrades[row].last[pick->tier])
            ++*skipped;
        else if (stratagem_purchased.rows[row][pick->tier])
        {
            if (stratagem_purchased.rows[row][pick->tier] != pick->effect) ++*skipped;
        }
        else if ((pick->effect == SMR_STRAT_RAILCANNON_REPEAT && !railcannon_checkout_available) ||
            (pick->effect == SMR_STRAT_GATLING_CHAFF && !gatling_chaff_checkout_available) ||
            (pick->effect == SMR_STRAT_EAGLE_REPEAT && !SmrItemSetHas(&eagle_checkout_available, pick->type)))
            ++*skipped;
        else stratagem_selected.rows[row][pick->tier] = pick->effect;
    }
    ReleaseSRWLockExclusive(&shop_lock);
    return 1;
}

SmrCheckoutAction SmrCheckout(unsigned* gear_cost, unsigned upgrade_price[CURRENCY_COUNT], int* pending)
{
    AcquireSRWLockShared(&shop_lock);
    SmrItemSet selected = WithExtraAccess(checkout_equipped);
    UnpaidItems(&selected, gear_cost);
    int upgrade = CheckoutUpgradePrice(upgrade_selected, helldiver_selected, equipment_selected,
        &stratagem_selected, upgrade_price);
    *pending = CheckoutPending();
    SmrCheckoutAction action = CheckoutAction(*gear_cost, upgrade, upgrade_price, *pending);
    ReleaseSRWLockShared(&shop_lock);
    return action;
}

int SmrConfirmCheckout(HfMod* mod, SmrCheckoutAction action)
{
    if (HF_API(mod)->game_state(mod) != HF_STATE_SHIP)
    {
        ShopMessage(mod, SMR_TEXT_CHECKOUT_LEFT_SHIP);
        return 0;
    }
    AcquireSRWLockExclusive(&shop_lock);
    unsigned gear_cost, upgrade_price[CURRENCY_COUNT];
    SmrItemSet selected = WithExtraAccess(checkout_equipped);
    SmrItemSet unpaid = UnpaidItems(&selected, &gear_cost);
    int upgrade = CheckoutUpgradePrice(upgrade_selected, helldiver_selected, equipment_selected,
        &stratagem_selected, upgrade_price);
    if (CheckoutGate() != CHECKOUT_OPEN || action == SMR_CHECKOUT_BLOCKED ||
        action != CheckoutAction(gear_cost, upgrade, upgrade_price, CheckoutPending()))
    {
        ReleaseSRWLockExclusive(&shop_lock);
        ShopMessage(mod, SMR_TEXT_CHECKOUT_UNAVAILABLE);
        return 0;
    }
    if (action == SMR_CHECKOUT_CONTINUE)
    {
        ready_selection = selected;
        memcpy(ready_items, checkout_items, sizeof ready_items);
        ready_stratagems = (SmrItemSet){0};
        InterlockedExchange(&checkout_gate, CHECKOUT_CONFIRMED);
        ReleaseSRWLockExclusive(&shop_lock);
        return 1;
    }
    charge.mask = unpaid;
    charge.gear_cost = gear_cost;
    memcpy(charge.upgrade_price, upgrade_price, sizeof upgrade_price);
    charge.upgrade = SmrGetUpgradeTuning(upgrade_selected) ? upgrade_selected : SMR_UPGRADE_NONE;
    for (int tier = 0; tier < SMR_TIER_COUNT; ++tier)
        charge.helldiver[tier] = SmrGetHelldiverTuning(helldiver_selected[tier]) ? helldiver_selected[tier] : SMR_PERK_NONE;
    charge.extra = charge.upgrade == SMR_UPGRADE_EXTRA_SLOT ? extra_pick : 0;
    memcpy(charge.equipment, equipment_selected, sizeof charge.equipment);
    charge.stratagems = stratagem_selected;
    charge.state = CHARGE_QUEUED;
    ReleaseSRWLockExclusive(&shop_lock);
    ShopMessage(mod, SMR_TEXT_PURCHASE_PROCESSING);
    return 1;
}

static int DeductRuntime(const HfApi* api, uintptr_t manager, uint32_t id, unsigned cost, unsigned before, unsigned* after)
{
    inventory_remove(manager, id, cost);
    return ItemRecord(api, manager, id, after) && *after == before - cost;
}

static int UpgradeFunded(const HfApi* api, uintptr_t manager, const unsigned price[CURRENCY_COUNT],
    unsigned before[CURRENCY_COUNT])
{
    for (size_t i = COMMON_SAMPLES; i < CURRENCY_COUNT; ++i)
        if (price[i] && (!ItemRecord(api, manager, kCurrencies[i].id, &before[i]) || before[i] < price[i]))
            return 0;
    return 1;
}

static void ProcessPurchase(HfMod* mod, uintptr_t manager, int balance_ready, unsigned balance, int state)
{
    if (state != CHARGE_QUEUED) return;
    const BriefingLayout* layout = FindBriefingLayout(mod, game_base);
    SmrItemSet equipped = {0}, equipped_stratagems = {0};
    unsigned gear_cost, upgrade_price[CURRENCY_COUNT], expected[CURRENCY_COUNT];
    uint32_t items[SMR_EQUIPMENT_SLOTS];
    int readable = ReadEquippedItems(mod, &equipped, items, &equipped_stratagems);
    AcquireSRWLockShared(&shop_lock);
    SmrItemSet selected = WithExtraAccess(equipped);
    const SmrItemSet selected_stratagems = WithExtraStratagem(equipped_stratagems);
    SmrItemSet unpaid = UnpaidItems(&selected, &gear_cost), mask = charge.mask;
    int active = CheckoutGate() == CHECKOUT_OPEN;
    unsigned quoted_gear_cost = charge.gear_cost;
    memcpy(upgrade_price, charge.upgrade_price, sizeof upgrade_price);
    SmrUpgrade upgrade = charge.upgrade;
    uint32_t extra = CheckoutExtraPick();
    uint32_t extra_stable = extra_pick_stable;
    SmrHelldiverPerk helldiver[SMR_TIER_COUNT];
    memcpy(helldiver, charge.helldiver, sizeof helldiver);
    unsigned equipment[SMR_MAX_EQUIPMENT_GROUPS];
    memcpy(equipment, charge.equipment, sizeof equipment);
    StratagemPicks stratagems = charge.stratagems;
    const SmrItemSet stratagem_types = StratagemPurchaseTypes(&stratagems);
    const int uses_purchased_extra = upgrade_purchased == SMR_UPGRADE_EXTRA_SLOT && extra &&
        extra <= SMR_VANILLA_STRATAGEM_MAX && SmrItemSetHas(&stratagem_types, extra) &&
        !SmrItemSetHas(&equipped_stratagems, extra);
    int upgrades = CheckoutUpgradePrice(upgrade, helldiver, equipment, &stratagems, expected);
    int upgrade_valid = (!upgrade || (upgrade_selected == upgrade && !upgrade_purchased &&
            (upgrade != SMR_UPGRADE_EXTRA_SLOT || charge.extra == extra))) &&
        !memcmp(expected, upgrade_price, sizeof expected);
    for (size_t i = 0; i < equipment_group_count; ++i)
        if (equipment[i] && (equipment_selected[i] != equipment[i] || equipment_purchased[i])) upgrade_valid = 0;
    for (int tier = 0; tier < SMR_TIER_COUNT; ++tier)
        if (helldiver[tier] && (helldiver_selected[tier] != helldiver[tier] || helldiver_purchased[tier]))
            upgrade_valid = 0;
    for (size_t i = 0; i < STRATAGEM_UPGRADE_COUNT; ++i)
        for (size_t tier = 0; tier < SMR_TIER_COUNT; ++tier)
            if (stratagems.rows[i][tier] && (stratagems.rows[i][tier] != stratagem_selected.rows[i][tier] ||
                stratagem_purchased.rows[i][tier])) upgrade_valid = 0;
    ReleaseSRWLockShared(&shop_lock);
    const HfApi* api = HF_API(mod);
    uint64_t requisition = SmrRequisitionDue(gear_cost, upgrade_price);
    unsigned before[CURRENCY_COUNT] = {0};
    if (!active || api->game_state(mod) != HF_STATE_SHIP || !manager || !readable ||
        !SmrItemSetEqual(&unpaid, &mask) ||
        gear_cost != quoted_gear_cost || (requisition && (!balance_ready || balance < requisition)) ||
        (upgrades && (!upgrade_valid || !UpgradeFunded(api, manager, upgrade_price, before) ||
            ((upgrade || uses_purchased_extra) && !CanApplyUpgrade(mod,
                uses_purchased_extra ? SMR_UPGRADE_EXTRA_SLOT : upgrade, extra, extra_stable)) ||
            !CanApplyHelldiver(mod, helldiver) || !CanApplyEquipment(mod, items, equipment) ||
            !CanApplyStratagems(mod, &selected_stratagems, &stratagems))))
    {
        AcquireSRWLockExclusive(&shop_lock);
        charge.state = CHARGE_IDLE;
        ReleaseSRWLockExclusive(&shop_lock);
        ShopMessage(mod, SMR_TEXT_PURCHASE_CANCELLED);
        return;
    }
    const int equipment_assets = EquipmentAssets(mod, equipment);
    if (equipment_assets == HF_PACKAGE_LOADING)
    {
        ShopMessage(mod, SMR_TEXT_PURCHASE_WAITING_FOR_ASSETS);
        return;
    }
    if (equipment_assets != HF_PACKAGE_RESIDENT)
    {
        AcquireSRWLockExclusive(&shop_lock);
        charge.state = CHARGE_IDLE;
        ReleaseSRWLockExclusive(&shop_lock);
        ShopMessage(mod, SMR_TEXT_PURCHASE_ASSETS_UNAVAILABLE);
        return;
    }
    const BriefingLayout* current_layout = FindBriefingLayout(mod, game_base);
    if (current_layout != layout)
    {
        if (!current_layout) PauseReadyLayout(mod);
        else
        {
            AcquireSRWLockExclusive(&shop_lock);
            charge.state = CHARGE_IDLE;
            ReleaseSRWLockExclusive(&shop_lock);
            ShopMessage(mod, SMR_TEXT_PURCHASE_CANCELLED);
        }
        return;
    }
    unsigned after = balance, upgrade_after[CURRENCY_COUNT];
    memcpy(upgrade_after, before, sizeof before);
    char detail[128] = SMR_TEXT_WALLET_SAVED, message[192];
    unsigned req_cost = (unsigned)requisition;
    int paid = 0, deducted = !req_cost || DeductRuntime(api, manager, REQUISITION, req_cost, balance, &after);
    for (size_t i = COMMON_SAMPLES; i < CURRENCY_COUNT && deducted; ++i)
        if (upgrade_price[i])
            deducted = DeductRuntime(api, manager, kCurrencies[i].id, upgrade_price[i], before[i], &upgrade_after[i]);
    if (!deducted)
        snprintf(detail, sizeof detail, SMR_TEXT_DEDUCTION_UNVERIFIED);
    else
        paid = SaveTransaction(api, manager, detail, sizeof detail);
    if (paid)
    {
        AcquireSRWLockExclusive(&shop_lock);
        wallet = currency_amount[REQUISITION_SLIPS] = after;
        for (size_t i = 0; i < loadout_price_count; ++i)
            if (SmrItemSetHas(&mask, i)) access[i] = 1;
        if (upgrade)
        {
            upgrade_purchased = upgrade;
            upgrade_selected = SMR_UPGRADE_NONE;
        }
        for (int tier = 0; tier < SMR_TIER_COUNT; ++tier)
            if (helldiver[tier])
            {
                helldiver_purchased[tier] = helldiver[tier];
                helldiver_selected[tier] = SMR_PERK_NONE;
            }
        for (size_t i = 0; i < equipment_group_count; ++i)
            if (equipment[i])
            {
                equipment_purchased[i] = equipment[i];
                equipment_selected[i] = 0;
            }
        for (size_t i = 0; i < STRATAGEM_UPGRADE_COUNT; ++i)
            for (size_t tier = 0; tier < SMR_TIER_COUNT; ++tier)
                if (stratagems.rows[i][tier])
                {
                    stratagem_purchased.rows[i][tier] = stratagems.rows[i][tier];
                    stratagem_selected.rows[i][tier] = SMR_STRAT_NONE;
                }
        for (size_t i = COMMON_SAMPLES; i < CURRENCY_COUNT && upgrades; ++i)
            if (upgrade_price[i]) currency_amount[i] = upgrade_after[i];
        charge.state = CHARGE_IDLE;
        ready_selection = selected;
        memcpy(ready_items, items, sizeof ready_items);
        ready_stratagems = stratagem_types;
        InterlockedCompareExchange(&checkout_gate, CHECKOUT_CONFIRMED, CHECKOUT_OPEN);
        ReleaseSRWLockExclusive(&shop_lock);
        api->log(mod, "Purchased loadout: %u Req, %u Forge Credits, %u Common, %u Rare and %u Super samples, "
            "access masks 0x%llX/0x%llX/0x%llX/0x%llX, Destroyer upgrade %d, Helldiver upgrades %d/%d/%d. %s", req_cost,
            upgrade_price[FORGE_CREDITS], upgrade_price[COMMON_SAMPLES], upgrade_price[RARE_SAMPLES],
            upgrade_price[SUPER_SAMPLES], (unsigned long long)mask.words[0],
            (unsigned long long)mask.words[1], (unsigned long long)mask.words[2],
            (unsigned long long)mask.words[3], upgrade, helldiver[SMR_TIER_PLUS],
            helldiver[SMR_TIER_ELITE], helldiver[SMR_TIER_SUPER], detail);
        ShopMessage(mod, SMR_TEXT_PURCHASE_SUCCEEDED);
        return;
    }
    snprintf(message, sizeof message, SMR_TEXT_PURCHASE_STOPPED, detail);
    StopShop(mod, message);
}
