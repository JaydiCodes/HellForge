#include "frontend_internal.h"
#include <algorithm>
#include <cfloat>

namespace editorapp
{
static constexpr struct {
    ImGuiCol slot;
    ImU32 color;
} kShopPalette[] = {
    {ImGuiCol_Text, kText},
    {ImGuiCol_TextDisabled, IM_COL32(164, 175, 185, 255)},
    {ImGuiCol_WindowBg, IM_COL32(15, 19, 25, 239)},
    {ImGuiCol_ChildBg, IM_COL32(10, 13, 18, 90)},
    {ImGuiCol_PopupBg, IM_COL32(22, 27, 33, 250)},
    {ImGuiCol_Border, kBorder},
    {ImGuiCol_FrameBg, IM_COL32(23, 28, 34, 255)},
    {ImGuiCol_FrameBgHovered, kSurface},
    {ImGuiCol_FrameBgActive, kSelectedSurface},
    {ImGuiCol_TitleBg, kSurface},
    {ImGuiCol_TitleBgActive, kSurface},
    {ImGuiCol_TitleBgCollapsed, kSurface},
    {ImGuiCol_Button, kSurface},
    {ImGuiCol_ButtonHovered, kSurface},
    {ImGuiCol_ButtonActive, kSelectedSurface},
    {ImGuiCol_Header, kSelectedSurface},
    {ImGuiCol_HeaderHovered, IM_COL32(51, 59, 68, 255)},
    {ImGuiCol_HeaderActive, kSelectedSurface},
    {ImGuiCol_Tab, kSurface},
    {ImGuiCol_TabHovered, IM_COL32(51, 59, 68, 255)},
    {ImGuiCol_TabSelected, kSelectedSurface},
    {ImGuiCol_TabSelectedOverline, kAccent},
    {ImGuiCol_TabDimmed, kSurface},
    {ImGuiCol_TabDimmedSelected, kSelectedSurface},
    {ImGuiCol_TabDimmedSelectedOverline, kAccent},
    {ImGuiCol_Separator, kBorder},
    {ImGuiCol_ScrollbarBg, IM_COL32(9, 13, 18, 130)},
    {ImGuiCol_ScrollbarGrab, IM_COL32(89, 102, 112, 255)},
    {ImGuiCol_ScrollbarGrabHovered, IM_COL32(118, 130, 139, 255)},
    {ImGuiCol_ScrollbarGrabActive, kAccentText},
    {ImGuiCol_TextSelectedBg, IM_COL32(154, 128, 43, 130)},
    {ImGuiCol_NavCursor, kAccentText},
};

ShopTheme::ShopTheme() : originalStyle(ImGui::GetStyle())
{
    auto& style = ImGui::GetStyle();
    if (UiScale() != 1.0f)
    {
        style.ScaleAllSizes(UiScale());
        style.MouseCursorScale = originalStyle.MouseCursorScale;
    }
    for (const auto& entry : kShopPalette) style.Colors[entry.slot] = ImGui::ColorConvertU32ToFloat4(entry.color);
    style.WindowBorderSize = style.FrameBorderSize = 1.0f;
    style.WindowRounding = style.FrameRounding = style.ScrollbarRounding = style.TabRounding = 0.0f;
}

ShopTheme::~ShopTheme()
{
    ImGui::GetStyle() = originalStyle;
}

static float AnimateHighlight(float progress, bool on, float seconds)
{
    const float step = ImGui::GetIO().DeltaTime / seconds;
    return std::clamp(progress + (on ? step : -step), 0.0f, 1.0f);
}

void HoverHighlight(const char* label, bool enabled)
{
    ImGui::PushID(label);
    const ImGuiID key = ImGui::GetID("##hover-fade");
    ImGui::PopID();
    ImGuiStorage* storage = ImGui::GetStateStorage();
    const float previous = storage->GetFloat(key);
    const bool hovered = ImGui::IsItemHovered(ImGuiHoveredFlags_NoNavOverride);
    const float fade = enabled ? AnimateHighlight(previous, hovered, 0.12f) : 0.0f;
    if (fade != previous) storage->SetFloat(key, fade);
    if (fade <= 0 || !ImGui::IsItemVisible()) return;
    const ImVec2 min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(min, max, ImGui::GetColorU32(kAccent, fade * 0.10f));
    draw->AddRect(min, max, ImGui::GetColorU32(kAccent, fade * 0.65f));
}

bool ShopButton(const char* label, bool enabled, bool primary)
{
    ImGui::BeginDisabled(!enabled);
    if (primary)
    {
        ImGui::PushStyleColor(ImGuiCol_Text, kAccentText);
        ImGui::PushStyleColor(ImGuiCol_Border, IM_COL32(143, 125, 60, 255));
    }
    const bool pressed = ImGui::Button(label);
    if (primary) ImGui::PopStyleColor(2);
    HoverHighlight(label, enabled);
    ImGui::EndDisabled();
    return enabled && pressed;
}

bool CompactSettingsTabs(std::initializer_list<const char*> labels)
{
    const auto& style = ImGui::GetStyle();
    float width = labels.size() > 0 ? (labels.size() - 1) * style.ItemInnerSpacing.x : 0;
    for (const char* label : labels) width += ImGui::CalcTextSize(label).x + 2 * style.FramePadding.x;
    return width > ImGui::GetContentRegionAvail().x;
}

std::string SettingsTabLabel(const char* label, const char* compact, bool useCompact)
{
    return std::string(useCompact ? compact : label) + "###" + label;
}

std::string WrapLabel(std::string text, float width)
{
    std::string wrapped;
    const char* cursor = text.c_str();
    const char* end = cursor + text.size();
    ImFont* font = ImGui::GetFont();
    const float scale = ImGui::GetFontSize() / font->FontSize;
    while (cursor < end)
    {
        const char* lineEnd = std::find(cursor, end, '\n');
        const char* split = font->CalcWordWrapPositionA(scale, cursor, lineEnd, std::max(width, 1.0f));
        while (split < lineEnd && (static_cast<unsigned char>(*split) & 0xC0) == 0x80) ++split;
        wrapped.append(cursor, split);
        if (split < lineEnd)
        {
            wrapped += '\n';
            while (split < lineEnd && (*split == ' ' || *split == '\t')) ++split;
        }
        else if (lineEnd < end)
        {
            wrapped += '\n';
            ++split;
        }
        cursor = split;
    }
    return wrapped;
}

bool BeginLoadoutPicker(const char* button, const char* popup, const char* search, ImGuiTextFilter& filter, bool enabled)
{
    if (ShopButton(button, enabled))
    {
        filter.Clear();
        ImGui::OpenPopup(popup);
    }
    if (!enabled)
    {
        if (ImGui::BeginPopup(popup))
        {
            ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }
        return false;
    }
    ImGui::SetNextWindowSizeConstraints(ImVec2(UiPixels(310), 0), ImVec2(FLT_MAX, UiPixels(350)));
    if (!ImGui::BeginPopup(popup)) return false;
    filter.Draw(search);
    return true;
}

bool UpgradeStatsToggle(bool& showStats)
{
    if (ShopButton(showStats ? SMR_TEXT_HIDE_STATS "###UpgradeStats" : SMR_TEXT_SHOW_STATS "###UpgradeStats", true))
        showStats = !showStats;
    return showStats;
}

bool UpgradeTile(const char* label, float side, bool selected, TileIcon icon)
{
    if (selected)
    {
        ImGui::PushStyleColor(ImGuiCol_Button, kSelectedSurface);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, kSelectedSurface);
    }
    if (icon.mask) ImGui::PushStyleColor(ImGuiCol_Text, 0u);
    const bool pressed = ImGui::Button(label, ImVec2(side, side));
    if (icon.mask) ImGui::PopStyleColor();
    if (selected) ImGui::PopStyleColor(2);
    if (icon.mask && ImGui::IsItemVisible())
    {
        const ImVec2 min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
        DrawGameIcon(icon, kAccentText, ImVec2((min.x + max.x) / 2, (min.y + max.y) / 2), side * 0.76f);
    }
    HoverHighlight(label);
    if ((selected || pressed) && ImGui::IsItemVisible())
        ImGui::GetWindowDrawList()->AddRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(),
            ImGui::GetColorU32(kAccent), 0.0f, 0, UiPixels(1.5f));
    return pressed;
}

