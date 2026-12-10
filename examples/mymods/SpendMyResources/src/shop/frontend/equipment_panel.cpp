#include "frontend_internal.h"
#include "../../text/upgrades.h"
#include <algorithm>

namespace editorapp
{
void EquipmentPanel(bool pending)
{
    const SmrEquipmentStatus status = SmrEquipment();
    if (!status.configured)
    {
        ImGui::TextWrapped(SMR_TEXT_EQUIPMENT_DISABLED);
        return;
    }
    bool any = false;
    for (const auto& row : status.tiers)
    {
        if (!row.group) continue;
        const auto& group = *row.group;
        if (!any)
        {
            ImGui::TextUnformatted(group.weapon);
            ImGui::TextWrapped(SMR_TEXT_EQUIPMENT_TIER_HELP);
        }
        any = true;
        ImGui::PushID(group.tier);
        ImGui::SeparatorText(kHelldiverTiers[group.tier]);
        unsigned selected = row.selected;
        unsigned preview = row.purchased ? row.purchased : selected ? selected : 1;
        unsigned hovered = 0;
        const bool enabled = row.available && !pending;
        for (unsigned i = 1; i <= group.count; ++i)
        {
            const char* title = group.choices[i - 1].title;
            const float side = std::max(ImGui::GetFrameHeight() * 2.5f,
                ImGui::CalcTextSize(title).x + 2 * ImGui::GetStyle().FramePadding.x);
            if (i > 1 && ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x + side <
                    ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x)
                ImGui::SameLine();
            ImGui::BeginDisabled(!enabled);
            if (UpgradeTile(title, side, row.purchased == i || selected == i) && enabled)
            {
                const unsigned pick = selected == i ? 0 : i;
                if (SmrSelectEquipment(mod, &group, pick)) preview = selected = pick ? pick : 1;
            }
            ImGui::EndDisabled();
            if (ImGui::IsItemFocused()) preview = i;
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) hovered = i;
        }
        const auto& choice = group.choices[(hovered ? hovered : preview) - 1];
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kAccentText), "%s", choice.title);
        if (UpgradeStatsToggle(upgradeDetailViews.equipment[group.tier]))
        {
            for (size_t i = 0; i < choice.edit_count; ++i)
            {
                const auto& edit = choice.edits[i];
                if (!edit.label) continue;
                if (!edit.key) ImGui::BulletText("%s", edit.label);
                else if (edit.op == SMR_EQUIPMENT_PERCENT) ImGui::BulletText("%s: %+.6g%%", edit.label, edit.value);
                else ImGui::BulletText("%s: %.6g", edit.label, edit.value);
            }
        }
        else ImGui::TextWrapped("%s", choice.description);
        if (row.purchased) ImGui::TextWrapped(SMR_TEXT_ALREADY_PURCHASED, group.choices[row.purchased - 1].title);
        else
        {
            if (selected) ImGui::TextWrapped(SMR_TEXT_SELECTED_FOR_PURCHASE, group.choices[selected - 1].title);
            else ImGui::TextDisabled(SMR_TEXT_NO_TIER_UPGRADE_SELECTED, kHelldiverTiers[group.tier]);
            ImGui::TextUnformatted(SMR_TEXT_COST);
            ImGui::SameLine();
            UpgradeCostValues(choice.price, status.balance);
        }
        ImGui::PopID();
    }
    if (!any) ImGui::TextWrapped(SMR_TEXT_EQUIPMENT_NO_UPGRADES);
}

void EquipmentActions(bool pending)
{
    bool selected = false;
    for (const auto& row : SmrEquipment().tiers) selected |= row.selected != 0;
    if (ShopButton(SMR_TEXT_REVIEW_PURCHASE, selected && !pending, true)) checkoutPanel = CheckoutPanel::Purchase;
}
}
