#pragma once
#include "hellforge_mod.h"

// Initialize once during mod loading. Opened, Draw and SetKey run on the host's UI thread.
// Draw requires the host's active ImGui window.
int UnbalanceMenuInit(const HfApi* api, HfMod* mod);
void UnbalanceMenuOpened();
void UnbalanceMenuDraw();
unsigned UnbalanceMenuKey();
const char* UnbalanceMenuKeyLabel();
int UnbalanceMenuSetKey(unsigned key);
