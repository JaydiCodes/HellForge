#include "frontend_internal.h"
#include "../../text/loadouts.h"
#include "../../text/upgrades.h"
#include <algorithm>

namespace editorapp
{
static constexpr struct {
    const char* label;
    const char* name;
    const char* description;
} kEffects[SMR_STRAT_EFFECT_COUNT] = {
    {"", "", ""},
    {SMR_TEXT_SENTRY_AMMO_TILE, SMR_TEXT_SENTRY_AMMO_NAME, SMR_TEXT_SENTRY_AMMO_DESCRIPTION},
    {SMR_TEXT_HEALTH_TILE, SMR_TEXT_SENTRY_HEALTH_NAME, SMR_TEXT_SENTRY_HEALTH_DESCRIPTION},
    {SMR_TEXT_EAGLE_USE_TILE, SMR_TEXT_EAGLE_USE_NAME, SMR_TEXT_EAGLE_USE_DESCRIPTION},
    {SMR_TEXT_LASER_DAMAGE_TILE, SMR_TEXT_LASER_DAMAGE_NAME, SMR_TEXT_LASER_DAMAGE_DESCRIPTION},
    {SMR_TEXT_LASER_DURATION_TILE, SMR_TEXT_LASER_DURATION_NAME, SMR_TEXT_LASER_DURATION_DESCRIPTION},
    {SMR_TEXT_LASER_TRACKING_TILE, SMR_TEXT_LASER_TRACKING_NAME, SMR_TEXT_LASER_TRACKING_DESCRIPTION},
    {SMR_TEXT_FOLLOWUP_TILE, SMR_TEXT_RAILCANNON_FOLLOWUP_NAME, SMR_TEXT_RAILCANNON_FOLLOWUP_DESCRIPTION},
    {SMR_TEXT_FOLLOWUP_TILE, SMR_TEXT_EAGLE_FOLLOWUP_NAME, SMR_TEXT_EAGLE_FOLLOWUP_DESCRIPTION},
    {SMR_TEXT_HEALTH_TILE, SMR_TEXT_EXOSUIT_HEALTH_NAME, SMR_TEXT_EXOSUIT_HEALTH_DESCRIPTION},
    {SMR_TEXT_BOLT_GUN_TILE, SMR_TEXT_BOLT_GUN_NAME, SMR_TEXT_BOLT_GUN_DESCRIPTION},
    {SMR_TEXT_SLOWER_FIRE_TILE, SMR_TEXT_SLOWER_FIRE_NAME, SMR_TEXT_SLOWER_FIRE_DESCRIPTION},
    {SMR_TEXT_FASTER_FIRE_TILE, SMR_TEXT_FASTER_FIRE_NAME, SMR_TEXT_FASTER_FIRE_DESCRIPTION},
    {SMR_TEXT_COOLDOWN_TILE, SMR_TEXT_COOLDOWN_NAME, SMR_TEXT_COOLDOWN_DESCRIPTION},
    {SMR_TEXT_STEADY_SPREAD_TILE, SMR_TEXT_STEADY_SPREAD_NAME, SMR_TEXT_STEADY_SPREAD_DESCRIPTION},
    {SMR_TEXT_JUMP_RAPID_TILE, SMR_TEXT_JUMP_RAPID_NAME, SMR_TEXT_JUMP_RAPID_DESCRIPTION},
    {SMR_TEXT_JUMP_RANGE_TILE, SMR_TEXT_JUMP_RANGE_NAME, SMR_TEXT_JUMP_RANGE_DESCRIPTION},
    {SMR_TEXT_JUMP_ASSAULT_TILE, SMR_TEXT_JUMP_ASSAULT_NAME, SMR_TEXT_JUMP_ASSAULT_DESCRIPTION},
    {SMR_TEXT_GATLING_CHAFF_TILE, SMR_TEXT_GATLING_CHAFF_NAME, SMR_TEXT_GATLING_CHAFF_DESCRIPTION},
};

const char* StratagemEffectName(SmrStratagemEffect effect)
{
    return effect > SMR_STRAT_NONE && effect < SMR_STRAT_EFFECT_COUNT ? kEffects[effect].name : "";
}

static void StratagemStats(const SmrStratagemRow& row, SmrStratagemEffect effect, const SmrStratagemTuning& tuning)
{
    const double amount = SmrStratagemEffectValue(&tuning, row.config_index, effect, SMR_STRAT_VALUE_AMOUNT);
    switch (effect)
    {
    case SMR_STRAT_AMMO:
        ImGui::TextWrapped(SMR_TEXT_SENTRY_AMMO_STATS, amount,
            row.type == HF_STRATAGEM_ALAS98_LASER_SENTRY ? SMR_TEXT_SENTRY_HEAT : SMR_TEXT_SENTRY_AMMO);
        break;
    case SMR_STRAT_HEALTH: ImGui::TextWrapped(SMR_TEXT_SENTRY_HEALTH_STATS, amount); break;
    case SMR_STRAT_EXOSUIT_HEALTH: ImGui::TextWrapped(SMR_TEXT_EXOSUIT_HEALTH_STATS, amount); break;
    case SMR_STRAT_PATRIOT_BOLT_GUN:
        ImGui::TextWrapped(SMR_TEXT_BOLT_GUN_STATS, amount,
            SmrStratagemEffectValue(&tuning, row.config_index, effect, SMR_STRAT_VALUE_FIRE_RATE),
            SmrStratagemEffectValue(&tuning, row.config_index, effect, SMR_STRAT_VALUE_CAPACITY));
        break;
    case SMR_STRAT_EAGLE_USE:
        ImGui::TextWrapped(SMR_TEXT_EAGLE_USE_STATS, amount, amount == 1 ? "" : SMR_TEXT_PLURAL_S);
        break;
    case SMR_STRAT_RAILCANNON_REPEAT:
        ImGui::TextWrapped(SMR_TEXT_FOLLOWUP_DELAY_STATS, amount / 1000);
        break;
    case SMR_STRAT_GATLING_CHAFF:
        ImGui::TextWrapped(SMR_TEXT_GATLING_CHAFF_STATS, amount,
            SmrStratagemEffectValue(&tuning, row.config_index, effect, SMR_STRAT_VALUE_TRACKING_SPEED),
            SmrStratagemEffectValue(&tuning, row.config_index, effect, SMR_STRAT_VALUE_COOLDOWN));
        break;
    case SMR_STRAT_GATLING_SLOW:
    case SMR_STRAT_GATLING_FAST:
        ImGui::TextWrapped(SMR_TEXT_FIRE_RATE_STATS, amount);
        break;
    case SMR_STRAT_GATLING_COOLDOWN:
        ImGui::TextWrapped(SMR_TEXT_BARRAGE_STATS,
            amount, SmrStratagemEffectValue(&tuning, row.config_index, effect, SMR_STRAT_VALUE_COOLDOWN));
        ImGui::TextWrapped(SMR_TEXT_BARRAGE_SALVO_HELP);
        break;
    case SMR_STRAT_GATLING_STEADY:
        ImGui::TextWrapped(SMR_TEXT_STEADY_SPREAD_STATS, amount,
            SmrStratagemEffectValue(&tuning, row.config_index, effect, SMR_STRAT_VALUE_AIM_STEP_MAX),
            SmrStratagemEffectValue(&tuning, row.config_index, effect, SMR_STRAT_VALUE_SALVO_SCATTER),
            SmrStratagemEffectValue(&tuning, row.config_index, effect, SMR_STRAT_VALUE_SHELL_SCATTER));
        break;
    case SMR_STRAT_JUMP_RAPID:
    case SMR_STRAT_JUMP_RANGE:
        ImGui::TextWrapped(SMR_TEXT_JUMP_ELITE_STATS, amount,
            SmrStratagemEffectValue(&tuning, row.config_index, effect, SMR_STRAT_VALUE_COOLDOWN));
        break;
    case SMR_STRAT_JUMP_ASSAULT:
        ImGui::TextWrapped(SMR_TEXT_JUMP_ASSAULT_STATS,
            SmrStratagemEffectValue(&tuning, row.config_index, effect, SMR_STRAT_VALUE_COOLDOWN),
            SmrStratagemEffectValue(&tuning, row.config_index, effect, SMR_STRAT_VALUE_JUMP_FORWARD_SPEED) * (1 + amount / 100),
            SmrStratagemEffectValue(&tuning, row.config_index, effect, SMR_STRAT_VALUE_JUMP_VERTICAL_SPEED) *
                (1 + SmrStratagemEffectValue(&tuning, row.config_index, effect, SMR_STRAT_VALUE_JUMP_VERTICAL) / 100));
        ImGui::TextWrapped(SMR_TEXT_JUMP_ASSAULT_TIMING,
            SmrStratagemEffectValue(&tuning, row.config_index, effect, SMR_STRAT_VALUE_JUMP_LAUNCH_TIME) *
                (1 + SmrStratagemEffectValue(&tuning, row.config_index, effect, SMR_STRAT_VALUE_JUMP_LAUNCH) / 100),
            SmrStratagemEffectValue(&tuning, row.config_index, effect, SMR_STRAT_VALUE_JUMP_SUSTAIN_TIME));
        break;
    case SMR_STRAT_EAGLE_REPEAT:
        ImGui::TextWrapped(SMR_TEXT_EAGLE_CALL_IN_STATS, amount);
        ImGui::TextWrapped(SMR_TEXT_FOLLOWUP_DELAY_STATS,
            SmrStratagemEffectValue(&tuning, row.config_index, effect, SMR_STRAT_VALUE_DURATION) / 1000);
        break;
    case SMR_STRAT_LASER_DAMAGE:
    case SMR_STRAT_LASER_DURATION:
    case SMR_STRAT_LASER_TRACKING:
    {
        ImGui::TextWrapped(SMR_TEXT_ORBITAL_LASER_STATS,
            amount, SmrStratagemEffectValue(&tuning, row.config_index, effect, SMR_STRAT_VALUE_DURATION),
            SmrStratagemEffectValue(&tuning, row.config_index, effect, SMR_STRAT_VALUE_TRACKING));
        break;
    }
    default: break;
    }
}

static const char* StratagemUnavailable(const SmrStratagemStatus& status, const SmrStratagemRow& row,
    SmrStratagemEffect effect)
{
    if (effect == SMR_STRAT_RAILCANNON_REPEAT && !status.railcannon_available)
        return SMR_TEXT_RAILCANNON_FOLLOWUP_UNAVAILABLE;
    if (effect == SMR_STRAT_GATLING_CHAFF && !status.gatling_chaff_available)
        return SMR_TEXT_GATLING_CHAFF_UNAVAILABLE;
    if (effect == SMR_STRAT_EAGLE_REPEAT && !row.eagle_repeat_available)
        return SMR_TEXT_EAGLE_FOLLOWUP_UNAVAILABLE;
    return nullptr;
}

static void StratagemTier(const SmrStratagemStatus& status, SmrStratagemRow& row, SmrHelldiverTier tier, bool pending,
    float side, TileIcon icon, StratagemPreview& preview, StratagemPreview& hovered)
{
    const bool previewOnly = BrowsingUpgrades() && !UpgradeDraftEditable();
    const ImGuiStyle& style = ImGui::GetStyle();
    const float tileOffset = ImGui::CalcTextSize(SMR_TEXT_TIER_SUPER).x + 2 * style.ItemSpacing.x;
    const float available = ImGui::GetContentRegionAvail().x;
    const float right = ImGui::GetCursorScreenPos().x + available;
    ImGui::PushID(tier);
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kAccentText), "%s", kHelldiverTiers[tier]);
    if (tileOffset + side <= available) ImGui::SameLine(tileOffset);
    const float tileX = ImGui::GetCursorPosX();
    const auto purchased = row.purchased[tier];
    auto& selected = row.selected[tier];
    for (int i = row.first[tier]; i <= row.last[tier]; ++i)
    {
        const auto effect = static_cast<SmrStratagemEffect>(i);
        if (i > row.first[tier])
        {
            if (ImGui::GetItemRectMax().x + style.ItemSpacing.x + side <= right) ImGui::SameLine();
            else ImGui::SetCursorPosX(tileX);
        }
        const auto pick = selected == effect ? SMR_STRAT_NONE : effect;
        const bool enabled = previewOnly || (status.available && !pending && !purchased &&
            (!pick || !StratagemUnavailable(status, row, effect)));
        ImGui::BeginDisabled(!enabled);
        const bool pressed = UpgradeTile(kEffects[effect].label, side, purchased == effect || selected == effect, icon);
        if (pressed && enabled && !previewOnly && ChooseStratagem(row.type, tier, pick)) selected = pick;
        ImGui::EndDisabled();
        if (pressed || (ImGui::GetIO().NavVisible && ImGui::IsItemFocused()))
            preview = {row.type, tier, effect};
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled | ImGuiHoveredFlags_NoNavOverride))
            hovered = {row.type, tier, effect};
        if (icon.mask) ImGui::SetItemTooltip("%s", kEffects[effect].name);
    }
    ImGui::PopID();
}

