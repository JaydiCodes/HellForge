#include "frontend_internal.h"
#include "../../text/loadouts.h"
#include "../../text/upgrades.h"
#include <cstdio>
#include <cstring>
#include <vector>

namespace editorapp
{
size_t destroyerSelection;
uint32_t destroyerExtra;

enum class UpgradeIcon { Orbital, Eagle, Defensive, Support, Slot };
static constexpr ImU32 kOffensiveTint = IM_COL32(226, 94, 74, 255);
static constexpr ImU32 kSupportTint = IM_COL32(74, 172, 232, 255);
static constexpr ImU32 kDefensiveTint = IM_COL32(122, 188, 94, 255);
static constexpr struct {
    const char* name;
    const char* description;
    UpgradeIcon icon;
    const char* sprite;
    ImU32 tint;
    SmrUpgrade upgrade;
} kDestroyerUpgrades[] = {
    {SMR_TEXT_ORBITAL_NAME, SMR_TEXT_ORBITAL_DESCRIPTION,
        UpgradeIcon::Orbital, "Orbital Precision Strike", kOffensiveTint, SMR_UPGRADE_ORBITAL},
    {SMR_TEXT_EAGLE_NAME, SMR_TEXT_EAGLE_DESCRIPTION,
        UpgradeIcon::Eagle, "Eagle Airstrike", kOffensiveTint, SMR_UPGRADE_EAGLE},
    {SMR_TEXT_DEFENSIVE_NAME, SMR_TEXT_DEFENSIVE_DESCRIPTION,
        UpgradeIcon::Defensive, "A/G-16 Gatling Sentry", kDefensiveTint, SMR_UPGRADE_DEFENSIVE},
    {SMR_TEXT_SUPPORT_NAME, SMR_TEXT_SUPPORT_DESCRIPTION,
        UpgradeIcon::Support, "B-1 Supply Pack", kSupportTint, SMR_UPGRADE_SUPPORT},
    {SMR_TEXT_EXTRA_SLOT_NAME, SMR_TEXT_EXTRA_SLOT_DESCRIPTION,
        UpgradeIcon::Slot, nullptr, 0, SMR_UPGRADE_EXTRA_SLOT},
};

static void DrawUpgradeStats(SmrUpgrade upgrade, const SmrUpgradeTuning& tuning)
{
    if (upgrade == SMR_UPGRADE_ORBITAL)
        ImGui::TextWrapped(SMR_TEXT_ORBITAL_STATS, tuning.cooldown_percent);
    else if (upgrade == SMR_UPGRADE_EAGLE)
        ImGui::TextWrapped(SMR_TEXT_EAGLE_STATS,
            tuning.rearm_seconds, tuning.call_in_extra_seconds, tuning.cooldown_seconds);
    else if (upgrade == SMR_UPGRADE_EXTRA_SLOT)
    {
        ImGui::TextWrapped(SMR_TEXT_EXTRA_SLOT_STAT);
        ImGui::TextWrapped(SMR_TEXT_EXTRA_SLOT_COOLDOWNS,
            tuning.other_cooldown_percent);
        return;
    }
    else
        ImGui::TextWrapped(SMR_TEXT_DESTROYER_UNLIMITED_STATS,
            upgrade == SMR_UPGRADE_DEFENSIVE ? SMR_TEXT_DEFENSIVE_LOWER : SMR_TEXT_SUPPORT_LOWER, tuning.cooldown_percent);
    ImGui::TextWrapped(SMR_TEXT_DESTROYER_OTHER_COOLDOWNS,
        upgrade == SMR_UPGRADE_EAGLE ? "" : SMR_TEXT_DESTROYER_AND_REARM, tuning.other_cooldown_percent);
}

const char* UpgradeName(SmrUpgrade upgrade)
{
    for (const auto& choice : kDestroyerUpgrades)
        if (choice.upgrade == upgrade) return choice.name;
    return SMR_TEXT_DESTROYER_UPGRADE;
}

static bool DrawGameStratagemIcon(const char* sprite, ImU32 tint, ImVec2 center, float size)
{
    const auto icon = FindGameStratagemIcon(sprite);
    if (!icon.mask) return false;
    DrawGameIcon(icon, tint, center, size);
    return true;
}

static void DrawUpgradeIcon(UpgradeIcon icon, ImVec2 center, float scale)
{
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImU32 color = ImGui::GetColorU32(ImGuiCol_Text);
    const float stroke = 2 * scale;
    const auto p = [=](float x, float y) { return ImVec2(center.x + x * scale, center.y + y * scale); };
    const auto line = [&](float x1, float y1, float x2, float y2) { draw->AddLine(p(x1, y1), p(x2, y2), color, stroke); };
    switch (icon)
    {
    case UpgradeIcon::Orbital:
        draw->AddCircle(center, 10 * scale, color, 24, stroke);
        draw->AddCircleFilled(center, 2 * scale, color);
        line(-16, 0, -6, 0); line(6, 0, 16, 0);
        line(0, -16, 0, -6); line(0, 6, 0, 16);
        break;
    case UpgradeIcon::Eagle:
        draw->AddTriangleFilled(p(0, -15), p(16, 10), p(0, 4), color);
        draw->AddTriangleFilled(p(0, -15), p(0, 4), p(-16, 10), color);
        line(0, 4, 0, 15);
        break;
    case UpgradeIcon::Defensive:
    {
        const ImVec2 shield[] = {p(-12, -9), p(0, -14), p(12, -9), p(10, 6), p(0, 14), p(-10, 6)};
        draw->AddPolyline(shield, IM_ARRAYSIZE(shield), color, ImDrawFlags_Closed, stroke);
        break;
    }
    case UpgradeIcon::Support:
        draw->AddRect(p(-13, -10), p(13, 12), color, 2 * scale, 0, stroke);
        line(-5, -10, -5, -15); line(-5, -15, 5, -15); line(5, -15, 5, -10);
        line(-6, 1, 6, 1); line(0, -5, 0, 7);
        break;
    case UpgradeIcon::Slot:
        draw->AddRect(p(-13, -13), p(13, 13), color, 2 * scale, 0, stroke);
        line(-7, 0, 7, 0); line(0, -7, 0, 7);
        break;
    }
}

float DestroyerTileSide(float width)
{
    constexpr int count = IM_ARRAYSIZE(kDestroyerUpgrades) + 1;
    const float preferred = ImGui::GetFrameHeight() * 2.75f;
    const float fit = (width - (count - 1) * ImGui::GetStyle().ItemSpacing.x) / count;
    return preferred < fit ? preferred : fit;
}

static size_t DestroyerPicker(const SmrDestroyerStatus& upgrade, bool pending, float side)
{
    size_t preview = destroyerSelection;
    size_t hovered = IM_ARRAYSIZE(kDestroyerUpgrades);
    const bool previewOnly = BrowsingUpgrades() && !UpgradeDraftEditable();
    ImGui::TextUnformatted(SMR_TEXT_DESTROYER_CHOOSE);
    for (size_t i = 0; i < IM_ARRAYSIZE(kDestroyerUpgrades); ++i)
    {
        if (i) ImGui::SameLine();
        char label[48];
        snprintf(label, sizeof label, "##%s", kDestroyerUpgrades[i].name);
        const auto& choice = kDestroyerUpgrades[i];
        const bool enabled = (previewOnly || (upgrade.available && !upgrade.purchased && !pending)) &&
            SmrGetUpgradeTuning(choice.upgrade);
        ImGui::BeginDisabled(!enabled);
        if (UpgradeTile(label, side, choice.upgrade == upgrade.selected) && enabled)
        {
            if (previewOnly)
                destroyerSelection = preview = i;
            else
            {
                const SmrUpgrade selected = choice.upgrade == upgrade.selected ? SMR_UPGRADE_NONE : choice.upgrade;
                const uint32_t extra = selected == SMR_UPGRADE_EXTRA_SLOT ? destroyerExtra : 0;
                if (ChooseDestroyer(selected == SMR_UPGRADE_EXTRA_SLOT && !extra ? SMR_UPGRADE_NONE : selected, extra, 0))
                {
                    destroyerSelection = i;
                    preview = i;
                    if (selected != SMR_UPGRADE_EXTRA_SLOT) destroyerExtra = 0;
                }
            }
        }
        ImGui::EndDisabled();
        const ImVec2 min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
        const ImVec2 center((min.x + max.x) / 2, (min.y + max.y) / 2);
        if (!DrawGameStratagemIcon(choice.sprite, choice.tint, center, side * 0.76f))
            DrawUpgradeIcon(choice.icon, center, side / 52);
        if (ImGui::IsItemFocused()) preview = i;
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) hovered = i;
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip))
            ImGui::SetTooltip("%s", choice.name);
    }
    ImGui::SameLine();
    const bool canRemove = !pending && !upgrade.purchased && (upgrade.selected || destroyerExtra || destroyerSelection);
    ImGui::BeginDisabled(!canRemove);
    if (UpgradeTile(SMR_TEXT_CLEAR_TILE "##Clear destroyer", side, false) && canRemove &&
        ChooseDestroyer(SMR_UPGRADE_NONE, 0, 0))
    {
        destroyerSelection = 0;
        destroyerExtra = 0;
        preview = 0;
    }
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip))
        ImGui::SetTooltip(SMR_TEXT_DESTROYER_REMOVE);
    ImGui::Separator();
    return hovered < IM_ARRAYSIZE(kDestroyerUpgrades) ? hovered : preview;
}

