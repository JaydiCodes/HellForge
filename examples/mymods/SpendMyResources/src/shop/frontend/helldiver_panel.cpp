#include "frontend_internal.h"
#include "../../text/loadouts.h"
#include "../../text/upgrades.h"

namespace editorapp
{
SmrHelldiverPerk helldiverSelection = SMR_PERK_PRIMARY_TRADEOFF;
const char* const kHelldiverTiers[SMR_TIER_COUNT] = {SMR_TEXT_TIER_PLUS, SMR_TEXT_TIER_ELITE, SMR_TEXT_TIER_SUPER};
static constexpr struct {
    const char* name;
    const char* description;
} kPerks[SMR_PERK_COUNT] = {
    {SMR_TEXT_PERK_NONE, ""},
    {SMR_TEXT_PRIMARY_AMMO_NAME, SMR_TEXT_PRIMARY_AMMO_DESCRIPTION},
    {SMR_TEXT_SECONDARY_AMMO_NAME, SMR_TEXT_SECONDARY_AMMO_DESCRIPTION},
    {SMR_TEXT_GRENADE_KIT_NAME, SMR_TEXT_GRENADE_KIT_DESCRIPTION},
    {SMR_TEXT_ARMORED_NAME, SMR_TEXT_ARMORED_DESCRIPTION},
    {SMR_TEXT_SPRINTER_NAME, SMR_TEXT_SPRINTER_DESCRIPTION},
    {SMR_TEXT_ENDURANCE_NAME, SMR_TEXT_ENDURANCE_DESCRIPTION},
    {SMR_TEXT_AUTO_STIM_NAME, SMR_TEXT_AUTO_STIM_DESCRIPTION},
    {SMR_TEXT_FIELD_MEDIC_NAME, SMR_TEXT_FIELD_MEDIC_DESCRIPTION},
    {SMR_TEXT_HELLNAUT_NAME, SMR_TEXT_HELLNAUT_DESCRIPTION},
};
const PerkIcon kPerkIcons[SMR_PERK_COUNT] = {
    {icons::WEAPON, nullptr, ""},
    {icons::WEAPON, "P-2 Peacemaker", SMR_TEXT_PRIMARY_AMMO_TILE},
    {icons::WEAPON, "AR-23 Liberator", SMR_TEXT_SECONDARY_AMMO_TILE},
    {icons::THROWABLE, "G-6 Frag", SMR_TEXT_GRENADE_KIT_TILE},
    {icons::PASSIVE, "EXTRA PADDING", SMR_TEXT_ARMORED_TILE},
    {icons::BOOSTER, "Dead Sprint", SMR_TEXT_SPRINTER_TILE},
    {icons::BOOSTER, "Stamina Enhancement", SMR_TEXT_ENDURANCE_TILE},
    {icons::BOOSTER, "Experimental Infusion", SMR_TEXT_AUTO_STIM_TILE},
    {icons::PASSIVE, "MED-KIT", SMR_TEXT_FIELD_MEDIC_TILE},
    {icons::PASSIVE, "FORTIFIED", SMR_TEXT_HELLNAUT_TILE},
};

const char* PerkName(SmrHelldiverPerk perk)
{
    return perk > SMR_PERK_NONE && perk < SMR_PERK_COUNT ? kPerks[perk].name : SMR_TEXT_HELLDIVER_UPGRADE;
}

static void DrawPerkStats(SmrHelldiverPerk perk, const SmrHelldiverTuning& tuning)
{
    if (perk == SMR_PERK_AUTO_STIM)
    {
        ImGui::BulletText(SMR_TEXT_AUTO_STIM_STATS, tuning.health_percent,
            tuning.cooldown_seconds);
    }
    if (perk == SMR_PERK_FIELD_MEDIC)
        ImGui::BulletText(SMR_TEXT_FIELD_MEDIC_STATS, tuning.heal_per_second);
    if (tuning.has_armor_level)
        ImGui::BulletText(SMR_TEXT_HELLNAUT_STATS, tuning.armor_level);
    const struct { const char* label; double value; } effects[] = {
        {SMR_TEXT_PRIMARY_AMMO_STAT, tuning.primary_ammo_percent}, {SMR_TEXT_SECONDARY_AMMO_STAT, tuning.secondary_ammo_percent},
        {SMR_TEXT_THROWABLES_STAT, tuning.throwables_percent},
        {SMR_TEXT_ARMOR_RATING_STAT, tuning.armor_percent}, {SMR_TEXT_SPRINT_SPEED_STAT, tuning.sprint_percent},
        {SMR_TEXT_STAMINA_STAT, tuning.stamina_percent}, {SMR_TEXT_MOVE_SPEED_STAT, tuning.movement_percent},
    };
    for (const auto& effect : effects)
        if (effect.value) ImGui::BulletText("%s: %+.6g%%", effect.label, effect.value);
}

static void DrawPerkIcon(SmrHelldiverPerk perk, float side)
{
    if (!ImGui::IsItemVisible()) return;
    const auto& choice = kPerkIcons[perk];
    const ImVec2 min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
    const ImVec2 center((min.x + max.x) / 2, (min.y + max.y) / 2);
    const icons::Icon* icon = choice.sprite && icons::Texture() ? icons::Find(choice.kind, choice.sprite) : nullptr;
    if (icon)
    {
        DrawIconLayer(*icon, choice.kind == icons::BOOSTER ? IM_COL32_WHITE : kAccentText, center, side * 0.76f);
        return;
    }
    const ImVec2 text = ImGui::CalcTextSize(choice.abbreviation);
    ImGui::GetWindowDrawList()->AddText(ImVec2(center.x - text.x / 2, center.y - text.y / 2),
        ImGui::GetColorU32(ImGuiCol_Text), choice.abbreviation);
}

static SmrHelldiverPerk HelldiverPicker(const SmrHelldiverStatus& status, bool pending, float side)
{
    SmrHelldiverPerk preview = helldiverSelection;
    SmrHelldiverPerk hovered = SMR_PERK_NONE;
    const bool previewOnly = BrowsingUpgrades() && !UpgradeDraftEditable();
    const ImGuiStyle& style = ImGui::GetStyle();
    const float labelWidth = ImGui::CalcTextSize(SMR_TEXT_TIER_SUPER).x + style.ItemSpacing.x * 2;
    if (!ImGui::BeginTable("Helldiver tiers", 2, ImGuiTableFlags_SizingFixedFit)) return preview;
    ImGui::TableSetupColumn(SMR_TEXT_TIER_COLUMN, ImGuiTableColumnFlags_WidthFixed, labelWidth);
    ImGui::TableSetupColumn(SMR_TEXT_UPGRADES_COLUMN, ImGuiTableColumnFlags_WidthStretch);
    for (int tier = 0; tier < SMR_TIER_COUNT; ++tier)
    {
        ImGui::TableNextRow(0, side + style.ItemSpacing.y);
        ImGui::TableSetColumnIndex(0);
        ImGui::PushID(tier);
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + (side - ImGui::GetTextLineHeight()) / 2);
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kAccentText), "%s", kHelldiverTiers[tier]);
        ImGui::TableSetColumnIndex(1);
        int count = 0;
        for (int perk = SMR_PERK_NONE + 1; perk < SMR_PERK_COUNT; ++perk)
        {
            const auto choice = static_cast<SmrHelldiverPerk>(perk);
            if (SmrPerkTier(choice) != tier) continue;
            if (count++) ImGui::SameLine();
            const bool selected = status.selected[tier] == choice || status.purchased[tier] == choice;
            const bool enabled = (previewOnly || (status.available[tier] && !status.purchased[tier] && !pending)) &&
                SmrGetHelldiverTuning(choice);
            ImGui::PushID(perk);
            ImGui::BeginDisabled(!enabled);
            if (UpgradeTile("##Perk", side, selected) && enabled &&
                (previewOnly || ChooseHelldiver(static_cast<SmrHelldiverTier>(tier),
                    status.selected[tier] == choice ? SMR_PERK_NONE : choice)))
                helldiverSelection = preview = choice;
            DrawPerkIcon(choice, side);
            ImGui::EndDisabled();
            if (ImGui::IsItemFocused()) preview = choice;
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) hovered = choice;
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip))
                ImGui::SetTooltip("%s", PerkName(choice));
            ImGui::PopID();
        }
        if (count < 3)
        {
            ImGui::SameLine();
            ImGui::Dummy(ImVec2(side, side));
        }
        ImGui::SameLine();
        const bool canRemove = status.selected[tier] && !status.purchased[tier] && !pending;
        ImGui::BeginDisabled(!canRemove);
        if (UpgradeTile(SMR_TEXT_CLEAR_TILE "##Clear helldiver", side, false) && canRemove)
            ChooseHelldiver(static_cast<SmrHelldiverTier>(tier), SMR_PERK_NONE);
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip))
            ImGui::SetTooltip(SMR_TEXT_HELLDIVER_REMOVE, kHelldiverTiers[tier]);
        ImGui::PopID();
    }
    ImGui::EndTable();
    ImGui::Separator();
    return hovered != SMR_PERK_NONE ? hovered : preview;
}

