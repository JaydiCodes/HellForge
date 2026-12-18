/* Build 25480438: the committed PlayerHistory loadout, as reviewed in native/mod-loader/loadout_scrub.c. */
enum {
    HISTORY_CELL = 0x347CE50,
    HISTORY_COUNT = 0x2D200,
    RECORD_STRIDE = 0x1690,
    LOADOUT = 0x38,
    WEAPON_STRIDE = 0x60,
    STRATAGEM_SLOTS = 0x188,
    STRATAGEM_STRIDE = 0x30,
    STRATAGEM_COUNT = 0x788,
    MAX_RECORDS = 32,
    MAX_STRATAGEMS = 32,
    READY_MENU = 0x347CE38,
    READY_SCREEN = 0xB0,
    READY_SELECTION = 0x1EDF0,
    READY_PEER = 0x1EE00
};
_Static_assert(PRICE_COUNT <= SMR_MAX_RESTRICTED_ITEMS, "Built-in restricted items must fit the item table.");

typedef struct PlayerSlot {
    uint32_t index, entity, avatar_network;
} PlayerSlot;

static int ReadPlayerSlot(const HfApi* api, const PlayerLayout* layout, uintptr_t players, uint64_t peer, PlayerSlot* slot)
{
    uint32_t count;
    if (!layout || !players || !peer ||
        api->read(players + offsetof(HfPlayerManager, count), &count, sizeof count) || count > layout->capacity)
        return 0;
    for (uint32_t i = 0; i < count; ++i)
    {
        uint64_t candidate;
        if (api->read(players + layout->peers + i * PLAYER_SLOT_PEER_STRIDE, &candidate, sizeof candidate))
            return 0;
        if (candidate != peer) continue;
        uintptr_t descriptor = Pointer(api, players + PLAYER_SLOT_DESCRIPTOR + i * sizeof descriptor);
        if (!descriptor || api->read(descriptor + 8, &slot->entity, sizeof slot->entity) || !slot->entity ||
            api->read(players + PLAYER_SLOT_AVATAR_NETWORK + i * PLAYER_SLOT_AVATAR_STRIDE,
                &slot->avatar_network, sizeof slot->avatar_network) || slot->avatar_network >= 0x7FFF)
            return 0;
        slot->index = i;
        return 1;
    }
    return 0;
}

static uintptr_t LocalLoadout(const HfApi* api, uintptr_t game, uint64_t peer)
{
    uintptr_t history;
    uint32_t count;
    if (!peer || api->read(game + HISTORY_CELL, &history, sizeof history) || !history ||
        api->read(history + HISTORY_COUNT, &count, sizeof count) || count > MAX_RECORDS)
        return 0;

    for (uint32_t i = 0; i < count; ++i)
    {
        uintptr_t record = history + (uintptr_t)i * RECORD_STRIDE;
        uint64_t record_peer;
        if (!api->read(record, &record_peer, sizeof record_peer) && record_peer == peer)
            return record + LOADOUT;
    }

    return 0;
}

static uint64_t LocalPeer(HfMod* mod)
{
    const HfApi* api = HF_API(mod);
    const HfLocalUser* local = hf_global_LocalUser(mod);
    uint64_t peer = 0;
    if (!local || api->read((uintptr_t)local + offsetof(HfLocalUser, peer), &peer, sizeof peer)) return 0;
    return peer;
}

static const char* ReadLocalFollowupAvatar(HfMod* mod, uint32_t thrower, uint32_t* avatar, uint32_t* version)
{
    const HfApi* api = HF_API(mod);
    if (!thrower || thrower == UINT32_MAX) return "the beacon has no thrower";
    const PlayerLayout* layout = FindPlayerLayout(mod, api->module_base("game.dll", NULL));
    if (!layout) return "the player manager layout is not recognized";
    PlayerSlot slot;
    if (!ReadPlayerSlot(api, layout, (uintptr_t)hf_global_PlayerManager(mod), LocalPeer(mod), &slot))
        return "the local player is not available";
    if (slot.entity != thrower) return "the beacon was not thrown by the local player";
    if (!slot.avatar_network) return "the local Helldiver is not available";
    *avatar = api->entity_of_network(mod, slot.avatar_network);
    if (!*avatar || *avatar == UINT32_MAX) return "the local Helldiver is not available";

    HfSession session = {0};
    api->session(mod, &session);
    *version = session.version;
    return NULL;
}