static const char* VanillaStratagemIcon(uint32_t type)
{
    if (type == HF_STRATAGEM_HELLBOMB_BACKPACK) return "B-100 Portable Hellbomb";
    return type <= SMR_VANILLA_STRATAGEM_MAX ? SmrExtraName(type) : nullptr;
}

static void ExtraTile(const SmrExtraChoice& choice, ImU32 tint, float side, bool enabled)
{
    ImGui::PushID(static_cast<int>(choice.type));
    ImGui::BeginDisabled(!enabled);
    if (UpgradeTile("##Stratagem", side, UpgradeExtraSelected(choice)) && enabled &&
        ChooseDestroyer(SMR_UPGRADE_EXTRA_SLOT, choice.type, choice.stable_id))
        destroyerExtra = choice.type;
    ImGui::EndDisabled();
    if (ImGui::IsItemVisible())
    {
        const ImVec2 min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
        const ImVec2 center((min.x + max.x) / 2, (min.y + max.y) / 2);
        ImDrawList* draw = ImGui::GetWindowDrawList();
        const char* baseIcon = VanillaStratagemIcon(choice.base ? choice.base : choice.type);
        if (!DrawGameStratagemIcon(choice.icon, tint, center, side * 0.84f) &&
            !DrawGameStratagemIcon(baseIcon, tint, center, side * 0.84f))
        {
            const char* caption = choice.name;
            if (std::strncmp(caption, "Eagle ", 6) == 0) caption += 6;
            else if (std::strncmp(caption, "Orbital ", 8) == 0) caption += 8;
            const ImVec4 clip(min.x + 3, min.y + 3, max.x - 3, max.y - 3);
            const float wrap = clip.z - clip.x;
            const ImVec2 text = ImGui::CalcTextSize(caption, nullptr, false, wrap);
            const float y = center.y - text.y / 2;
            draw->AddText(ImGui::GetFont(), ImGui::GetFontSize(),
                ImVec2(center.x - text.x / 2, y > clip.y ? y : clip.y),
                ImGui::GetColorU32(tint), caption, nullptr, wrap, &clip);
        }
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip | ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("%s", choice.name);
    ImGui::PopID();
}

static bool MissingLoadoutExtra()
{
    if (!BrowsingUpgrades()) return false;
    const SmrDestroyerStatus status = UpgradeDestroyer();
    return status.selected == SMR_UPGRADE_EXTRA_SLOT && status.extra;
}

static bool ExtraPicker(bool enabled)
{
    static std::vector<SmrExtraChoice> choices;
    static std::vector<SmrExtraBrowseChoice> catalogue;
    size_t count;
    choices.resize(SMR_MAX_EXTRA_CHOICES);
    if (BrowsingUpgrades())
    {
        catalogue.resize(SMR_MAX_EXTRA_CHOICES);
        int ready;
        count = SmrExtraCatalogue(catalogue.data(), catalogue.size(), &ready);
        if (ready <= 0)
        {
            ImGui::TextWrapped("%s", ready < 0 ? SMR_TEXT_LOADOUTS_EXTRA_UNAVAILABLE : SMR_TEXT_LOADOUTS_EXTRA_LOADING);
            if (ready < 0 && ShopButton(SMR_TEXT_LOADOUTS_RETRY, true)) SmrRequestExtraCatalogue();
            return false;
        }
        for (size_t i = 0; i < count; ++i)
        {
            const auto& item = catalogue[i];
            choices[i] = {item.type, item.name, item.category, item.stable_id, item.base,
                item.icon[0] ? item.icon : nullptr};
        }
    }
    else count = SmrExtraChoices(choices.data(), choices.size());
    choices.resize(count);
    if (!count)
    {
        ImGui::TextDisabled(SMR_TEXT_EXTRA_SLOT_NO_CHOICES);
        if (MissingLoadoutExtra()) ImGui::TextWrapped(SMR_TEXT_LOADOUTS_EXTRA_SELECTED_UNAVAILABLE);
        return false;
    }
    static constexpr struct { uint32_t category; const char* name; ImU32 tint; } groups[] = {
        {HF_CATEGORY_OFFENSIVE, SMR_TEXT_CATEGORY_OFFENSIVE, kOffensiveTint},
        {HF_CATEGORY_SUPPLY, SMR_TEXT_CATEGORY_SUPPORT, kSupportTint},
        {HF_CATEGORY_DEFENSIVE, SMR_TEXT_CATEGORY_DEFENSIVE, kDefensiveTint},
        {HF_CATEGORY_SPECIAL, SMR_TEXT_CATEGORY_SPECIAL, IM_COL32(214, 186, 110, 255)},
    };
    const ImGuiStyle& style = ImGui::GetStyle();
    const float side = ImGui::GetFrameHeight() * 2.5f, gap = style.ItemSpacing.x;
    const float preferred = 8 * side + 7 * gap + 2 * style.WindowPadding.x + style.ScrollbarSize;
    const float limit = ImGui::GetContentRegionAvail().x;
    ImGui::TextUnformatted(SMR_TEXT_EXTRA_SLOT_CHOOSE);
    const float remaining = ImGui::GetContentRegionAvail().y;
    const float gridHeight = remaining < 100 ? 100 : remaining;
    if (ImGui::BeginChild("Extra stratagem grid", ImVec2(preferred < limit ? preferred : limit, gridHeight),
        ImGuiChildFlags_Borders))
    {
        const int fit = static_cast<int>((ImGui::GetContentRegionAvail().x + gap) / (side + gap));
        const int columns = fit > 0 ? fit : 1;
        for (const auto& group : groups)
        {
            int column = 0;
            for (size_t i = 0; i < count; ++i)
            {
                const auto& choice = choices[i];
                if (choice.category != group.category) continue;
                if (!column)
                {
                    ImGui::PushStyleColor(ImGuiCol_Text, group.tint);
                    ImGui::SeparatorText(group.name);
                    ImGui::PopStyleColor();
                }
                if (column++ % columns) ImGui::SameLine();
                ExtraTile(choice, group.tint, side, enabled);
            }
        }
    }
    ImGui::EndChild();
    for (size_t i = 0; i < count; ++i)
        if (UpgradeExtraSelected(choices[i]))
        {
            ImGui::TextWrapped(SMR_TEXT_EXTRA_SLOT_SELECTED, choices[i].name);
            return true;
        }
    if (MissingLoadoutExtra()) ImGui::TextWrapped(SMR_TEXT_LOADOUTS_EXTRA_SELECTED_UNAVAILABLE);
    else ImGui::TextDisabled(SMR_TEXT_EXTRA_SLOT_NOT_SELECTED);
    return false;
}

void DestroyerPanel(SmrDestroyerStatus upgrade, bool pending, float tileSide)
{
    if (upgrade.purchased)
    {
        ImGui::TextWrapped(SMR_TEXT_PURCHASED_NEXT_MISSION, UpgradeName(upgrade.purchased));
        if (upgrade.purchased == SMR_UPGRADE_EXTRA_SLOT && upgrade.extra_name[0])
            ImGui::TextWrapped(SMR_TEXT_EXTRA_STRATAGEM_FORMAT, upgrade.extra_name);
    }
    else if (upgrade.selected)
        ImGui::TextWrapped(BrowsingUpgrades() ? SMR_TEXT_LOADOUTS_SELECTED : SMR_TEXT_SELECTED_FOR_PURCHASE,
            UpgradeName(upgrade.selected));
    else ImGui::TextDisabled(SMR_TEXT_DESTROYER_NOT_SELECTED);
    ImGui::Separator();
    const size_t preview = DestroyerPicker(upgrade, pending, tileSide);
    upgrade = UpgradeDestroyer();
    if (!ImGui::BeginChild("Destroyer description", ImVec2(0, 0), ImGuiChildFlags_Borders))
    {
        ImGui::EndChild();
        return;
    }
    const auto& choice = kDestroyerUpgrades[preview];
    const SmrUpgradeTuning* tuning = SmrGetUpgradeTuning(choice.upgrade);
    const bool extraSlot = choice.upgrade == SMR_UPGRADE_EXTRA_SLOT;
    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kAccentText), "%s", choice.name);
    if (tuning)
    {
        if (UpgradeStatsToggle(upgradeDetailViews.destroyer)) DrawUpgradeStats(choice.upgrade, *tuning);
        else ImGui::TextWrapped("%s", choice.description);
    }
    else if (extraSlot)
        ImGui::TextWrapped(SMR_TEXT_EXTRA_SLOT_DISABLED);
    else ImGui::TextWrapped(SMR_TEXT_DESTROYER_DISABLED);
    ImGui::Separator();
    if (tuning && !upgrade.purchased)
    {
        if (!upgrade.available && !BrowsingUpgrades()) ImGui::TextDisabled(SMR_TEXT_UPGRADE_SELECTION_UNAVAILABLE);
        else
        {
            ImGui::TextUnformatted(SMR_TEXT_COST);
            ImGui::SameLine();
            UpgradeCostValues(tuning->price, upgrade.balance);
            if (extraSlot)
            {
                ExtraPicker(upgrade.available && !pending);
            }
        }
    }
    ImGui::EndChild();
}

void DestroyerActions(bool pending)
{
    const SmrDestroyerStatus upgrade = SmrDestroyer(mod);
    if (ShopButton(SMR_TEXT_REVIEW_PURCHASE, upgrade.selected && !pending, true))
        checkoutPanel = CheckoutPanel::Purchase;
}
}
