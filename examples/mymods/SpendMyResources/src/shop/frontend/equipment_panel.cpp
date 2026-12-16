#include "frontend_internal.h"
#include "../../text/upgrades.h"

namespace editorapp
{
void EquipmentPanel(bool pending, float tileSide)
{
    const SmrEquipmentStatus status = SmrEquipment();
    if (!status.configured)
    {
        ImGui::TextWrapped(SMR_TEXT_EQUIPMENT_DISABLED);
        return;
    }
    uint32_t item = 0;
    TileIcon icon;
    for (size_t tier = 0; tier < status.count; ++tier)
    {
        const auto& row = status.tiers[tier];
        const auto& group = *row.group;
        if (group.item != item)
        {
            if (item) ImGui::Spacing();
            ImGui::TextUnformatted(group.weapon);
            if (!item) ImGui::TextWrapped(SMR_TEXT_EQUIPMENT_TIER_HELP);
            item = group.item;
            icon = {icons::Texture() ? icons::Find(icons::WEAPON, group.weapon) : nullptr};
        }
        ImGui::PushID(static_cast<int>(tier));
        ImGui::SeparatorText(group.tier);
        unsigned selected = row.selected;
        unsigned preview = row.purchased ? row.purchased : selected ? selected : 1;
        unsigned hovered = 0;
        const bool enabled = row.available && !pending;
        for (unsigned i = 1; i <= group.count; ++i)
        {
            const auto& choice = group.choices[i - 1];
            const auto tile = std::string(choice.title) + "###" + choice.key;
            if (i > 1 && ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x + tileSide <=
                    ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x)
                ImGui::SameLine();
            ImGui::BeginDisabled(!enabled);
            if (UpgradeTile(tile.c_str(), tileSide, row.purchased == i || selected == i, icon) && enabled)
            {
                const unsigned pick = selected == i ? 0 : i;
                if (SmrSelectEquipment(mod, &group, pick)) preview = selected = pick ? pick : 1;
            }
            ImGui::EndDisabled();
            if (ImGui::IsItemFocused()) preview = i;
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) hovered = i;
            if (icon.mask) ImGui::SetItemTooltip("%s", choice.title);
        }
        const auto& choice = group.choices[(hovered ? hovered : preview) - 1];
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kAccentText), "%s", choice.title);
        if (UpgradeStatsToggle(upgradeDetailViews.equipment[tier]))
        {
            for (size_t i = 0; i < choice.edit_count; ++i)
            {
                const auto& edit = choice.edits[i];
                if (edit.op == SMR_EQUIPMENT_PERCENT) ImGui::BulletText("%s: %+.10g%%", edit.path, edit.value);
                else if (edit.op == SMR_EQUIPMENT_CAP) ImGui::BulletText("%s: <= %.10g", edit.path, edit.value);
                else ImGui::BulletText("%s: %.10g", edit.path, edit.value);
            }
        }
        else ImGui::TextWrapped("%s", choice.description);
        if (row.purchased) ImGui::TextWrapped(SMR_TEXT_ALREADY_PURCHASED, group.choices[row.purchased - 1].title);
        else
        {
            if (selected) ImGui::TextWrapped(SMR_TEXT_SELECTED_FOR_PURCHASE, group.choices[selected - 1].title);
            else ImGui::TextDisabled(SMR_TEXT_NO_TIER_UPGRADE_SELECTED, group.tier);
            ImGui::TextUnformatted(SMR_TEXT_COST);
            ImGui::SameLine();
            UpgradeCostValues(choice.price, status.balance);
        }
        ImGui::PopID();
    }
    if (!item) ImGui::TextWrapped(SMR_TEXT_EQUIPMENT_NO_UPGRADES);
}

void EquipmentActions(bool pending)
{
    bool selected = false;
    for (const auto& row : SmrEquipment().tiers) selected |= row.selected != 0;
    if (ShopButton(SMR_TEXT_REVIEW_PURCHASE, selected && !pending, true)) checkoutPanel = CheckoutPanel::Purchase;
}
}
