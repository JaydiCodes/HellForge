enum {
    PICKER_FRAME = 0x18D5650, BRIEFING_PICKER_FRAME_RETURN = 0x1468707, PICKER_SET_COLOUR = 0x1448690,
    PICKER_SET_OPACITY = 0x1448AD0, PICKER_SET_IMAGE = 0x1450160, PICKER_REQ_SPRITE = 0x32E51B0,
    PICKER_WRAPPER_LIST = 0x6D0,
    PICKER_VISIBLE_ROWS = 0x91F0C, PICKER_LIST_KIND = 0x92FC4,
    PICKER_WEAPON_KIND = 0, PICKER_THROWABLE_KIND = 1, PICKER_STRATAGEM_KIND = 3,
    PICKER_ROW_START = 0xB00, PICKER_ROW_STRIDE = 0xAED0, PICKER_ROW_TILES = 0xAEB4,
    PICKER_TILE_START = 0x110, PICKER_TILE_STRIDE = 0x2B68, PICKER_TILE_KEY = 0x2B5C,
    PICKER_TILE_BORDER = 0xE68, PICKER_ELEMENT_RGB = 0x48,
    PICKER_TILE_CORNER = 0x1D70, PICKER_TILE_STATUS = 0x2B5A, PICKER_NATIVE_CORNER = 0x80,
    PICKER_ELEMENT_OPACITY = 0x44, PICKER_IMAGE_RESOURCE = 0x150,
    PICKER_ELEMENT_TYPE_MASK = 0x3C0000, PICKER_ELEMENT_IMAGE = 0xC0000,
    PICKER_MAX_ROWS = 12, PICKER_MAX_TILES = 4
};

static const uint64_t picker_native_corner_image = UINT64_C(0x75D1636987E353DF);

typedef struct PickerTintTile {
    uint32_t key;
    PriceKind kind;
    SmrItemSet matches;
    int applied, badge_applied;
} PickerTintTile;

static HfMod* picker_tint_mod;
static void (*picker_frame)(void*, float);
static HfFn_SetElementColour picker_set_colour;
static HfFn_SetImageSpriteOrTexture picker_set_image;
static void (*picker_set_opacity)(void*, float);
static uint64_t picker_req_sprite;
static uintptr_t picker_tint_list, picker_tint_inventory;
static PickerTintTile picker_tints[PICKER_MAX_ROWS][PICKER_MAX_TILES];
static int picker_tint_warned, picker_tint_open_logged, picker_tint_applied_logged;
static int picker_badge_applied_logged, picker_tint_equipment;

static int UpdatePickerBadge(const HfApi* api, uintptr_t tile, PickerTintTile* state, int priced)
{
    static const float badge_opacity = 0.65f;
    if (!picker_req_sprite || (!priced && !state->badge_applied)) return 1;
    uintptr_t corner = tile + PICKER_TILE_CORNER;
    uint32_t type;
    uint8_t status;
    uint64_t resource;
    float opacity;
    if (api->read(corner, &type, sizeof type) ||
        api->read(corner + PICKER_IMAGE_RESOURCE, &resource, sizeof resource) ||
        api->read(corner + PICKER_ELEMENT_OPACITY, &opacity, sizeof opacity) ||
        api->read(tile + PICKER_TILE_STATUS, &status, sizeof status)) return 0;
    int owned = state->badge_applied && resource == picker_req_sprite;
    state->badge_applied = owned;
    if ((type & PICKER_ELEMENT_TYPE_MASK) != PICKER_ELEMENT_IMAGE) return 0;

    /* The native status icon has first use of this corner, even on a priced tile. */
    if (!priced || (status & PICKER_NATIVE_CORNER))
    {
        if (owned)
        {
            if (!(status & PICKER_NATIVE_CORNER)) picker_set_opacity((void*)corner, 0.0f);
            picker_set_image((void*)corner, picker_native_corner_image);
            state->badge_applied = 0;
        }
        return 1;
    }
    if (!owned)
    {
        if (resource != picker_native_corner_image || opacity != 0.0f) return 1;
        picker_set_image((void*)corner, picker_req_sprite);
        state->badge_applied = 1;
    }
    if (opacity != badge_opacity) picker_set_opacity((void*)corner, badge_opacity);
    if (!picker_badge_applied_logged)
    {
        if (api->read(corner + PICKER_IMAGE_RESOURCE, &resource, sizeof resource) || resource != picker_req_sprite ||
            api->read(corner + PICKER_ELEMENT_OPACITY, &opacity, sizeof opacity) || opacity != badge_opacity) return 0;
        picker_badge_applied_logged = 1;
        api->log(picker_tint_mod, "Priced gear highlight: set the native corner image to Requisition.");
    }
    return 1;
}