void HelldiverPanel(const SmrHelldiverStatus& status, bool pending, float tileSide)
{
    ImGui::TextWrapped(SMR_TEXT_HELLDIVER_TIER_HELP);
    const SmrHelldiverPerk preview = HelldiverPicker(status, pending, tileSide);
    const SmrHelldiverStatus current = UpgradeHelldiver();
    const SmrHelldiverTier tier = SmrPerkTier(preview);
    const SmrHelldiverTuning* tuning = SmrGetHelldiverTuning(preview);
    if (ImGui::BeginChild("Helldiver description", ImVec2(0, 0),
            ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY))
    {
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kAccentText), "%s: %s", kHelldiverTiers[tier], PerkName(preview));
        if (tuning)
        {
            if (UpgradeStatsToggle(upgradeDetailViews.helldiver)) DrawPerkStats(preview, *tuning);
            else ImGui::TextWrapped("%s", kPerks[preview].description);
        }
        else ImGui::TextWrapped(SMR_TEXT_HELLDIVER_DISABLED);
        if (current.purchased[tier])
            ImGui::TextWrapped(SMR_TEXT_PURCHASED_NEXT_MISSION, PerkName(current.purchased[tier]));
        else if (current.selected[tier])
            ImGui::TextWrapped(BrowsingUpgrades() ? SMR_TEXT_LOADOUTS_SELECTED : SMR_TEXT_SELECTED_FOR_PURCHASE,
                PerkName(current.selected[tier]));
        else ImGui::TextDisabled(SMR_TEXT_NO_TIER_UPGRADE_SELECTED, kHelldiverTiers[tier]);
        ImGui::Separator();
        if (!current.available[tier] && !current.purchased[tier] && !BrowsingUpgrades())
            ImGui::TextDisabled(SMR_TEXT_UPGRADE_SELECTION_UNAVAILABLE);
        else if (tuning && !current.purchased[tier])
        {
            ImGui::TextUnformatted(SMR_TEXT_COST);
            ImGui::SameLine();
            UpgradeCostValues(tuning->price, current.balance);
        }
    }
    ImGui::EndChild();
}

void HelldiverActions(bool pending)
{
    const SmrHelldiverStatus status = SmrHelldiver(mod);
    bool any = false;
    for (SmrHelldiverPerk perk : status.selected) any = any || perk != SMR_PERK_NONE;
    if (ShopButton(SMR_TEXT_REVIEW_PURCHASE, any && !pending, true)) checkoutPanel = CheckoutPanel::Purchase;
}
}
