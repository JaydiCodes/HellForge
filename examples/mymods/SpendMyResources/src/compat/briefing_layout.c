enum { READY_CARD = 0x53A78, BRIEFING_CARD_CHECK = 0x146DA08 };

typedef struct BriefingLayout {
    const char* name;
    const char* mod_id;
    const char* signature;
    uintptr_t card_offset;
} BriefingLayout;

static const BriefingLayout kBriefingLayouts[] = {
    {"original", NULL, "48 8D 8B 78 3A 05 00 49 8B D7 E8 39 E8 42 00", READY_CARD},
    {"Complex Operations", "cowboybingus.complex-operations",
        "48 8D 8B A8 89 27 00 49 8B D7 E8 39 E8 42 00", 0x2789A8}
};

static const BriefingLayout* FindBriefingLayout(HfMod* mod, uintptr_t game)
{
    const HfApi* api = HF_API(mod);
    if (!game) return NULL;
    for (size_t i = 0; i < sizeof kBriefingLayouts / sizeof kBriefingLayouts[0]; ++i)
    {
        const BriefingLayout* layout = &kBriefingLayouts[i];
        if (api->code_matches(game + BRIEFING_CARD_CHECK, layout->signature) &&
            (!layout->mod_id || CompatModLoaded(mod, layout->mod_id)))
            return layout;
    }
    return NULL;
}