static int TintPickerTile(const HfApi* api, uintptr_t tile, PickerTintTile* state, uintptr_t inventory,
    PriceKind kind, const SmrItemSet* prices)
{
    uint32_t key = 0;
    int readable = !inventory || !api->read(tile + PICKER_TILE_KEY, &key, sizeof key);
    if (!readable) key = 0;
    if (key != state->key || (key && kind != state->kind))
    {
        uint32_t item;
        state->key = 0;
        if (key && PickerItemId(api, inventory, key, kind, &item))
        {
            state->matches = (SmrItemSet){0};
            for (size_t i = 0; i < loadout_price_count; ++i)
                if (PickerPriceMatches(api, &kLoadoutPrices[i], kind, item))
                    SmrItemSetAdd(&state->matches, i);
            state->kind = kind;
            state->key = key;
        }
        else if (key) readable = 0;
    }
    int priced = 0;
    if (state->key)
        for (size_t i = 0; i < SMR_ITEM_SET_WORDS && !priced; ++i)
            priced = (state->matches.words[i] & prices->words[i]) != 0;
    readable &= UpdatePickerBadge(api, tile, state, priced);
    if (!priced && !state->applied) return readable;

    /* Only the idle border gets a price colour; the native border also signals hover and selection. */
    static const float idle[3] = {0.4f, 0.4f, 0.4f}, amber[3] = {0.84f, 0.70f, 0.60f};
    uintptr_t border = tile + PICKER_TILE_BORDER;
    float rgba[4];
    if (api->read(border + PICKER_ELEMENT_RGB, rgba, sizeof rgba)) return 0;
    int still_tinted = state->applied && memcmp(rgba, amber, sizeof amber) == 0;
    if (!priced || !(rgba[3] > 0.0f))
    {
        if (still_tinted) picker_set_colour((void*)border, idle);
        state->applied = 0;
        return readable;
    }
    if (!still_tinted)
    {
        state->applied = 0;
        if (memcmp(rgba, idle, sizeof idle) != 0) return readable;
        picker_set_colour((void*)border, amber);
        state->applied = 1;
    }
    if (!picker_tint_applied_logged)
    {
        if (!still_tinted && (api->read(border + PICKER_ELEMENT_RGB, rgba, sizeof rgba) ||
            memcmp(rgba, amber, sizeof amber) != 0 || !(rgba[3] > 0.0f))) return 0;
        picker_tint_applied_logged = 1;
        api->log(picker_tint_mod, "Priced gear highlight: applied amber to the first visible idle tile border.");
    }
    return readable;
}