const char* const kCurrencyIcons[CURRENCY_COUNT] = {
    "Requisition_Slip.png", "Common_Sample_Icon.png", "Rare_Sample_Icon.png",
    "Super_Sample_Icon.png", "Forge_Credit.png",
};

std::string Amount(unsigned amount, const char* name)
{
    std::string text = std::to_string(amount) + " " + name;
    if (amount == 1 && text.back() == 's') text.pop_back();
    return text;
}

static ImU32 CurrencyColor(size_t currency)
{
    static constexpr ImU32 colors[CURRENCY_COUNT] = {
        IM_COL32(226, 190, 96, 255), IM_COL32(137, 194, 109, 255), IM_COL32(101, 172, 226, 255),
        IM_COL32(221, 130, 102, 255), IM_COL32(180, 145, 224, 255),
    };
    return colors[currency];
}

void DrawCurrencyGraphic(size_t currency, ImVec2 min, float side)
{
    const float scale = side / 16.0f;
    const auto point = [=](float x, float y) { return ImVec2(min.x + x * scale, min.y + y * scale); };
    const icons::Icon* icon = icons::Texture() ? icons::Find(icons::MOD, kCurrencyIcons[currency]) : nullptr;
    if (icon)
    {
        DrawIconLayer(*icon, IM_COL32_WHITE, point(8, 8), side);
        return;
    }
    const ImU32 color = ImGui::GetColorU32(CurrencyColor(currency));
    const ImU32 outline = ImGui::GetColorU32(IM_COL32(20, 24, 29, 255));
    ImDrawList* draw = ImGui::GetWindowDrawList();
    if (currency == REQUISITION_SLIPS)
    {
        draw->AddRectFilled(point(1, 3), point(15, 13), color, 2.0f * scale);
        draw->AddRect(point(1, 3), point(15, 13), outline, 2.0f * scale, 0, scale);
        draw->AddLine(point(4, 7), point(12, 7), outline, scale);
        draw->AddLine(point(4, 10), point(12, 10), outline, scale);
    }
    else if (currency == FORGE_CREDITS)
    {
        draw->AddCircleFilled(point(8, 8), 7.0f * scale, color);
        draw->AddCircle(point(8, 8), 7.0f * scale, outline, 0, scale);
        draw->AddNgonFilled(point(8, 8), 3.0f * scale, outline, 4);
    }
    else
    {
        draw->AddRectFilled(point(5, 1), point(11, 4), outline);
        draw->AddRectFilled(point(3, 4), point(13, 15), color, 3.0f * scale);
        draw->AddRect(point(3, 4), point(13, 15), outline, 3.0f * scale, 0, scale);
        draw->AddLine(point(5, 10), point(11, 10), outline, scale);
    }
}

