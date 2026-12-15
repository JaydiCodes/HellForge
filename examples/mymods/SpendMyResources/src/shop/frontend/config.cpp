#include "frontend_internal.h"
#include "../../text/settings.h"
#include "../../config/config_path.h"
#include "equipment_settings.h"
#include "json.h"
#include "imgui_internal.h"
#include "misc/cpp/imgui_stdlib.h"
#include <algorithm>
#include <string_view>

namespace editorapp
{
struct ConfigDraft
{
    const char* name;
    std::string tabLabel;
    hfjson::Value values, defaults;
    std::string error, savedText, defaultText, search;
    bool loaded = false;
    bool editable = false;
    bool dirty = false;
    bool modified = false;
};

static std::vector<ConfigDraft> drafts;

void ResetConfigDrafts() { drafts.clear(); }

static std::string ConfigTabLabel(const char* name)
{
    static constexpr struct { const char* file; const char* title; } tabs[] = {
        {"destroyer-upgrades.json", SMR_TEXT_TAB_DESTROYER_UPGRADES},
        {"equipment-upgrades.json", SMR_TEXT_TAB_EQUIPMENT_UPGRADES},
        {"exchange-rates.json", SMR_TEXT_TAB_EXCHANGE_RATES},
        {"helldiver-upgrades.json", SMR_TEXT_TAB_HELLDIVER_UPGRADES},
        {"kill-rewards.json", SMR_TEXT_TAB_KILL_REWARDS},
        {"modded-content.json", SMR_TEXT_TAB_MODDED_CONTENT},
        {"prices.json", SMR_TEXT_TAB_PRICES},
        {"stratagem-upgrades.json", SMR_TEXT_TAB_STRATAGEM_UPGRADES},
    };
    for (const auto& tab : tabs)
        if (strcmp(tab.file, name) == 0) return std::string(tab.title) + "###" + name;
    return name;
}

static bool ResetSettingButton(const hfjson::Value* original, bool modified)
{
    const auto cursor = ImGui::GetCursorScreenPos();
    const float padding = ImGui::GetStyle().FramePadding.y;
    const float side = ImGui::GetFrameHeight();
    ImGui::ItemSize(ImVec2(side, side), padding);
    ImGui::BeginDisabled(!modified);
    const bool pressed = ImGui::CloseButton(ImGui::GetID("##reset-setting"), ImVec2(cursor.x + padding, cursor.y + padding))
        && !(GImGui->CurrentItemFlags & ImGuiItemFlags_Disabled);
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip | ImGuiHoveredFlags_AllowWhenDisabled))
    {
        if (original) ImGui::SetTooltip(SMR_TEXT_SETTING_RESET_TO_DEFAULT, original->text.c_str());
        else ImGui::SetTooltip(SMR_TEXT_SETTING_REMOVE_CUSTOM);
    }
    ImGui::EndDisabled();
    return pressed;
}

static void DiscardDeactivatedInput()
{
    // ImGui can replay the last text edit after focus moves from the field to a reset button.
    GImGui->InputTextDeactivatedState.ID = 0;
}

static bool MatchesSetting(std::string_view name, std::string_view query)
{
    const auto fold = [](char c) { return c == '_' ? ' ' : ImToUpper(c); };
    return std::search(name.begin(), name.end(), query.begin(), query.end(),
        [fold](char left, char right) { return fold(left) == fold(right); }) != name.end();
}

static bool HasSettingMatch(const hfjson::Value& object, std::string_view query)
{
    return std::any_of(object.members.begin(), object.members.end(), [query](const auto& member) {
        return MatchesSetting(member.first, query) || HasSettingMatch(member.second, query);
    });
}

