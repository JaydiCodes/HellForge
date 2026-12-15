static int waiting_for_spawn, deployed_equipment_verified;

static unsigned TrackSelectedAccess(HfMod* mod, const uint32_t weapons[3], const uint32_t* stratagems, uint32_t count)
{
    unsigned total = 0;
    for (size_t i = 0; i < loadout_price_count; ++i)
    {
        if (!kLoadoutPrices[i].requisition) continue;
        int weapon = kLoadoutPrices[i].kind == PRICE_WEAPON;
        const uint32_t* picks = weapon ? weapons : stratagems;
        uint32_t pick_count = weapon ? 3 : count;
        for (uint32_t j = 0; j < pick_count; ++j)
        {
            if (picks[j] != kLoadoutPrices[i].id) continue;
            total += kLoadoutPrices[i].requisition;
            AcquireSRWLockExclusive(&shop_lock);
            int had_access = access[i];
            deployed_access[i] = access[i];
            ReleaseSRWLockExclusive(&shop_lock);
            HF_API(mod)->log(mod, "  %s selected: %u Requisition slips; %s",
                kLoadoutPrices[i].name, kLoadoutPrices[i].requisition,
                had_access ? "access active; consumed at mission end" : "NO PURCHASED ACCESS");
            break;
        }
    }
    return total;
}

static int LogLoadout(HfMod* mod, uintptr_t loadout, const char* when)
{
    const HfApi* api = HF_API(mod);
    uint32_t weapons[SMR_EQUIPMENT_SLOTS], count, stratagems[MAX_STRATAGEMS];
    if (!ReadStratagems(api, loadout, stratagems, &count) || !ReadWeapons(api, loadout, weapons))
        return 0;
    for (size_t i = 0; i < SMR_EQUIPMENT_SLOTS; ++i)
        if (!weapons[i])
            return 0;

    api->log(mod, "%s loadout: primary=0x%08X secondary=0x%08X throwable=0x%08X stratagem_slots=%u",
        when, weapons[0], weapons[1], weapons[2], count);
    for (uint32_t i = 0; i < count; ++i)
        api->log(mod, "  stratagem[%u] type=%u", i + 1, stratagems[i]);
    unsigned total = TrackSelectedAccess(mod, weapons, stratagems, count);
    api->log(mod, "  Total listed loadout price: %u Requisition slips (charged at purchase, not again at deployment)", total);
    ApplyUpgrade(mod, loadout, 0);
    ApplyHelldiver(mod, loadout);
    VerifyEquipment(mod, weapons);
    ApplyEquipment(mod, weapons, 0);
    deployed_equipment_verified = 1;
    ApplyStratagems(mod, loadout, stratagems, count, 0, 0);
    return 1;
}

static void RetainExtra(HfMod* mod, const char* message)
{
    extra_deployment.finished = 1;
    ShopMessage(mod, message);
}

static void ExtraSlotTick(HfMod* mod, float dt)
{
    if (extra_deployment.finished || upgraded_count) return;
    const HfApi* api = HF_API(mod);
    char name[sizeof extra_pick_name];
    AcquireSRWLockShared(&shop_lock);
    uint32_t type = upgrade_purchased == SMR_UPGRADE_EXTRA_SLOT ? extra_pick : 0;
    uint32_t stable = extra_pick_stable;
    memcpy(name, extra_pick_name, sizeof name);
    ReleaseSRWLockShared(&shop_lock);
    if (!type || api->game_state(mod) != HF_STATE_MISSION) return;
    if (dt > 0) extra_deployment.seconds += dt;
    if (extra_deployment.seconds < extra_deployment.next_check) return;
    if (extra_deployment.seconds >= 90)
    {
        RetainExtra(mod, SMR_TEXT_EXTRA_DEPLOYMENT_TIMED_OUT);
        return;
    }
    extra_deployment.next_check = extra_deployment.seconds + 0.25f;
    if (!extra_deployment.peer) extra_deployment.peer = LocalPeer(mod);
    ExtraContext context;
    if (!ReadExtraContext(mod, &context))
    {
        extra_deployment.loadout = 0;
        return;
    }
    /* The loadout can be rebuilt in the first deployment update. Wait for the same record on the next poll. */
    if (context.loadout != extra_deployment.loadout)
    {
        extra_deployment.loadout = context.loadout;
        return;
    }
    HfStratagemSettings row;
    uintptr_t at = EligibleExtra(api, Inventory(api), context.picks, context.count, type, &row);
    if (!at || !ExtraIdentityMatches(stable, &row))
    {
        RetainExtra(mod, SMR_TEXT_EXTRA_NO_LONGER_ELIGIBLE);
        return;
    }
    int assets = ExtraPackages(mod, at, &row);
    if (assets == HF_PACKAGE_LOADING) return;
    if (assets != HF_PACKAGE_RESIDENT)
    {
        RetainExtra(mod, SMR_TEXT_EXTRA_ASSETS_UNAVAILABLE);
        return;
    }
    UpgradeEdit edits[MAX_UPGRADE_EDITS];
    size_t count;
    uint32_t added;
    if (!PlanUpgrade(mod, context.loadout, SMR_UPGRADE_EXTRA_SLOT, type, edits, &count) ||
        !ApplyUpgradeEdits(mod, edits, count) || !(added = AppendExtra(mod, &context, &row)))
    {
        ResetUpgrade(mod, 1);
        RetainExtra(mod, SMR_TEXT_EXTRA_GRANT_UNVERIFIED);
        return;
    }
    extra_deployment.finished = 1;
    const uintptr_t granted_slot = context.loadout + STRATAGEM_SLOTS + (context.count + added - 1) * STRATAGEM_STRIDE;
    ApplyStratagems(mod, context.loadout, &type, 1, 0, granted_slot);
    const uint32_t nothing[3] = {0};
    TrackSelectedAccess(mod, nothing, &type, 1);
    api->log(mod, "Extra Stratagem Slot active: %s%s (mission entries %u -> %u).",
        name[0] ? name : SmrExtraName(type), added == 2 ? " with Eagle Rearm" : "", context.count, context.count + added);
}

