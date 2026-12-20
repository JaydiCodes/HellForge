#include "theme.h"
#include <algorithm>

namespace jdmenu
{
void ApplyTheme(float scale)
{
    static constexpr struct { ImGuiCol slot; ImU32 color; } palette[] = {
        {ImGuiCol_Text, text},
        {ImGuiCol_TextDisabled, IM_COL32(164, 175, 185, 255)},
        {ImGuiCol_WindowBg, IM_COL32(15, 19, 25, 239)},
        {ImGuiCol_ChildBg, IM_COL32(10, 13, 18, 90)},
        {ImGuiCol_PopupBg, IM_COL32(22, 27, 33, 250)},
        {ImGuiCol_Border, border},
        {ImGuiCol_FrameBg, IM_COL32(23, 28, 34, 255)},
        {ImGuiCol_FrameBgHovered, surface},
        {ImGuiCol_FrameBgActive, selectedSurface},
        {ImGuiCol_TitleBg, surface},
        {ImGuiCol_TitleBgActive, surface},
        {ImGuiCol_TitleBgCollapsed, surface},
        {ImGuiCol_Button, surface},
        {ImGuiCol_ButtonHovered, surface},
        {ImGuiCol_ButtonActive, selectedSurface},
        {ImGuiCol_Header, selectedSurface},
        {ImGuiCol_HeaderHovered, IM_COL32(51, 59, 68, 255)},
        {ImGuiCol_HeaderActive, selectedSurface},
        {ImGuiCol_Tab, surface},
        {ImGuiCol_TabHovered, IM_COL32(51, 59, 68, 255)},
        {ImGuiCol_TabSelected, selectedSurface},
        {ImGuiCol_TabSelectedOverline, accent},
        {ImGuiCol_TabDimmed, surface},
        {ImGuiCol_TabDimmedSelected, selectedSurface},
        {ImGuiCol_TabDimmedSelectedOverline, accent},
        {ImGuiCol_Separator, border},
        {ImGuiCol_ScrollbarBg, IM_COL32(9, 13, 18, 130)},
        {ImGuiCol_ScrollbarGrab, IM_COL32(89, 102, 112, 255)},
        {ImGuiCol_ScrollbarGrabHovered, IM_COL32(118, 130, 139, 255)},
        {ImGuiCol_ScrollbarGrabActive, accentText},
        {ImGuiCol_TextSelectedBg, IM_COL32(154, 128, 43, 130)},
        {ImGuiCol_NavCursor, accentText},
    };
    auto& style = ImGui::GetStyle();
    const float cursorScale = style.MouseCursorScale;
    if (scale != 1.0f)
    {
        style.ScaleAllSizes(scale);
        style.MouseCursorScale = cursorScale;
    }
    for (const auto& entry : palette) style.Colors[entry.slot] = ImGui::ColorConvertU32ToFloat4(entry.color);
    style.WindowBorderSize = style.FrameBorderSize = 1.0f;
    style.WindowRounding = style.FrameRounding = style.ScrollbarRounding = style.TabRounding = 0.0f;
}

Theme::Theme(float scale) : original(ImGui::GetStyle()) { ApplyTheme(scale); }
Theme::~Theme() { ImGui::GetStyle() = original; }

void HoverHighlight(const char* label, bool enabled)
{
    ImGui::PushID(label);
    const ImGuiID key = ImGui::GetID("##hover-fade");
    ImGui::PopID();
    ImGuiStorage* storage = ImGui::GetStateStorage();
    const float previous = storage->GetFloat(key);
    const bool hovered = ImGui::IsItemHovered(ImGuiHoveredFlags_NoNavOverride);
    const float step = ImGui::GetIO().DeltaTime / 0.12f;
    const float fade = enabled ? std::clamp(previous + (hovered ? step : -step), 0.0f, 1.0f) : 0.0f;
    if (fade != previous) storage->SetFloat(key, fade);
    if (fade <= 0 || !ImGui::IsItemVisible()) return;
    const ImVec2 min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(min, max, ImGui::GetColorU32(accent, fade * 0.10f));
    draw->AddRect(min, max, ImGui::GetColorU32(accent, fade * 0.65f));
}

bool Button(const char* label, bool enabled, bool primary)
{
    ImGui::BeginDisabled(!enabled);
    if (primary)
    {
        ImGui::PushStyleColor(ImGuiCol_Text, accentText);
        ImGui::PushStyleColor(ImGuiCol_Border, IM_COL32(143, 125, 60, 255));
    }
    const bool pressed = ImGui::Button(label);
    if (primary) ImGui::PopStyleColor(2);
    HoverHighlight(label, enabled);
    ImGui::EndDisabled();
    return enabled && pressed;
}
}