static bool DrawSettings(hfjson::Value& object, const hfjson::Value* defaults,
    std::string_view query, bool includeAll, bool& hasMatches)
{
    bool changed = false;
    for (auto it = object.members.begin(); it != object.members.end();)
    {
        auto& member = *it;
        auto& value = member.second;
        const bool matches = includeAll || MatchesSetting(member.first, query);
        if (!matches && !HasSettingMatch(value, query))
        {
            ++it;
            continue;
        }
        hasMatches = true;
        ImGui::PushID(member.first.c_str());
        const auto* original = defaults ? defaults->Find(member.first) : nullptr;
        const bool canInherit = original && (original->IsNull() || member.first == "delay_ms");
        bool remove = false;
        if (value.kind == hfjson::Value::Object)
        {
            // Show matching branches without changing their normal expansion state.
            const auto flags = query.empty() ? ImGuiTreeNodeFlags_None : ImGuiTreeNodeFlags_Leaf;
            if (ImGui::TreeNodeEx("section", flags, "%s", member.first.c_str()))
            {
                const bool childChanged = DrawSettings(value, original, query, matches, hasMatches);
                changed |= childChanged;
                remove = childChanged && !original && value.members.empty();
                ImGui::TreePop();
            }
        }
        else if (value.kind == hfjson::Value::Number || (canInherit && value.IsNull()))
        {
            constexpr ImGuiInputTextFlags flags = ImGuiInputTextFlags_CharsScientific | ImGuiInputTextFlags_AutoSelectAll;
            ImGui::SetNextItemWidth(UiPixels(125));
            if (canInherit)
            {
                if (ImGui::InputTextWithHint("##value", SMR_TEXT_SETTING_INHERIT, &value.text, flags))
                {
                    value.kind = value.text.empty() ? hfjson::Value::Null : hfjson::Value::Number;
                    changed = true;
                }
            }
            else changed |= ImGui::InputText("##value", &value.text, flags);
            bool modified = !original || original->kind != value.kind || original->text != value.text;
            ImGui::SameLine();
            if (ResetSettingButton(original, modified))
            {
                DiscardDeactivatedInput();
                if (original) value = *original;
                else remove = true;
                changed = true;
                modified = false;
            }
            ImGui::SameLine();
            ImGui::AlignTextToFramePadding();
            if (modified) ImGui::PushStyleColor(ImGuiCol_Text, kAccentText);
            ImGui::Text("%s%s", member.first.c_str(), modified ? (original ? SMR_TEXT_SETTING_MODIFIED_SUFFIX : SMR_TEXT_SETTING_CUSTOM_SUFFIX) : "");
            if (modified) ImGui::PopStyleColor();
        }
        else
            ImGui::Text(SMR_TEXT_SETTING_UNSUPPORTED_VALUE, member.first.c_str());
        ImGui::PopID();
        if (remove) it = object.members.erase(it);
        else ++it;
    }
    return changed;
}

static void LogConfigError(const ConfigDraft& draft)
{
    if (api->log) api->log(mod, "Spend My Resources settings %s: %s", draft.name, draft.error.c_str());
}

static bool DrawFileToolbar(ConfigDraft& draft, bool onShip)
{
    const float height = ImGui::GetFrameHeight() + 2 * ImGui::GetStyle().WindowPadding.y;
    bool resetFile = false;
    if (ImGui::BeginChild("Settings toolbar", ImVec2(0, height), ImGuiChildFlags_Borders,
            ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse))
    {
        if (ShopButton(SMR_TEXT_SETTINGS_SAVE_FILE, draft.editable && draft.dirty && onShip, true))
        {
            draft.error.clear();
            if (SaveEditableConfig(draft.name, draft.values, draft.error))
            {
                draft.savedText = hfjson::Write(draft.values);
                draft.dirty = false;
                SmrRequestConfigApply(mod, draft.name);
            }
            else LogConfigError(draft);
        }
        ImGui::SameLine();
        resetFile = ShopButton(SMR_TEXT_SETTINGS_RESET_FILE, draft.editable && draft.modified && onShip);
        ImGui::SetItemTooltip(SMR_TEXT_SETTINGS_RESET_FILE_HELP);
        if (draft.dirty)
        {
            ImGui::SameLine();
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kAccentText), SMR_TEXT_SETTINGS_UNSAVED);
        }
    }
    ImGui::EndChild();
    return resetFile;
}

