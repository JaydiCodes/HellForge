#pragma once
#include "shop.h"
#include <atomic>

extern std::atomic<unsigned> hf_overlay_hotkey;
extern const char* hf_overlay_key_label;
inline bool CanOpenOverlay(const HfApi* api, HfMod* mod)
{
    const auto state = api->game_state(mod);
    return (state == HF_STATE_SHIP || state == HF_STATE_MISSION) && !SmrConfigAttention()[0];
}
#ifdef JD_MENU_SHARED
inline int InitOverlayGameplay(const HfApi*, HfMod*) { return 0; }
#else
inline int InitOverlayGameplay(const HfApi* api, HfMod* mod) { return SmrInit(api, mod); }
#endif