static uintptr_t ReadLocalLoadout(HfMod* mod)
{
    return LocalLoadout(HF_API(mod), game_base, LocalPeer(mod));
}

static uintptr_t BriefingMenu(const HfApi* api, uintptr_t game)
{
    uintptr_t menu = game ? Pointer(api, game + READY_MENU) : 0;
    uint32_t top = 0;
    return menu && !api->read(menu, &top, sizeof top) && top == 11 ? menu : 0;
}

int SmrLoadoutOpen(HfMod* mod)
{
    const HfApi* api = HF_API(mod);
    return api->game_state(mod) == HF_STATE_SHIP && BriefingMenu(api, api->module_base("game.dll", NULL));
}

/* The briefing card borrows its own Loadout (same layout as history), not the last deployed loadout.
 * 0x14704FE passes the picker copy to 0x189CA20, whose stores at 0x189CA4E bind the pointer and peer. */
static uintptr_t ReadCardLoadout(HfMod* mod, uintptr_t card)
{
    const HfApi* api = HF_API(mod);
    uint64_t peer = LocalPeer(mod), card_peer;
    if (!card || !peer || api->read(card + READY_PEER, &card_peer, sizeof card_peer) || card_peer != peer)
        return 0;
    return Pointer(api, card + READY_SELECTION);
}

static uintptr_t ReadPickerLoadout(HfMod* mod, uintptr_t game)
{
    const HfApi* api = HF_API(mod);
    uintptr_t menu = api->game_state(mod) == HF_STATE_SHIP ? BriefingMenu(api, game) : 0;
    uintptr_t screen = menu ? Pointer(api, menu + READY_SCREEN) : 0;
    const BriefingLayout* layout = screen ? FindBriefingLayout(mod, game) : NULL;
    return layout ? ReadCardLoadout(mod, screen + layout->card_offset) : 0;
}

static int ReadStratagems(const HfApi* api, uintptr_t loadout, uint32_t* stratagems, uint32_t* count)
{
    if (!loadout || api->read(loadout + STRATAGEM_COUNT, count, sizeof *count) || *count > MAX_STRATAGEMS)
        return 0;
    for (uint32_t i = 0; i < *count; ++i)
        if (api->read(loadout + STRATAGEM_SLOTS + i * STRATAGEM_STRIDE, &stratagems[i], sizeof stratagems[i]))
            return 0;
    return 1;
}

static int ContainsPick(const uint32_t* picks, uint32_t count, uint32_t type)
{
    for (uint32_t i = 0; i < count; ++i)
        if (picks[i] == type) return 1;
    return 0;
}

static int ItemSetContains(const SmrItemSet* equipped, const SmrItemSet* required)
{
    for (size_t i = 0; i < SMR_ITEM_SET_WORDS; ++i)
        if ((equipped->words[i] & required->words[i]) != required->words[i]) return 0;
    return 1;
}

static int ReadWeapons(const HfApi* api, uintptr_t loadout, uint32_t weapons[SMR_EQUIPMENT_SLOTS])
{
    if (!loadout) return 0;
    for (size_t i = 0; i < SMR_EQUIPMENT_SLOTS; ++i)
        if (api->read(loadout + i * WEAPON_STRIDE, &weapons[i], sizeof weapons[i])) return 0;
    return 1;
}

