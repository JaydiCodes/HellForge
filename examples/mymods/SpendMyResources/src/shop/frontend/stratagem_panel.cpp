#include "frontend_internal.h"
#include <algorithm>

namespace editorapp
{
const char* StratagemEffectName(SmrStratagemEffect effect)
{
    switch (effect)
    {
    case SMR_STRAT_AMMO: return "Extra Ammo";
    case SMR_STRAT_HEALTH: return "Reinforced";
    case SMR_STRAT_EAGLE_USE: return "Extra Eagle Use";
    case SMR_STRAT_LASER_DAMAGE: return "Damage";
    case SMR_STRAT_LASER_DURATION: return "Duration";
    case SMR_STRAT_LASER_TRACKING: return "Tracking";
    case SMR_STRAT_RAILCANNON_REPEAT: return "Follow-up Strike";
    default: return "";
    }
}

static void DescribeEffect(const SmrStratagemRow& row, SmrStratagemEffect effect, const SmrStratagemTuning& tuning)
{
    const double amount = SmrStratagemEffectValue(&tuning, row.config_index, effect, SMR_STRAT_VALUE_AMOUNT);
    switch (effect)
    {
    case SMR_STRAT_AMMO:
        ImGui::TextWrapped("+%g%% %s capacity", amount,
            row.type == HF_STRATAGEM_ALAS98_LASER_SENTRY ? "heat" : "ammo");
        break;
    case SMR_STRAT_HEALTH: ImGui::TextWrapped("+%g%% health", amount); break;
    case SMR_STRAT_EAGLE_USE: ImGui::TextWrapped("+%g use%s per rearm", amount, amount == 1 ? "" : "s"); break;
    case SMR_STRAT_RAILCANNON_REPEAT:
        ImGui::TextWrapped("Calls another Railcannon Strike at the same location %.3f s after activation. Solo only.",
            amount / 1000);
        break;
    case SMR_STRAT_LASER_DAMAGE:
    case SMR_STRAT_LASER_DURATION:
    case SMR_STRAT_LASER_TRACKING:
    {
        ImGui::TextWrapped("%+g%% damage, %+g%% duration, %+g%% tracking speed",
            amount, SmrStratagemEffectValue(&tuning, row.config_index, effect, SMR_STRAT_VALUE_DURATION),
            SmrStratagemEffectValue(&tuning, row.config_index, effect, SMR_STRAT_VALUE_TRACKING));
        break;
    }
    default: break;
    }
}

static void StratagemTier(const SmrStratagemStatus& status, const SmrStratagemRow& row, SmrHelldiverTier tier, bool pending)
{
    ImGui::PushID(tier);
    ImGui::TextUnformatted(kHelldiverTiers[tier]);
    const auto purchased = row.purchased[tier];
    auto selected = row.selected[tier];
    auto preview = purchased ? purchased : selected ? selected : row.first[tier];
    SmrStratagemEffect hovered = SMR_STRAT_NONE;
    const bool blocked = row.type == HF_STRATAGEM_ORBITAL_RAILCANNON_STRIKE && !status.railcannon_available;
    const bool enabled = status.available && !pending && !purchased && (!blocked || selected);
    for (int i = row.first[tier]; i <= row.last[tier]; ++i)
    {
        const auto effect = static_cast<SmrStratagemEffect>(i);
        const char* label = StratagemEffectName(effect);
        const float width = std::max(ImGui::GetFrameHeight() * 2.5f,
            ImGui::CalcTextSize(label).x + 2 * ImGui::GetStyle().FramePadding.x);
        if (i > row.first[tier] && ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x + width <
                ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x)
            ImGui::SameLine();
        ImGui::BeginDisabled(!enabled);
        if (UpgradeTile(label, width, purchased == effect || selected == effect) && enabled)
        {
            const auto pick = selected == effect ? SMR_STRAT_NONE : effect;
            if (SmrSelectStratagem(mod, row.type, tier, pick))
            {
                selected = pick;
                preview = pick ? pick : row.first[tier];
            }
        }
        ImGui::EndDisabled();
        if (ImGui::IsItemFocused()) preview = effect;
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) hovered = effect;
    }
    const auto effect = hovered ? hovered : preview;
    DescribeEffect(row, effect, status.tuning);
    if (blocked) ImGui::TextWrapped("Requires a supported solo session.");
    if (purchased) ImGui::TextWrapped("Already purchased: %s", StratagemEffectName(purchased));
    else
    {
        if (selected) ImGui::TextWrapped("Selected for purchase: %s", StratagemEffectName(selected));
        ImGui::TextUnformatted("Cost:");
        ImGui::SameLine();
        unsigned price[CURRENCY_COUNT];
        for (size_t c = 0; c < CURRENCY_COUNT; ++c)
            price[c] = SmrStratagemPrice(&status.tuning, row.config_index, tier, effect, c);
        UpgradeCostValues(price, status.balance);
    }
    ImGui::PopID();
}

void StratagemPanel(const SmrStratagemStatus& status, bool pending)
{
    if (!status.configured)
    {
        ImGui::TextWrapped("Stratagem upgrades disabled: check stratagem-upgrades.json and the mod log.");
        return;
    }
    if (!status.count)
    {
        ImGui::TextWrapped("No upgrades available for your equipped stratagems.");
        return;
    }
    ImGui::TextWrapped("Pick one upgrade per tier per stratagem for one mission.");
    for (size_t i = 0; i < status.count; ++i)
    {
        const auto& row = status.rows[i];
        ImGui::PushID(static_cast<int>(row.type));
        ImGui::SeparatorText(SmrExtraName(row.type));
        for (int tier = 0; tier < SMR_TIER_COUNT; ++tier)
            if (row.first[tier]) StratagemTier(status, row, static_cast<SmrHelldiverTier>(tier), pending);
        ImGui::PopID();
    }
}

void StratagemActions(const SmrStratagemStatus& status, bool pending)
{
    bool selected = false;
    for (size_t i = 0; i < status.count; ++i)
        for (auto effect : status.rows[i].selected) selected |= effect != SMR_STRAT_NONE;
    if (ShopButton("Review purchase", selected && !pending, true)) checkoutPanel = CheckoutPanel::Purchase;
}
}