static void DrawFileStatus(const ConfigDraft& draft, bool onShip)
{
    // Messages can wrap or appear after saving without moving the editor beneath them.
    const float height = 2 * ImGui::GetTextLineHeightWithSpacing();
    if (ImGui::BeginChild("Settings status", ImVec2(0, height)))
    {
        if (!draft.error.empty())
        {
            ImGui::PushStyleColor(ImGuiCol_Text, kWarning);
            ImGui::TextWrapped("%s", draft.error.c_str());
            ImGui::PopStyleColor();
        }
        if (draft.editable)
        {
            if (!onShip) ImGui::TextWrapped(SMR_TEXT_SETTINGS_SHIP_ONLY);
            char status[384];
            const auto state = SmrConfigApplyStatus(draft.name, status, sizeof status);
            if (state != SMR_CONFIG_UNCHANGED)
            {
                const bool warning = state == SMR_CONFIG_FAILED || state == SMR_CONFIG_RESTART;
                if (warning) ImGui::PushStyleColor(ImGuiCol_Text, kWarning);
                ImGui::TextWrapped("%s", status);
                if (warning) ImGui::PopStyleColor();
            }
        }
    }
    ImGui::EndChild();
}

static bool DrawSettingsSearch(std::string& search)
{
    const auto& style = ImGui::GetStyle();
    ImGui::SetNextItemWidth(-(ImGui::CalcTextSize(SMR_TEXT_SETTINGS_CLEAR_SEARCH).x + 2 * style.FramePadding.x + style.ItemSpacing.x));
    const bool changed = ImGui::InputTextWithHint("##settings-search", SMR_TEXT_SETTINGS_SEARCH_HINT, &search);
    ImGui::SameLine();
    if (!ShopButton(SMR_TEXT_SETTINGS_CLEAR_SEARCH "##settings-search", !search.empty())) return changed;
    DiscardDeactivatedInput();
    search.clear();
    return true;
}

static const char* PickPrice(const hfjson::Value& prices)
{
    static ImGuiTextFilter filter;
    if (!BeginLoadoutPicker(SMR_TEXT_PRICES_ADD_ITEM, "price-picker", SMR_TEXT_PRICES_FIND_ITEM, filter)) return nullptr;
    constexpr const char* categories[] = {nullptr, SMR_TEXT_PRICES_PRIMARIES, SMR_TEXT_PRICES_SECONDARIES,
        SMR_TEXT_PRICES_THROWABLES, SMR_TEXT_PRICES_STRATAGEMS};
    std::vector<SmrPriceChoice> choices;
    SmrPriceChoice choice;
    for (size_t i = 0; SmrPriceChoiceAt(i, &choice); ++i)
        if (choice.category != SMR_PRICE_UNCATEGORIZED && !prices.Find(choice.key) && filter.PassFilter(choice.name))
            choices.push_back(choice);
    std::sort(choices.begin(), choices.end(), [](const auto& a, const auto& b) {
        if (a.category != b.category) return a.category < b.category;
        const int byName = strcmp(a.name, b.name);
        return byName ? byName < 0 : strcmp(a.key, b.key) < 0;
    });
    const char* selected = nullptr;
    auto category = SMR_PRICE_UNCATEGORIZED;
    for (const auto& item : choices)
    {
        if (item.category != category)
        {
            category = item.category;
            ImGui::SeparatorText(categories[category]);
        }
        const auto label = std::string(item.name) + "###" + item.key;
        if (ImGui::Selectable(label.c_str())) selected = item.key;
        if (strcmp(item.key, item.name)) ImGui::SetItemTooltip("%s", item.key);
    }
    if (choices.empty()) ImGui::TextDisabled(SMR_TEXT_PRICES_NO_MATCH);
    ImGui::EndPopup();
    return selected;
}

