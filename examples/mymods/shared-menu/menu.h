#pragma once
#include <stddef.h>
#include "hellforge_mod.h"

namespace jdmenu
{
using Draw = void (*)();
using Opened = void (*)();
using Start = int (*)(const HfApi*, HfMod*);

int Initialize(const HfApi* api, HfMod* mod, const char* id, const char* name,
    Draw draw, Opened opened, Start start);
size_t Count();
const char* Id(size_t index);
const char* Name(size_t index);
bool CompatibilityWarning();
void Open(size_t index);
void DrawSettings(size_t index);
}