void DrawCurrencyIcon(size_t currency, const char* detail)
{
    const float side = UiPixels(kCurrencyIconSize);
    DrawCurrencyGraphic(currency, ImGui::GetCursorScreenPos(), side);
    ImGui::Dummy(ImVec2(side, side));
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip))
        ImGui::SetTooltip("%s: %s", kCurrencies[currency].name, detail);
    ImGui::SameLine(0.0f, ImGui::GetStyle().ItemInnerSpacing.x);
}

void DrawCurrencyAmount(size_t currency, uint64_t amount)
{
    DrawCurrencyIcon(currency);
    ImGui::Text("%llu", static_cast<unsigned long long>(amount));
}

static void CostValues(uint64_t requisition, bool requisitionReady, const unsigned price[CURRENCY_COUNT],
    const unsigned balance[CURRENCY_COUNT], bool stacked, bool alignCosts)
{
    float costWidth = 0;
    if (alignCosts)
        for (size_t i : kUpgradeCurrencies)
        {
            const uint64_t cost = i == REQUISITION_SLIPS ? requisition : price[i];
            if (cost) costWidth = std::max(costWidth, ImGui::CalcTextSize(std::to_string(cost).c_str()).x);
        }
    bool first = true;
    for (size_t i : kUpgradeCurrencies)
    {
        const uint64_t cost = i == REQUISITION_SLIPS ? requisition : price[i];
        if (!cost) continue;
        if (!first && !stacked) ImGui::SameLine(0.0f, ImGui::GetStyle().ItemSpacing.x);
        DrawCurrencyIcon(i, SMR_TEXT_COST_WALLET_BALANCE);
        if (alignCosts)
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + costWidth - ImGui::CalcTextSize(std::to_string(cost).c_str()).x);
        const bool unavailable = i == REQUISITION_SLIPS && !requisitionReady;
        const bool warning = unavailable || balance[i] < cost;
        if (warning) ImGui::PushStyleColor(ImGuiCol_Text, kWarning);
        if (unavailable) ImGui::Text("%llu / %s", static_cast<unsigned long long>(cost), SMR_TEXT_BALANCE_UNAVAILABLE);
        else ImGui::Text("%llu / %u", static_cast<unsigned long long>(cost), balance[i]);
        if (warning) ImGui::PopStyleColor();
        first = false;
    }
    if (first) ImGui::TextUnformatted(SMR_TEXT_NO_CHARGE);
}