static void TintBriefingPicker(uintptr_t list)
{
    const HfApi* api = HF_API(picker_tint_mod);
    if (list != picker_tint_list)
    {
        memset(picker_tints, 0, sizeof picker_tints);
        picker_tint_list = list;
    }
    uint32_t kind, rows = 0;
    int readable = !api->read(list + PICKER_LIST_KIND, &kind, sizeof kind);
    int equipment = readable && picker_tint_equipment && (kind == PICKER_WEAPON_KIND || kind == PICKER_THROWABLE_KIND);
    int supported = readable && (equipment || kind == PICKER_STRATAGEM_KIND);
    PriceKind price_kind = equipment ? PRICE_WEAPON : PRICE_STRATAGEM;
    SmrItemSet prices = {0};
    AcquireSRWLockShared(&shop_lock);
    int enabled = supported && !shop_failed && ContentCatalogueReady();
    if (enabled)
        for (size_t i = 0; i < loadout_price_count; ++i)
            if (kLoadoutPrices[i].kind == price_kind && kLoadoutPrices[i].requisition)
                SmrItemSetAdd(&prices, i);
    ReleaseSRWLockShared(&shop_lock);
    if (enabled)
        readable = !api->read(list + PICKER_VISIBLE_ROWS, &rows, sizeof rows) && rows <= PICKER_MAX_ROWS;
    if (!readable) rows = 0;
    if (rows && !picker_tint_open_logged)
    {
        picker_tint_open_logged = 1;
        api->log(picker_tint_mod, "Priced gear highlight: found the active briefing picker.");
    }
    uintptr_t inventory = rows ? Inventory(api) : 0;
    if (rows && !inventory) readable = 0;
    for (uint32_t row = 0; row < PICKER_MAX_ROWS; ++row)
    {
        uintptr_t at = list + PICKER_ROW_START + row * PICKER_ROW_STRIDE;
        uint32_t count = 0;
        if (row < rows && (api->read(at + PICKER_ROW_TILES, &count, sizeof count) || count > PICKER_MAX_TILES))
        {
            readable = 0;
            count = 0;
        }
        for (uint32_t i = 0; i < PICKER_MAX_TILES; ++i)
        {
            PickerTintTile* state = &picker_tints[row][i];
            if (inventory != picker_tint_inventory) state->key = 0;
            if (i < count || state->key || state->applied || state->badge_applied)
                readable &= TintPickerTile(api, at + PICKER_TILE_START + i * PICKER_TILE_STRIDE, state,
                    i < count ? inventory : 0, price_kind, &prices);
        }
    }
    picker_tint_inventory = inventory;
    if (!readable && !picker_tint_warned)
    {
        picker_tint_warned = 1;
        api->log(picker_tint_mod, "Priced gear highlight: could not verify a briefing tile or its colour.");
    }
}

static void UpdatePickerForCaller(uintptr_t caller, void* wrapper, float dt)
{
    picker_frame(wrapper, dt);
    if (caller == game_base + BRIEFING_PICKER_FRAME_RETURN)
        TintBriefingPicker((uintptr_t)wrapper + PICKER_WRAPPER_LIST);
}

static __attribute__((noinline)) void UpdatePickerTint(void* wrapper, float dt)
{
    UpdatePickerForCaller((uintptr_t)__builtin_return_address(0), wrapper, dt);
}

static void InitPickerBadge(HfMod* mod)
{
    const HfApi* api = HF_API(mod);
    if (!api->code_matches(game_base + 0x18C9C18, "48 BB DF 53 E3 87 69 63 D1 75") ||
        !api->code_matches(game_base + 0x18CA128, "49 8D B5 70 1D 00 00 48 8B CE E8 79 49 B7 FF 45 33 C9 4C 8B C3 48 8B D7 48 8B CE E8 E8 60 B8 FF") ||
        !api->code_matches(game_base + 0x18CA5F5, "0F B6 87 5A 2B 00 00 C0 E8 07 A8 01 74 05 0F 28 CB EB 03 0F 57 C9 48 8D 8F 70 1D 00 00") ||
        !api->code_matches(game_base + 0x1948950, "48 8B 15 59 C8 99 01 48 81 C1 C8 03 00 00 E8 FD 77 B0 FF") ||
        !api->code_matches(game_base + PICKER_SET_IMAGE, "48 89 5C 24 10 57 48 83 EC 30 8B 01 48 8B DA 25 00 00 3C 00 48 8B F9 3D 00 00 0C 00 74 36") ||
        !api->code_matches(game_base + 0x14501C2, "48 89 99 50 01 00 00") ||
        !api->code_matches(game_base + PICKER_SET_OPACITY, "40 57 48 83 EC 20 F3 0F 10 41 44 48 8B F9 0F 2E C1"))
    {
        api->log(mod, "Requisition badge unavailable: native picker image code does not match the reviewed build.");
        return;
    }
    if (api->read(game_base + PICKER_REQ_SPRITE, &picker_req_sprite, sizeof picker_req_sprite) ||
        !picker_req_sprite || picker_req_sprite == picker_native_corner_image)
    {
        picker_req_sprite = 0;
        api->log(mod, "Requisition badge unavailable: could not read the native Requisition sprite.");
        return;
    }
    picker_set_image = (HfFn_SetImageSpriteOrTexture)(game_base + PICKER_SET_IMAGE);
    picker_set_opacity = (void (*)(void*, float))(game_base + PICKER_SET_OPACITY);
}

