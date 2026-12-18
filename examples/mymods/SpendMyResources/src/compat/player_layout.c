enum {
    PLAYER_SLOT_DESCRIPTOR = 0xE8,
    PLAYER_SLOT_PEER_STRIDE = 0x38,
    PLAYER_SLOT_AVATAR_NETWORK = 0x3A8,
    PLAYER_SLOT_AVATAR_STRIDE = 0x20
};

typedef struct PlayerLayout {
    const char* name;
    const char* mod_id;
    uint32_t peers, lifecycle, capacity;
} PlayerLayout;

static const PlayerLayout kPlayerLayouts[] = {
    {"original", NULL, 0x2C8, 0x2E0, 4},
    {"Complex Operations", "cowboybingus.complex-operations", 0x878, 0x890, 8}
};

enum {
    PLAYER_FIELD_PEERS, PLAYER_FIELD_LIFECYCLE, PLAYER_FIELD_CAPACITY,
    PLAYER_FIELD_COUNT, PLAYER_FIELD_DESCRIPTOR, PLAYER_FIELD_NETWORK
};
typedef struct PlayerWitness {
    uint32_t rva;
    uint8_t size, field, code[11];
} PlayerWitness;

/* Each field must agree at all reviewed sites, including fields that stay at their vanilla offsets. */
#define PLAYER_WITNESS(field, rva, ...) {rva, sizeof((uint8_t[]){__VA_ARGS__}), field, {__VA_ARGS__}}
static const PlayerWitness kPlayerWitnesses[] = {
    PLAYER_WITNESS(PLAYER_FIELD_PEERS, 0x5409CA, 0x48, 0x6B, 0xC2, 0x38, 0x0F, 0x57, 0xC0, 0x0F, 0x11, 0x84, 0x18),
    PLAYER_WITNESS(PLAYER_FIELD_PEERS, 0x62C72B, 0x45, 0x85, 0xD2, 0x74, 0x17, 0x4C, 0x8D, 0x89),
    PLAYER_WITNESS(PLAYER_FIELD_LIFECYCLE, 0x6094D7, 0x48, 0x6B, 0xC2, 0x38, 0x42, 0x83, 0xBC, 0x20),
    PLAYER_WITNESS(PLAYER_FIELD_LIFECYCLE, 0x5408F3, 0x4C, 0x89, 0x94, 0x18),
    PLAYER_WITNESS(PLAYER_FIELD_CAPACITY, 0x54086A, 0x41, 0x8D, 0x40, 0x01, 0x83, 0xF8),
    PLAYER_WITNESS(PLAYER_FIELD_CAPACITY, 0x54093A, 0xFF, 0xC0, 0x83, 0xF8),
    PLAYER_WITNESS(PLAYER_FIELD_CAPACITY, 0x60CA9A, 0xFF, 0xC0, 0x83, 0xF8),
    PLAYER_WITNESS(PLAYER_FIELD_CAPACITY, 0x60CBB7, 0x41, 0x8D, 0x40, 0x01, 0x83, 0xF8),
    PLAYER_WITNESS(PLAYER_FIELD_COUNT, 0x62C721, 0x41, 0x8B, 0xC0, 0x44, 0x8B, 0x91),
    PLAYER_WITNESS(PLAYER_FIELD_COUNT, 0x54094C, 0x80, 0x3A, 0x00, 0x8B, 0x83),
    PLAYER_WITNESS(PLAYER_FIELD_COUNT, 0xACC622, 0x41, 0x3B, 0x86),
    PLAYER_WITNESS(PLAYER_FIELD_DESCRIPTOR, 0x62C751, 0x48, 0x8B, 0x8C, 0xC1),
    PLAYER_WITNESS(PLAYER_FIELD_DESCRIPTOR, 0x5408FB, 0x48, 0x89, 0x94, 0xCB),
    PLAYER_WITNESS(PLAYER_FIELD_DESCRIPTOR, 0xACC638, 0x49, 0x8B, 0x84, 0xC6),
    PLAYER_WITNESS(PLAYER_FIELD_NETWORK, 0xACC665, 0x48, 0xC1, 0xE0, 0x05, 0x4D, 0x03, 0xE6, 0x42, 0x8B, 0x94, 0x30)
};
#undef PLAYER_WITNESS

static int PlayerLayoutMatches(const HfApi* api, uintptr_t game, const PlayerLayout* layout)
{
    const uint32_t values[] = {layout->peers, layout->lifecycle, layout->capacity,
        offsetof(HfPlayerManager, count), PLAYER_SLOT_DESCRIPTOR, PLAYER_SLOT_AVATAR_NETWORK};
    for (size_t i = 0; i < sizeof kPlayerWitnesses / sizeof kPlayerWitnesses[0]; ++i)
    {
        const PlayerWitness* witness = &kPlayerWitnesses[i];
        const size_t width = witness->field == PLAYER_FIELD_CAPACITY ? 1 : sizeof(uint32_t);
        uint8_t live[sizeof witness->code + sizeof(uint32_t)];
        uint32_t value = 0;
        /* A hook's saved bytes can hide a later write, so check the live instructions. */
        if (witness->size + width > sizeof live || api->read(game + witness->rva, live, witness->size + width) ||
            memcmp(live, witness->code, witness->size)) return 0;
        memcpy(&value, live + witness->size, width);
        if (value != values[witness->field]) return 0;
    }
    return 1;
}

static const PlayerLayout* FindPlayerLayout(HfMod* mod, uintptr_t game)
{
    const HfApi* api = HF_API(mod);
    const PlayerLayout* match = NULL;
    if (game)
        for (size_t i = 0; i < sizeof kPlayerLayouts / sizeof kPlayerLayouts[0]; ++i)
        {
            const PlayerLayout* layout = &kPlayerLayouts[i];
            if ((!layout->mod_id || CompatModLoaded(mod, layout->mod_id)) && PlayerLayoutMatches(api, game, layout))
            {
                match = layout;
                break;
            }
        }

    static volatile LONG reported;
    const LONG state = match ? (LONG)(match - kPlayerLayouts) + 1 : -1;
    if (InterlockedExchange(&reported, state) != state)
    {
        if (match) api->log(mod, "Player manager layout: %s (%u players).", match->name, match->capacity);
        else api->log(mod, "Player manager layout unavailable: instruction signatures or required mod do not match.");
    }
    return match;
}
