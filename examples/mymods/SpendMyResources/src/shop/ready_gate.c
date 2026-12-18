/* Build 25480438: 0x189C250 queries this button before validating slots or changing readiness.
 * The local loadout card is on the briefing screen; Ready is at card + 0x28B0.
 * Only intercept that widget, never the other buttons using the shared input function. */
enum {
    READY_INPUT = 0x1891850,
    READY_BUTTON = 0x28B0
};

static HfMod* ready_mod;
static int (*ready_input_original)(uintptr_t button, uintptr_t input);
static const BriefingLayout* reported_ready_layout;

static void PauseReadyLayout(HfMod* mod)
{
    AcquireSRWLockExclusive(&shop_lock);
    LONG gate = CheckoutGate();
    inventory_ready = exchange_ready = upgrade_funds_ready = checkout_valid = 0;
    exchange.pending = 0;
    charge.state = CHARGE_IDLE;
    ReleaseSRWLockExclusive(&shop_lock);
    /* Preserve an open review so the player can retry after the layout is available again. */
    if (gate != CHECKOUT_OPEN && gate != CHECKOUT_REQUESTED) SmrFinishCheckout(0);
    ShopMessage(mod, SMR_TEXT_READY_LAYOUT_UNAVAILABLE);
}

static int ReadReadyLoadout(HfMod* mod, uintptr_t card, SmrItemSet* selected)
{
    SmrItemSet equipped = {0}, stratagems = {0};
    uint32_t items[SMR_EQUIPMENT_SLOTS];
    int valid = ReadRestrictedItems(HF_API(mod), ReadCardLoadout(mod, card), &equipped, items, &stratagems);
    AcquireSRWLockExclusive(&shop_lock);
    UpdateCheckoutLoadout(equipped, items, stratagems, valid);
    PruneStratagemSelection();
    if (selected) *selected = WithExtraAccess(equipped);
    ReleaseSRWLockExclusive(&shop_lock);
    if (!valid) ShopMessage(mod, SMR_TEXT_READY_LOADOUT_UNREADABLE);
    return valid;
}

static void RequestCheckout(HfMod* mod, uintptr_t card)
{
    if (!ReadReadyLoadout(mod, card, NULL)) return;
    RefreshExtraOptions(mod);
    ShopMessage(mod, SMR_TEXT_READY_REVIEW_COSTS);
    InterlockedCompareExchange(&checkout_gate, CHECKOUT_REQUESTED, CHECKOUT_IDLE);
}

static int ResumeReady(HfMod* mod, uintptr_t card)
{
    SmrItemSet selected;
    if (!ReadReadyLoadout(mod, card, &selected)) return 0;
    AcquireSRWLockShared(&shop_lock);
    unsigned total;
    SmrItemSet unpaid = UnpaidItems(&selected, &total);
    const SmrItemSet stratagems = WithExtraStratagem(checkout_stratagems);
    int ready = SmrItemSetEqual(&selected, &ready_selection) && !memcmp(checkout_items, ready_items, sizeof ready_items) &&
        ItemSetContains(&stratagems, &ready_stratagems) && !StratagemPicksAny(&stratagem_selected) &&
        SmrItemSetEqual(&unpaid, &(SmrItemSet){0}) && !upgrade_selected &&
        !helldiver_selected[SMR_TIER_PLUS] && !helldiver_selected[SMR_TIER_ELITE] && !helldiver_selected[SMR_TIER_SUPER];
    ReleaseSRWLockShared(&shop_lock);
    if (!ready) ShopMessage(mod, SMR_TEXT_AUTO_READY_CANCELLED);
    return ready;
}

static int ReadyInput(uintptr_t button, uintptr_t input)
{
    int activated = ready_input_original(button, input);
    if (activated != 1 && CheckoutGate() != CHECKOUT_RESUME) return activated;
    const HfApi* api = HF_API(ready_mod);
    if (api->game_state(ready_mod) != HF_STATE_SHIP) return activated;
    uintptr_t menu = BriefingMenu(api, game_base);
    if (!menu)
    {
        SmrFinishCheckout(0);
        return activated;
    }
    uintptr_t screen = Pointer(api, menu + READY_SCREEN);
    if (!screen) return activated;
    const BriefingLayout* layout = FindBriefingLayout(ready_mod, game_base);
    if (!layout)
    {
        LONG gate = CheckoutGate();
        PauseReadyLayout(ready_mod);
        return gate == CHECKOUT_RESUME ? 0 : activated;
    }
    uintptr_t card = screen + layout->card_offset;
    if (button != card + READY_BUTTON) return activated;
    if (InterlockedCompareExchange(&checkout_gate, CHECKOUT_IDLE, CHECKOUT_RESUME) == CHECKOUT_RESUME)
        /* Re-enter the normal Ready path once; the game still checks missing stratagem slots. */
        return ResumeReady(ready_mod, card);
    if (activated != 1) return activated;
    if (CheckoutGate() == CHECKOUT_IDLE)
        RequestCheckout(ready_mod, card);
    return 0;
}

static int InstallReadyGate(HfMod* mod)
{
    const HfApi* api = HF_API(mod);
    const BriefingLayout* layout = FindBriefingLayout(mod, game_base);
    if (!layout)
    {
        reported_ready_layout = NULL;
        PauseReadyLayout(mod);
        return 0;
    }
    if (layout != reported_ready_layout)
    {
        api->log(mod, "Briefing layout verified: %s (card offset 0x%llX).",
            layout->name, (unsigned long long)layout->card_offset);
        reported_ready_layout = layout;
    }
    if (ready_input_original) return 1;
    if (!api->hook ||
        !api->code_matches(game_base + READY_INPUT,
            "40 53 48 83 EC 20 83 B9 84 2F 00 00 01 48 8B DA 4C 8B D9 0F 84 A7 00 00 00") ||
        !api->code_matches(game_base + 0x189C27F,
            "48 81 C1 B0 28 00 00 E8 C5 55 FF FF 83 F8 01"))
    {
        StopShop(mod, SMR_TEXT_READY_BUILD_UNAVAILABLE);
        SmrFinishCheckout(0);
        return 0;
    }
    ready_mod = mod;
    if (api->hook(mod, game_base + READY_INPUT, (void*)ReadyInput, (void**)&ready_input_original))
    {
        StopShop(mod, SMR_TEXT_READY_CHECK_UNAVAILABLE);
        SmrFinishCheckout(0);
        return 0;
    }
    api->log(mod, "Ready access check installed (local loadout Ready input only).");
    return 1;
}