static const SmrStratagemRow& ResolvePreview(const SmrStratagemStatus& status, StratagemPreview& preview)
{
    for (size_t i = 0; preview.effect && i < status.count; ++i)
    {
        const auto& row = status.rows[i];
        if (row.type == preview.type && preview.effect >= row.first[preview.tier] && preview.effect <= row.last[preview.tier])
            return row;
    }
    // A loadout change can remove the previewed stratagem.
    const auto& row = status.rows[0];
    for (int tier = 0; tier < SMR_TIER_COUNT; ++tier)
        if (row.first[tier])
        {
            const auto effect = row.purchased[tier] ? row.purchased[tier] :
                row.selected[tier] ? row.selected[tier] : row.first[tier];
            preview = {row.type, static_cast<SmrHelldiverTier>(tier), effect};
            break;
        }
    return row;
}

static void StratagemDetails(const SmrStratagemStatus& status, const SmrStratagemRow& row, StratagemPreview preview)
{
    const auto tier = preview.tier;
    const auto effect = preview.effect;
    ImGui::PushStyleColor(ImGuiCol_Text, kAccentText);
    ImGui::TextWrapped("%s", SmrExtraName(row.type));
    ImGui::TextWrapped("%s: %s", kHelldiverTiers[tier], StratagemEffectName(effect));
    ImGui::PopStyleColor();
    if (UpgradeStatsToggle(upgradeDetailViews.stratagemStats)) StratagemStats(row, effect, status.tuning);
    else ImGui::TextWrapped("%s", kEffects[effect].description);
    ImGui::Separator();
    if (const char* unavailable = StratagemUnavailable(status, row, effect))
        ImGui::TextWrapped("%s", unavailable);
    const auto purchased = row.purchased[tier], selected = row.selected[tier];
    if (purchased) ImGui::TextWrapped(SMR_TEXT_ALREADY_PURCHASED, StratagemEffectName(purchased));
    else
    {
        if (selected)
            ImGui::TextWrapped(BrowsingUpgrades() ? SMR_TEXT_LOADOUTS_SELECTED : SMR_TEXT_SELECTED_FOR_PURCHASE,
                StratagemEffectName(selected));
        if (!status.available && !BrowsingUpgrades()) ImGui::TextDisabled(SMR_TEXT_UPGRADE_SELECTION_UNAVAILABLE);
        ImGui::TextUnformatted(SMR_TEXT_COST);
        unsigned price[CURRENCY_COUNT];
        for (size_t c = 0; c < CURRENCY_COUNT; ++c)
            price[c] = SmrStratagemPrice(&status.tuning, row.config_index, tier, effect, c);
        UpgradeCostValues(price, status.balance, true);
    }
}

