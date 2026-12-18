static int CompatModLoaded(HfMod* mod, const char* id)
{
    const HfApi* api = HF_API(mod);
    if (api->size < offsetof(HfApi, mods) + sizeof api->mods || !api->mods) return 0;
    for (uint32_t index = 0;; ++index)
    {
        HfModInfo info = {0};
        info.size = sizeof info;
        if (!api->mods(mod, index, &info)) return 0;
        if (info.loaded && info.id && !strcmp(info.id, id)) return 1;
    }
}