static int ReadRestrictedItems(const HfApi* api, uintptr_t loadout, SmrItemSet* selected, uint32_t* items,
    SmrItemSet* stratagem_set)
{
    uint32_t count = 0, weapons[SMR_EQUIPMENT_SLOTS], stratagems[MAX_STRATAGEMS];
    if (!ReadStratagems(api, loadout, stratagems, &count) || !ReadWeapons(api, loadout, weapons)) return 0;
    memset(selected, 0, sizeof *selected);
    if (items) memcpy(items, weapons, sizeof weapons);
    if (stratagem_set)
    {
        memset(stratagem_set, 0, sizeof *stratagem_set);
        for (uint32_t i = 0; i < count; ++i)
            if (stratagems[i] && stratagems[i] <= SMR_VANILLA_STRATAGEM_MAX) SmrItemSetAdd(stratagem_set, stratagems[i]);
    }
    for (size_t i = 0; i < loadout_price_count; ++i)
    {
        if (!kLoadoutPrices[i].requisition) continue;
        int weapon = kLoadoutPrices[i].kind == PRICE_WEAPON;
        uint32_t type = kLoadoutPrices[i].id;
        if (weapon ? ContainsPick(weapons, SMR_EQUIPMENT_SLOTS, type) : ContainsPick(stratagems, count, type))
            SmrItemSetAdd(selected, i);
    }
    return 1;
}

static int ReadEquippedItems(HfMod* mod, SmrItemSet* selected, uint32_t* items, SmrItemSet* stratagem_set)
{
    return ReadRestrictedItems(HF_API(mod), ReadPickerLoadout(mod, game_base), selected, items, stratagem_set);
}

/* Called under shop_lock: a checkout pick belongs to the item it was made for, not its slot. */
static void UpdateCheckoutLoadout(SmrItemSet equipped, const uint32_t items[SMR_EQUIPMENT_SLOTS], SmrItemSet stratagems, int valid)
{
    checkout_equipped = equipped;
    checkout_stratagems = stratagems;
    checkout_valid = valid;
    if (valid) memcpy(checkout_items, items, sizeof checkout_items);
    else memset(checkout_items, 0, sizeof checkout_items);
    for (size_t i = 0; i < equipment_group_count; ++i)
        if (equipment_selected[i] && !ContainsPick(checkout_items, SMR_WEAPON_UPGRADE_SLOTS, equipment_groups[i].item))
            equipment_selected[i] = 0;
}

/* Merge the extra under shop_lock so changing the Destroyer pick updates checkout immediately. */
static uint32_t CheckoutExtraPick(void)
{
    return upgrade_selected == SMR_UPGRADE_EXTRA_SLOT || upgrade_purchased == SMR_UPGRADE_EXTRA_SLOT ? extra_pick : 0;
}

static SmrItemSet WithExtraStratagem(SmrItemSet equipped)
{
    const uint32_t extra = CheckoutExtraPick();
    if (extra && extra <= SMR_VANILLA_STRATAGEM_MAX) SmrItemSetAdd(&equipped, extra);
    return equipped;
}

static SmrItemSet WithExtraAccess(SmrItemSet equipped)
{
    const uint32_t extra = CheckoutExtraPick();
    if (extra)
        for (size_t i = 0; i < loadout_price_count; ++i)
            if (kLoadoutPrices[i].requisition && kLoadoutPrices[i].kind == PRICE_STRATAGEM &&
                kLoadoutPrices[i].id == extra)
            {
                SmrItemSetAdd(&equipped, i);
                return equipped;
            }
    return equipped;
}

static SmrItemSet UnpaidItems(const SmrItemSet* selected, unsigned* total)
{
    SmrItemSet unpaid = {0};
    *total = 0;
    for (size_t i = 0; i < loadout_price_count; ++i)
        if (SmrItemSetHas(selected, i) && !access[i])
        {
            SmrItemSetAdd(&unpaid, i);
            *total += kLoadoutPrices[i].requisition;
        }
    return unpaid;
}
