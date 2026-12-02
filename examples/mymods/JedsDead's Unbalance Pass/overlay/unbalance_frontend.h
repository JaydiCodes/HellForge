#pragma once
#include <atomic>
#include "unbalance_pass.h"

extern std::atomic<unsigned> hf_overlay_hotkey;
extern const char* hf_overlay_key_label;
inline bool CanOpenOverlay(const HfApi* api, HfMod* mod)
{
    const uint32_t state = api->game_state(mod);
    return state == HF_STATE_SHIP || state == HF_STATE_MISSION;
}
inline int InitOverlayGameplay(const HfApi* api, HfMod* mod) { return UnbalanceInit(api, mod); }