static void DrawFile(ConfigDraft& draft)
{
    if (!draft.loaded)
    {
        draft.loaded = true;
        draft.editable = ReadEditableConfig(draft.name, draft.values, draft.error) &&
            ReadDefaultConfig(draft.name, draft.defaults, draft.error);
        if (draft.editable && !strcmp(draft.name, kEquipmentFile))
        {
            char detail[256];
            draft.editable = ValidateEquipmentText(hfjson::Write(draft.values), detail, sizeof detail);
            if (!draft.editable) draft.error = detail;
        }
        if (draft.editable)
        {
            draft.savedText = hfjson::Write(draft.values);
            draft.defaultText = hfjson::Write(draft.defaults);
            if (!strcmp(draft.name, kEquipmentFile))
            {
                FillEquipmentTargets(draft.values);
                const auto filled = hfjson::Write(draft.values);
                draft.dirty = filled != draft.savedText;
                draft.modified = filled != draft.defaultText;
            }
            else
                draft.modified = draft.savedText != draft.defaultText;
        }
        else LogConfigError(draft);
    }
    const bool onShip = api->game_state(mod) == HF_STATE_SHIP;
    const bool resetFile = DrawFileToolbar(draft, onShip);
    DrawFileStatus(draft, onShip);
    if (!draft.editable) return;
    const bool equipment = !strcmp(draft.name, kEquipmentFile);
    bool changed = false;
    if (!strcmp(draft.name, "prices.json"))
    {
        ImGui::BeginDisabled(!onShip);
        if (const char* key = PickPrice(draft.values))
        {
            draft.values.At(key) = hfjson::Value::MakeNumber(0, true);
            draft.search = key;
            changed = true;
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::TextWrapped("%s", SMR_TEXT_PRICES_ADD_HELP);
    }
    if (!equipment && (DrawSettingsSearch(draft.search) || changed)) ImGui::SetNextWindowScroll(ImVec2(-1, 0));
    std::string_view query = draft.search;
    while (!query.empty() && ImCharIsBlankA(query.front())) query.remove_prefix(1);
    while (!query.empty() && ImCharIsBlankA(query.back())) query.remove_suffix(1);
    if (ImGui::BeginChild("Settings fields"))
    {
        if (draft.values.members.empty())
            ImGui::TextWrapped(SMR_TEXT_SETTINGS_EMPTY_FILE);
        ImGui::BeginDisabled(!onShip);
        bool hasMatches = false;
        changed |= equipment ? DrawEquipmentSettings(draft.values) :
            DrawSettings(draft.values, &draft.defaults, query, query.empty(), hasMatches);
        ImGui::EndDisabled();
        if (!equipment && !query.empty() && !hasMatches && !draft.values.members.empty())
            ImGui::TextUnformatted(SMR_TEXT_SETTINGS_SEARCH_NO_MATCH);
    }
    ImGui::EndChild();
    if (resetFile)
    {
        DiscardDeactivatedInput();
        draft.values = draft.defaults;
    }
    if (changed || resetFile)
    {
        const auto text = hfjson::Write(draft.values);
        draft.dirty = text != draft.savedText;
        draft.modified = text != draft.defaultText;
        draft.error.clear();
    }
}

void ConfigFrame(float width, float height)
{
    if (drafts.empty())
        for (size_t i = 0; const char* name = ConfigFileName(i); ++i)
            drafts.push_back(ConfigDraft{name, ConfigTabLabel(name), {}, {}, {}, {}, {}, {}});
    const ShopTheme theme;
    ImGui::SetNextWindowPos(ImVec2(width * 0.5f, height * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(std::min(UiPixels(1020), width), std::min(UiPixels(700), height)), ImGuiCond_Always);
    if (ImGui::Begin(SMR_TEXT_SETTINGS_WINDOW, nullptr,
            ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize |
            ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse))
    {
        UiScaleControls();
        UiFontControls();
        HostConfigSharing();
        if (ShopButton(SMR_TEXT_SETTINGS_LAYOUT_BUTTON, true)) OpenLayout();
        ImGui::SameLine();
        ImGui::TextWrapped(SMR_TEXT_SETTINGS_CLOSE_HELP, LayoutKeyLabel());
        LayoutSaveStatus();
        ImGui::Separator();
        if (ImGui::BeginTabBar("Configuration files", ImGuiTabBarFlags_FittingPolicyScroll))
        {
            if (ImGui::BeginTabItem(SMR_TEXT_SETTINGS_SHORTCUTS_TAB "###ui-layout.json"))
            {
                ImGui::TextUnformatted(SMR_TEXT_SETTINGS_SHORTCUTS_HELP);
                LayoutShortcuts();
                ImGui::EndTabItem();
            }
            for (auto& draft : drafts)
            {
                // Reserve the dirty marker's width even when a file has no pending edits.
                ImGui::SetNextItemWidth(ImGui::TabItemCalcSize(draft.tabLabel.c_str(), true).x);
                const auto flags = draft.dirty ? ImGuiTabItemFlags_UnsavedDocument : ImGuiTabItemFlags_None;
                if (!ImGui::BeginTabItem(draft.tabLabel.c_str(), nullptr, flags)) continue;
                DrawFile(draft);
                ImGui::EndTabItem();
            }
            ImGui::EndTabBar();
        }
    }
    ImGui::End();
}
}