static void UpgradeStateChanged(HfMod* mod, const HfStateEvent* event, void* user)
{
    /* The settings limit must be in place before deployment; starting counts are checked on the committed loadout. */
    if (event->to == HF_STATE_PREPARE_MISSION && event->from != HF_STATE_MISSION)
    {
        uintptr_t loadout = ReadLocalLoadout(mod);
        ApplyUpgrade(mod, loadout, 1);
        ApplyHelldiver(mod, loadout);
        uint32_t weapons[SMR_EQUIPMENT_SLOTS];
        if (ReadWeapons(HF_API(mod), loadout, weapons)) ApplyEquipment(mod, weapons, 1);
        uint32_t picks[MAX_STRATAGEMS], slots;
        if (ReadStratagems(HF_API(mod), loadout, picks, &slots)) ApplyStratagems(mod, loadout, picks, slots, 1, 0);
    }
    else if (event->from == HF_STATE_PREPARE_MISSION && event->to != HF_STATE_MISSION)
    {
        ResetUpgrade(mod, 0);
        FinishEquipment(mod, 0);
        FinishHelldiver(mod);
        FinishStratagems(mod, 0);
    }
}

static void MissionStart(HfMod* mod, const HfStateEvent* event, void* user)
{
    const HfApi* api = HF_API(mod);
    uintptr_t game = api->module_base("game.dll", NULL);
    waiting_for_spawn = deployed_equipment_verified = 0;
    memset(&extra_deployment, 0, sizeof extra_deployment);
    FinishKills(mod);
    ResetKills();
    SmrFinishCheckout(0);
    if (!game || !LayoutMatches(api, game))
    {
        api->log(mod, "Mission start: loadout not read; game layout does not match the reviewed build");
        return;
    }

    const HfLocalUser* local = hf_global_LocalUser(mod);
    uint64_t peer = 0;
    if (local && api->read((uintptr_t)local + offsetof(HfLocalUser, peer), &peer, sizeof peer) == 0 &&
        LogLoadout(mod, LocalLoadout(api, game, peer), "Mission start"))
        return;

    waiting_for_spawn = 1;
    api->log(mod, "Mission start: local loadout not ready; will retry on local deployment");
}

static void PlayerSpawn(HfMod* mod, const HfPlayerEvent* event, void* user)
{
    if (!event->local) return;
    if (!extra_deployment.peer) extra_deployment.peer = event->peer;
    if (!waiting_for_spawn) return;
    waiting_for_spawn = 0;
    const HfApi* api = HF_API(mod);
    uintptr_t game = api->module_base("game.dll", NULL);
    if (!game || !LogLoadout(mod, LocalLoadout(api, game, event->peer), "Local deployment"))
        api->log(mod, "Local deployment: local loadout could not be read");
}

static void MissionEnd(HfMod* mod, const HfStateEvent* event, void* user)
{
    if (waiting_for_spawn)
        HF_API(mod)->log(mod, "Mission end: no local deployment to retry the loadout read");
    waiting_for_spawn = 0;
    memset(&extra_deployment, 0, sizeof extra_deployment);
    SettleKills(mod);
    int consumed_upgrade = upgraded_count != 0;
    ResetUpgrade(mod, 0);
    FinishEquipment(mod, deployed_equipment_verified);
    int consumed_helldiver = FinishHelldiver(mod);
    FinishStratagems(mod, 1);
    AcquireSRWLockExclusive(&shop_lock);
    if (consumed_upgrade)
    {
        upgrade_purchased = SMR_UPGRADE_NONE;
        SetExtraSelection(NULL);
    }
    if (consumed_helldiver) memset(helldiver_purchased, 0, sizeof helldiver_purchased);
    for (size_t i = 0; i < loadout_price_count; ++i)
        if (deployed_access[i])
        {
            access[i] = 0;
        }
    memset(deployed_access, 0, sizeof deployed_access);
    ReleaseSRWLockExclusive(&shop_lock);
}
