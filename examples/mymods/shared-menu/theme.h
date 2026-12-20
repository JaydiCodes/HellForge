#pragma once
#include <algorithm>
#include <string>
#include "imgui.h"

namespace jdmenu
{
constexpr ImU32 text = IM_COL32(238, 240, 238, 255);
constexpr ImU32 accent = IM_COL32(250, 219, 67, 255);
constexpr ImU32 accentText = IM_COL32(255, 235, 147, 255);
constexpr ImU32 surface = IM_COL32(32, 38, 46, 255);
constexpr ImU32 selectedSurface = IM_COL32(63, 57, 34, 255);
constexpr ImU32 border = IM_COL32(82, 93, 104, 255);

inline std::string SettingName(const std::string& key)
{
    std::string name = key;
    std::replace(name.begin(), name.end(), '_', ' ');
    if (!name.empty() && name[0] >= 'a' && name[0] <= 'z') name[0] = static_cast<char>(name[0] - 'a' + 'A');
    return name;
}

void ApplyTheme(float scale);
void HoverHighlight(const char* label, bool enabled = true);
bool Button(const char* label, bool enabled, bool primary = false);

struct Theme
{
    explicit Theme(float scale);
    ~Theme();

private:
    const ImGuiStyle original;
};
}