void UpgradeCostValues(const unsigned price[CURRENCY_COUNT], const unsigned balance[CURRENCY_COUNT], bool stacked)
{
    CostValues(price[REQUISITION_SLIPS], true, price, balance, stacked, false);
}

void CheckoutCostValues(uint64_t requisition, bool requisitionReady,
    const unsigned price[CURRENCY_COUNT], const unsigned balance[CURRENCY_COUNT])
{
    CostValues(requisition, requisitionReady, price, balance, true, true);
}

void DrawIconLayer(const icons::Icon& icon, ImU32 color, ImVec2 center, float size)
{
    const float fit = size / (icon.width > icon.height ? icon.width : icon.height);
    const float x = icon.width * fit / 2, y = icon.height * fit / 2;
    ImGui::GetWindowDrawList()->AddImage(icons::Texture(),
        ImVec2(center.x - x, center.y - y), ImVec2(center.x + x, center.y + y),
        icon.uv0, icon.uv1, ImGui::GetColorU32(color));
}

TileIcon FindGameStratagemIcon(const char* sprite)
{
    if (!sprite || !icons::Texture()) return {};
    const auto* mask = icons::Find(icons::STRATAGEM, sprite);
    const auto* white = icons::Find(icons::STRATAGEM_WHITE, sprite);
    return mask && white ? TileIcon{mask, white} : TileIcon{};
}

void DrawGameIcon(TileIcon icon, ImU32 tint, ImVec2 center, float size)
{
    DrawIconLayer(*icon.mask, tint, center, size);
    if (icon.white) DrawIconLayer(*icon.white, IM_COL32(255, 255, 238, 255), center, size);
}

void DrawAutoStimIndicator(ImDrawList* draw, ImVec2 min, float side, float cooldownProgress, float alpha)
{
    if (!draw || side <= 0) return;
    cooldownProgress = std::clamp(cooldownProgress, 0.0f, 1.0f);
    alpha = std::clamp(alpha, 0.0f, 1.0f);
    const ImVec2 max(min.x + side, min.y + side);
    draw->AddRectFilled(min, max, ImGui::GetColorU32(IM_COL32(13, 17, 22, 238), alpha), side * 0.08f);
    if (cooldownProgress > 0)
    {
        const float inset = side * (2.0f / kAutoStimSquareSize);
        const float fillTop = max.y - inset - (side - 2 * inset) * cooldownProgress;
        draw->AddRectFilled(ImVec2(min.x + inset, fillTop), ImVec2(max.x - inset, max.y - inset),
            ImGui::GetColorU32(kAccent, alpha * 0.5f));
    }

    const PerkIcon& perk = kPerkIcons[SMR_PERK_AUTO_STIM];
    const icons::Icon* icon = perk.sprite && icons::Texture() ? icons::Find(perk.kind, perk.sprite) : nullptr;
    if (icon)
    {
        const float fit = side * 0.66f / std::max(icon->width, icon->height);
        const float halfWidth = icon->width * fit * 0.5f, halfHeight = icon->height * fit * 0.5f;
        const ImVec2 center(min.x + side * 0.5f, min.y + side * 0.5f);
        draw->AddImage(icons::Texture(), ImVec2(center.x - halfWidth, center.y - halfHeight),
            ImVec2(center.x + halfWidth, center.y + halfHeight), icon->uv0, icon->uv1,
            ImGui::GetColorU32(IM_COL32_WHITE, alpha));
    }
    else
    {
        const float scale = side / 40.0f;
        const auto point = [=](float x, float y) { return ImVec2(min.x + x * scale, min.y + y * scale); };
        const ImVec2 start = point(13, 27), end = point(27, 13);
        draw->AddLine(start, end, ImGui::GetColorU32(IM_COL32(13, 17, 22, 255), alpha), 9.0f * scale);
        draw->AddLine(start, end, ImGui::GetColorU32(kAccentText, alpha), 5.0f * scale);
        draw->AddLine(point(10, 30), point(14, 26), ImGui::GetColorU32(kAccentText, alpha), 2.0f * scale);
        draw->AddLine(point(26, 14), point(30, 10), ImGui::GetColorU32(kAccentText, alpha), 2.0f * scale);
        draw->AddLine(point(19, 21), point(23, 25), ImGui::GetColorU32(kText, alpha), 1.5f * scale);
    }
    draw->AddRect(min, max, ImGui::GetColorU32(kAccentText, alpha), side * 0.08f, 0,
        std::max(1.0f, side / kAutoStimSquareSize * 1.5f));
}
}
