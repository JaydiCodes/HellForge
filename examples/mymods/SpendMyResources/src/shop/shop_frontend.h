#pragma once
#include "shop.h"
#include <atomic>
#include <windows.h>

#define HF_OVERLAY_BUTTON_INPUT
namespace editorapp
{
bool OverlayButtonInput(UINT message, LPARAM position, bool active);
}

extern std::atomic<unsigned> hf_overlay_hotkey;
extern const char* hf_overlay_key_label;
inline bool CanOpenOverlay(const HfApi* api, HfMod* mod)
{
    return api->game_state(mod) == HF_STATE_SHIP && !SmrConfigAttention()[0];
}
inline int InitOverlayGameplay(const HfApi* api, HfMod* mod) { return SmrInit(api, mod); }