static void InitPickerTint(HfMod* mod)
{
    const HfApi* api = HF_API(mod);
    if (!api->code_matches(game_base + PICKER_FRAME, "48 89 5C 24 10 57 48 83 EC 30 80 B9 60 8C 17 00 00") ||
        !api->code_matches(game_base + BRIEFING_PICKER_FRAME_RETURN - 16, "48 8D 8E 50 28 0D 00 41 0F 28 C8 E8 49 CF 46 00") ||
        !api->code_matches(game_base + 0x18D5787, "48 8D 99 D0 06 00 00") ||
        !api->code_matches(game_base + 0x18D3F49, "8B 89 0C 1F 09 00") ||
        !api->code_matches(game_base + 0x18D8A68, "49 8D 9C 24 D0 06 00 00") ||
        !api->code_matches(game_base + 0x18D37DD, "8B 84 33 B4 B9 00 00 83 F8 04 0F 83 62 FF FF FF 4C 69 C8 68 2B 00 00 48 8D 8E 10 0C 00 00") ||
        !api->code_matches(game_base + 0x18CAFBD, "89 91 5C 2B 00 00") ||
        !api->code_matches(game_base + 0x18CA71B, "48 8D 8F 68 0E 00 00 F3 0F 11 75 C8 F3 0F 11 45 C0 F3 0F 11 4D C4 E8 5A DF B7 FF") ||
        !api->code_matches(game_base + PICKER_SET_COLOUR, "48 89 5C 24 10 48 89 6C 24 18 56 57 41 57 48 83 EC 20 F3 0F 10 41 48 48 8B F2") ||
        !api->code_matches(game_base + EXTRA_TABLE_LEA, "4C 8D 05"))
    {
        api->log(mod, "Priced gear highlight unavailable: native briefing code does not match the reviewed build.");
        return;
    }
    picker_tint_mod = mod;
    picker_set_colour = (HfFn_SetElementColour)(game_base + PICKER_SET_COLOUR);
    picker_tint_equipment = api->code_matches(game_base + 0x146F169, "48 8D B7 50 28 0D 00") &&
        api->code_matches(game_base + 0x146F1B5, "8B 97 1C 28 00 00 48 8B CE E8 9D 81 46 00") &&
        api->code_matches(game_base + 0x18D772B, "45 33 ED 41 B8 FF FF FF FF 41 8B D5 41 83 FF 04 48 8B CB 0F 94 C2 E8 8A 92 FF FF");
    if (!picker_tint_equipment)
        api->log(mod, "Priced weapon and throwable highlights unavailable: native equipment picker does not match the reviewed build.");
    InitPickerBadge(mod);
    if (api->hook(mod, game_base + PICKER_FRAME, (void*)UpdatePickerTint, (void**)&picker_frame))
        api->log(mod, "Priced gear highlight unavailable: could not hook the briefing picker update.");
    else
        api->log(mod, "Priced gear highlight installed for the local briefing picker.");
}