void StratagemPanel(SmrStratagemStatus& status, bool pending, float tileSide)
{
    if (!status.configured)
    {
        ImGui::TextWrapped(SMR_TEXT_STRATAGEM_DISABLED);
        return;
    }
    if (!status.count)
    {
        ImGui::TextWrapped(SMR_TEXT_STRATAGEM_NO_UPGRADES);
        return;
    }
    ImGui::TextWrapped(BrowsingUpgrades() ? SMR_TEXT_LOADOUTS_HELP : SMR_TEXT_STRATAGEM_TIER_HELP);
    const ImVec2 available = ImGui::GetContentRegionAvail();
    const float height = std::max(1.0f, available.y - ImGui::GetTextLineHeightWithSpacing());
    auto& saved = upgradeDetailViews.stratagem;
    StratagemPreview preview = saved, hovered = {};
    if (ImGui::BeginChild("Stratagem upgrades", ImVec2(available.x * 0.55f, height), ImGuiChildFlags_Borders))
    {
        for (size_t i = 0; i < status.count; ++i)
        {
            auto& row = status.rows[i];
            ImGui::PushID(static_cast<int>(row.type));
            if (i) ImGui::Separator();
            const char* name = SmrExtraName(row.type);
            ImGui::TextWrapped("%s", name);
            const auto icon = FindGameStratagemIcon(name);
            for (int tier = 0; tier < SMR_TIER_COUNT; ++tier)
                if (row.first[tier])
                    StratagemTier(status, row, static_cast<SmrHelldiverTier>(tier), pending, tileSide, icon, preview, hovered);
            ImGui::PopID();
        }
    }
    ImGui::EndChild();
    if (hovered.effect) preview = hovered;
    const auto& row = ResolvePreview(status, preview);
    if (preview.type != saved.type || preview.tier != saved.tier || preview.effect != saved.effect)
        ImGui::SetNextWindowScroll(ImVec2(-1, 0));
    saved = preview;
    ImGui::SameLine();
    if (ImGui::BeginChild("Stratagem details", ImVec2(0, height), ImGuiChildFlags_Borders))
        StratagemDetails(status, row, preview);
    ImGui::EndChild();
}

void StratagemActions(const SmrStratagemStatus& status, bool pending)
{
    bool selected = false;
    for (size_t i = 0; i < status.count; ++i)
        for (auto effect : status.rows[i].selected) selected |= effect != SMR_STRAT_NONE;
    if (ShopButton(SMR_TEXT_REVIEW_PURCHASE, selected && !pending, true)) checkoutPanel = CheckoutPanel::Purchase;
}
}
