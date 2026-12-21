#include "frontend_internal.h"
#include "../../text/settings.h"
#include "../../config/config_path.h"
#include "equipment_settings.h"
#include "upgrade_settings.h"
#include "json.h"
#include "menu.h"
#include "theme.h"
#include "imgui_internal.h"
#include "misc/cpp/imgui_stdlib.h"
#include <algorithm>
#include <cmath>
#include <string_view>

namespace editorapp
{
struct ConfigDraft
{
    const char* name;
    const char* title;
    hfjson::Value values, defaults;
    std::string error, savedText, defaultText, search, group;
    EquipmentSettingsState equipment;
    UpgradeSettingsState upgrades;
    bool loaded = false;
    bool editable = false;
    bool dirty = false;
    bool modified = false;
};

static std::vector<ConfigDraft> drafts;
static size_t selectedSection;
static constexpr size_t noMod = static_cast<size_t>(-1);
static size_t selectedMod = noMod;

void ResetConfigDrafts() { drafts.clear(); selectedSection = 0; selectedMod = noMod; }
bool ConfigHasUnsavedChanges()
{
    return std::any_of(drafts.begin(), drafts.end(), [](const auto& draft) { return draft.dirty; });
}

static const char* ConfigSectionTitle(const char* name)
{
    static constexpr struct { const char* file; const char* title; } tabs[] = {
        {"destroyer-upgrades.json", SMR_TEXT_TAB_DESTROYER_UPGRADES},
        {"equipment-upgrades.json", SMR_TEXT_TAB_EQUIPMENT_UPGRADES},
        {"exchange-rates.json", SMR_TEXT_TAB_EXCHANGE_RATES},
        {"helldiver-upgrades.json", SMR_TEXT_TAB_HELLDIVER_UPGRADES},
        {"kill-rewards.json", SMR_TEXT_TAB_KILL_REWARDS},
        {"mission-rewards.json", SMR_TEXT_TAB_MISSION_REWARDS},
        {"modded-content.json", SMR_TEXT_TAB_MODDED_CONTENT},
        {"prices.json", SMR_TEXT_TAB_PRICES},
        {"stratagem-upgrades.json", SMR_TEXT_TAB_STRATAGEM_UPGRADES},
    };
    for (const auto& tab : tabs)
        if (strcmp(tab.file, name) == 0) return tab.title;
    return name;
}

static bool IsUpgradeDraft(const ConfigDraft& draft)
{
    return !strcmp(draft.name, kEquipmentFile) || IsUpgradeSettings(draft.name);
}

static bool ResetSettingButton(const hfjson::Value* original, bool modified, bool editable)
{
    const char* label = original ? SMR_TEXT_SETTING_RESET "###reset-setting" : SMR_TEXT_SETTING_REMOVE "###reset-setting";
    const bool pressed = ShopButton(label, modified && editable);
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip | ImGuiHoveredFlags_AllowWhenDisabled))
    {
        if (original) ImGui::SetTooltip(SMR_TEXT_SETTING_RESET_TO_DEFAULT,
            original->IsNull() ? SMR_TEXT_SETTING_INHERIT : original->text.c_str());
        else ImGui::SetTooltip(SMR_TEXT_SETTING_REMOVE_CUSTOM);
    }
    return pressed;
}

void DiscardDeactivatedInput()
{
    // ImGui can replay the last text edit after focus moves from the field to a reset button.
    GImGui->InputTextDeactivatedState.ID = 0;
}

void DrawCurrentValue(const HfLiveValue* current)
{
    if (current && std::isfinite(current->now.number))
        ImGui::TextDisabled(SMR_TEXT_SETTINGS_CURRENT_VALUE,
            current->now.type == HF_TYPE_F32 ? 9 : 10, current->now.number);
    else
        ImGui::TextDisabled("%s", SMR_TEXT_SETTINGS_CURRENT_UNAVAILABLE);
}

static bool MatchesSetting(std::string_view name, std::string_view query)
{
    const auto fold = [](char c) { return c == '_' ? ' ' : ImToUpper(c); };
    return std::search(name.begin(), name.end(), query.begin(), query.end(),
        [fold](char left, char right) { return fold(left) == fold(right); }) != name.end();
}

std::string SettingName(const std::string& key)
{
    return jdmenu::SettingName(key);
}

static bool MatchesSettingPath(const std::string& path, const std::string& key, std::string_view query)
{
    const std::string fullName = path + " " + key;
    while (!query.empty())
    {
        while (!query.empty() && ImCharIsBlankA(query.front())) query.remove_prefix(1);
        const auto end = query.find_first_of(" \t");
        const auto word = query.substr(0, end);
        if (!word.empty() && !MatchesSetting(fullName, word)) return false;
        if (end == std::string_view::npos) break;
        query.remove_prefix(end + 1);
    }
    return true;
}

static void DrawSettingHeading(const std::string& path)
{
    ImGui::Separator();
    ImGui::PushStyleColor(ImGuiCol_Text, kAccentText);
    ImGui::TextWrapped("%s", path.c_str());
    ImGui::PopStyleColor();
}

bool DrawConfigField(const std::string& key, const std::string& label, hfjson::Value& value,
    const hfjson::Value* original, bool editable, bool form, bool inherit, bool& remove, const char* inheritedHint)
{
    const bool canInherit = inherit || (original && (original->IsNull() || key == "delay_ms"));
    if (value.kind != hfjson::Value::Number && !(canInherit && value.IsNull()))
    {
        ImGui::TextWrapped(SMR_TEXT_SETTING_UNSUPPORTED_VALUE, key.c_str());
        return false;
    }
    const ImGuiInputTextFlags flags = ImGuiInputTextFlags_CharsScientific |
        ImGuiInputTextFlags_AutoSelectAll | (editable ? 0 : ImGuiInputTextFlags_ReadOnly);
    const auto& style = ImGui::GetStyle();
    const float available = ImGui::GetContentRegionAvail().x;
    const float resetWidth = std::max(ImGui::CalcTextSize(SMR_TEXT_SETTING_RESET).x,
        ImGui::CalcTextSize(SMR_TEXT_SETTING_REMOVE).x) + 2 * style.FramePadding.x;
    const bool inlineReset = available >= UiPixels(50) + resetWidth + style.ItemSpacing.x;
    const float inputWidth = form ? std::max(1.0f, available - (inlineReset ? resetWidth + style.ItemSpacing.x : 0)) :
        std::min(UiPixels(125), std::max(UiPixels(50), available - resetWidth - style.ItemSpacing.x));
    const float labelWidth = available - inputWidth - resetWidth - 2 * style.ItemSpacing.x;
    const bool inlineField = !form && labelWidth >= UiPixels(100);
    const float labelX = ImGui::GetCursorPosX();
    bool modified = !original || original->kind != value.kind || original->text != value.text;
    if (modified) ImGui::PushStyleColor(ImGuiCol_Text, kAccentText);
    if (inlineField) ImGui::PushTextWrapPos(labelX + labelWidth);
    ImGui::AlignTextToFramePadding();
    ImGui::TextWrapped("%s%s", label.c_str(),
        modified ? (original ? SMR_TEXT_SETTING_MODIFIED_SUFFIX : SMR_TEXT_SETTING_CUSTOM_SUFFIX) : "");
    if (inlineField) ImGui::PopTextWrapPos();
    if (modified) ImGui::PopStyleColor();
    if (label != key) ImGui::SetItemTooltip(SMR_TEXT_SETTING_KEY, key.c_str());
    if (inlineField) ImGui::SameLine(labelX + labelWidth + style.ItemSpacing.x);
    ImGui::SetNextItemWidth(inputWidth);
    bool changed = false;
    if (canInherit)
    {
        if (ImGui::InputTextWithHint("##value", inheritedHint ? inheritedHint : SMR_TEXT_SETTING_INHERIT,
                &value.text, flags))
        {
            value.kind = value.text.empty() ? hfjson::Value::Null : hfjson::Value::Number;
            changed = true;
        }
    }
    else changed = ImGui::InputText("##value", &value.text, flags);
    modified = !original || original->kind != value.kind || original->text != value.text;
    if (form ? inlineReset : available >= inputWidth + resetWidth + style.ItemSpacing.x) ImGui::SameLine();
    if (ResetSettingButton(original, modified, editable))
    {
        DiscardDeactivatedInput();
        if (original) value = *original;
        else remove = true;
        changed = true;
    }
    return changed;
}

static bool DrawSettings(hfjson::Value& object, const hfjson::Value* defaults,
    std::string_view query, const std::string& path, const std::string& group, bool& hasMatches, bool editable)
{
    bool changed = false;
    bool headingShown = false;
    for (auto it = object.members.begin(); it != object.members.end();)
    {
        auto& member = *it;
        auto& value = member.second;
        if (!group.empty() && member.first != group)
        {
            ++it;
            continue;
        }
        ImGui::PushID(member.first.c_str());
        const auto* original = defaults ? defaults->Find(member.first) : nullptr;
        const auto name = SettingName(member.first);
        bool remove = false;
        if (value.kind == hfjson::Value::Object)
        {
            const auto childPath = path.empty() ? name : path + " / " + name;
            ImGui::PushID("section");
            if (value.members.empty() && query.empty())
            {
                DrawSettingHeading(childPath);
                ImGui::PushTextWrapPos(0);
                ImGui::TextDisabled("%s", SMR_TEXT_SETTINGS_EMPTY_GROUP);
                ImGui::PopTextWrapPos();
                hasMatches = true;
            }
            const bool childChanged = DrawSettings(value, original, query, childPath, {}, hasMatches, editable);
            changed |= childChanged;
            remove = childChanged && !original && value.members.empty();
            ImGui::PopID();
            headingShown = false;
        }
        else if (MatchesSettingPath(path, member.first, query))
        {
            if (!path.empty() && !headingShown)
            {
                DrawSettingHeading(path);
                headingShown = true;
            }
            hasMatches = true;
            changed |= DrawConfigField(member.first, name, value, original, editable, false, false, remove);
        }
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
    const auto& style = ImGui::GetStyle();
    const float saveWidth = ImGui::CalcTextSize(SMR_TEXT_SETTINGS_SAVE_FILE).x + 2 * style.FramePadding.x;
    const float resetWidth = ImGui::CalcTextSize(SMR_TEXT_SETTINGS_RESET_FILE).x + 2 * style.FramePadding.x;
    const float available = ImGui::GetContentRegionAvail().x - 2 * style.WindowPadding.x;
    const bool inlineActions = available >= saveWidth + resetWidth + style.ItemSpacing.x;
    const int rows = inlineActions ? 1 : 2;
    const float height = rows * ImGui::GetFrameHeight() + (rows - 1) * style.ItemSpacing.y + 2 * style.WindowPadding.y;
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
        if (inlineActions) ImGui::SameLine();
        resetFile = ShopButton(SMR_TEXT_SETTINGS_RESET_FILE, draft.editable && draft.modified && onShip);
        ImGui::SetItemTooltip(SMR_TEXT_SETTINGS_RESET_FILE_HELP);
    }
    ImGui::EndChild();
    return resetFile;
}

static void DrawFileStatus(const ConfigDraft& draft, bool onShip)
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
        if (draft.error.empty() && state != SMR_CONFIG_UNCHANGED)
        {
            const bool warning = state == SMR_CONFIG_FAILED || state == SMR_CONFIG_RESTART;
            if (warning) ImGui::PushStyleColor(ImGuiCol_Text, kWarning);
            ImGui::TextWrapped("%s", status);
            if (warning) ImGui::PopStyleColor();
        }
    }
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

static bool DrawSettingsGroup(ConfigDraft& draft, float width)
{
    const auto isGroup = [](const auto& member) { return member.second.kind == hfjson::Value::Object; };
    const auto selected = std::find_if(draft.values.members.begin(), draft.values.members.end(), [&](const auto& member) {
        return isGroup(member) && member.first == draft.group;
    });
    const bool removed = !draft.group.empty() && selected == draft.values.members.end();
    if (selected == draft.values.members.end()) draft.group.clear();
    if (std::none_of(draft.values.members.begin(), draft.values.members.end(), isGroup)) return removed;
    ImGui::SetNextItemWidth(width);
    const auto preview = draft.group.empty() ? std::string(SMR_TEXT_SETTINGS_ALL_GROUPS) : SettingName(draft.group);
    const bool open = ImGui::BeginCombo("##settings-group", preview.c_str());
    ImGui::SetItemTooltip("%s", SMR_TEXT_SETTINGS_GROUP_HELP);
    if (!open) return removed;
    bool changed = false;
    if (ImGui::Selectable(SMR_TEXT_SETTINGS_ALL_GROUPS, draft.group.empty()) && !draft.group.empty())
    {
        draft.group.clear();
        changed = true;
    }
    for (const auto& member : draft.values.members)
    {
        if (!isGroup(member)) continue;
        const auto label = SettingName(member.first) + "###" + member.first;
        if (ImGui::Selectable(label.c_str(), draft.group == member.first) && draft.group != member.first)
        {
            draft.group = member.first;
            changed = true;
        }
    }
    ImGui::EndCombo();
    return changed || removed;
}

static const char* PickPrice(const hfjson::Value& prices, bool editable)
{
    static ImGuiTextFilter filter;
    if (!BeginLoadoutPicker(SMR_TEXT_PRICES_ADD_ITEM, "price-picker", SMR_TEXT_PRICES_FIND_ITEM, filter, editable)) return nullptr;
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
    const bool upgrades = IsUpgradeSettings(draft.name);
    const bool structured = equipment || upgrades;
    bool changed = false;
    if (!strcmp(draft.name, "mission-rewards.json"))
        ImGui::TextWrapped("%s", SMR_TEXT_MISSION_REWARD_HELP);
    if (!strcmp(draft.name, "prices.json"))
    {
        const float helpWidth = ImGui::CalcTextSize(SMR_TEXT_PRICES_ADD_HELP).x;
        const float buttonWidth = ImGui::CalcTextSize(SMR_TEXT_PRICES_ADD_ITEM).x +
            2 * ImGui::GetStyle().FramePadding.x;
        const bool inlineHelp = ImGui::GetContentRegionAvail().x >= helpWidth + buttonWidth + ImGui::GetStyle().ItemSpacing.x;
        if (const char* key = PickPrice(draft.values, onShip))
        {
            draft.values.At(key) = hfjson::Value::MakeNumber(0, true);
            draft.search = key;
            changed = true;
        }
        if (inlineHelp) ImGui::SameLine();
        ImGui::TextWrapped("%s", SMR_TEXT_PRICES_ADD_HELP);
    }
    bool filterChanged = false;
    if (!structured)
    {
        const auto& style = ImGui::GetStyle();
        const float available = ImGui::GetContentRegionAvail().x;
        const float groupWidth = std::min(UiPixels(210), available * 0.4f);
        const float clearWidth = ImGui::CalcTextSize(SMR_TEXT_SETTINGS_CLEAR_SEARCH).x + 2 * style.FramePadding.x;
        const bool groups = std::any_of(draft.values.members.begin(), draft.values.members.end(),
            [](const auto& member) { return member.second.kind == hfjson::Value::Object; });
        const bool inlineFilters = groups &&
            available >= groupWidth + UiPixels(140) + clearWidth + 2 * style.ItemSpacing.x;
        filterChanged = DrawSettingsGroup(draft, inlineFilters ? groupWidth : -FLT_MIN);
        if (inlineFilters) ImGui::SameLine();
        filterChanged |= DrawSettingsSearch(draft.search);
    }
    if (filterChanged || changed) ImGui::SetNextWindowScroll(ImVec2(-1, 0));
    std::string_view query = draft.search;
    while (!query.empty() && ImCharIsBlankA(query.front())) query.remove_prefix(1);
    while (!query.empty() && ImCharIsBlankA(query.back())) query.remove_suffix(1);
    const float remaining = ImGui::GetWindowHeight() - ImGui::GetCursorPosY() - ImGui::GetStyle().WindowPadding.y;
    if (ImGui::BeginChild("Settings fields", ImVec2(0, std::max(UiPixels(140), remaining))))
    {
        if (draft.values.members.empty())
            ImGui::TextWrapped(SMR_TEXT_SETTINGS_EMPTY_FILE);
        bool hasMatches = false;
        if (equipment) changed |= DrawEquipmentSettings(draft.values, draft.equipment, onShip);
        else if (upgrades) changed |= DrawUpgradeSettings(draft.name, draft.values, draft.defaults, draft.upgrades, onShip);
        else
        {
            ImGui::BeginDisabled(!onShip);
            changed |= DrawSettings(draft.values, &draft.defaults, query, {}, draft.group, hasMatches, onShip);
            ImGui::EndDisabled();
        }
        if (!structured && !query.empty() && !hasMatches && !draft.values.members.empty())
            ImGui::TextUnformatted(SMR_TEXT_SETTINGS_SEARCH_NO_MATCH);
    }
    ImGui::EndChild();
    if (resetFile)
    {
        DiscardDeactivatedInput();
        draft.values = draft.defaults;
        draft.equipment = {};
        draft.upgrades = {};
    }
    if (changed || resetFile)
    {
        const auto text = hfjson::Write(draft.values);
        draft.dirty = text != draft.savedText;
        draft.modified = text != draft.defaultText;
        draft.error.clear();
    }
}

static std::string NavigationLabel(const char* title, const char* id, bool dirty, float width)
{
    const float markerWidth = ImGui::CalcTextSize(" *").x;
    std::string label = WrapLabel(title, std::max(1.0f, width - markerWidth));
    if (dirty) label += " *";
    return label + "###" + id;
}

static void NavigationItem(const char* title, const char* id, size_t section, bool dirty = false)
{
    const auto& style = ImGui::GetStyle();
    const float width = std::max(1.0f, ImGui::GetContentRegionAvail().x - 2 * style.FramePadding.x);
    const auto label = NavigationLabel(title, id, dirty, width);
    const float height = std::max(UiPixels(30), ImGui::CalcTextSize(label.c_str(), nullptr, true).y + 2 * style.FramePadding.y);
    const bool selected = selectedMod == noMod && selectedSection == section;
    if (selected) ImGui::PushStyleColor(ImGuiCol_Text, kAccentText);
    if (ImGui::Selectable(label.c_str(), selected, ImGuiSelectableFlags_None, ImVec2(0, height)))
    {
        selectedSection = section;
        selectedMod = noMod;
    }
    if (selected) ImGui::PopStyleColor();
    if (dirty) ImGui::SetItemTooltip("%s", SMR_TEXT_SETTINGS_UNSAVED);
}

static void ModNavigationItem(size_t index)
{
    const char* id = jdmenu::Id(index);
    const auto& style = ImGui::GetStyle();
    const float width = std::max(1.0f, ImGui::GetContentRegionAvail().x - 2 * style.FramePadding.x);
    const auto label = NavigationLabel(jdmenu::Name(index), id, false, width);
    const float height = std::max(UiPixels(30), ImGui::CalcTextSize(label.c_str(), nullptr, true).y + 2 * style.FramePadding.y);
    const bool selected = selectedMod == index;
    if (selected) ImGui::PushStyleColor(ImGuiCol_Text, kAccentText);
    if (ImGui::Selectable(label.c_str(), selected, ImGuiSelectableFlags_None, ImVec2(0, height)))
    {
        if (!selected) jdmenu::Open(index);
        selectedMod = index;
    }
    if (selected) ImGui::PopStyleColor();
}

static void DrawDiscardPrompt(float width)
{
    if (!ConfigExitPending()) return;
    if (!ImGui::IsPopupOpen(SMR_TEXT_SETTINGS_DISCARD_TITLE))
        ImGui::OpenPopup(SMR_TEXT_SETTINGS_DISCARD_TITLE);
    ImGui::SetNextWindowSize(ImVec2(std::min(UiPixels(520), width), 0), ImGuiCond_Appearing);
    if (!ImGui::BeginPopupModal(SMR_TEXT_SETTINGS_DISCARD_TITLE, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
    ImGui::TextUnformatted(SMR_TEXT_SETTINGS_DISCARD_LIST);
    for (const auto& draft : drafts)
        if (draft.dirty) ImGui::BulletText("%s", draft.title);
    ImGui::TextWrapped("%s", SMR_TEXT_SETTINGS_DISCARD_HELP);
    const bool keep = ShopButton(SMR_TEXT_SETTINGS_KEEP_EDITING, true, true);
    ImGui::SetItemDefaultFocus();
    ImGui::SameLine();
    const bool discard = ShopButton(SMR_TEXT_SETTINGS_DISCARD, true);
    if (keep || discard || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
    {
        ImGui::CloseCurrentPopup();
        if (discard) ConfirmConfigExit();
        else CancelConfigExit();
    }
    ImGui::EndPopup();
}

void ConfigFrame(float width, float height)
{
    if (drafts.empty())
        for (size_t i = 0; const char* name = ConfigFileName(i); ++i)
            drafts.push_back(ConfigDraft{name, ConfigSectionTitle(name), {}, {}, {}, {}, {}, {}});
    const ShopTheme theme;
    PrepareMenuWindow(width, height);
    if (ImGui::Begin(SMR_TEXT_SETTINGS_WINDOW, nullptr,
            ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize |
            ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse))
    {
        if (ShopButton(SMR_TEXT_MENU_BACK, true))
        {
            BackMenu();
            ImGui::End();
            return;
        }
        ImGui::SameLine();
        ImGui::TextWrapped(SMR_TEXT_SETTINGS_CLOSE_HELP, hf_overlay_key_label);
        if (jdmenu::CompatibilityWarning())
        {
            ImGui::PushStyleColor(ImGuiCol_Text, kWarning);
            ImGui::TextWrapped("Some installed JedsDead mods have incompatible menus. Update them to unify their settings.");
            ImGui::PopStyleColor();
        }
        ImGui::Separator();
        const float available = ImGui::GetContentRegionAvail().x;
        float sidebar = UiPixels(200);
        for (const auto& draft : drafts)
            sidebar = std::max(sidebar, ImGui::CalcTextSize(draft.title).x + UiPixels(40));
        for (size_t i = 0; i < jdmenu::Count(); ++i)
            if (strcmp(jdmenu::Id(i), "jedsdead.spend-my-resources") != 0)
                sidebar = std::max(sidebar, ImGui::CalcTextSize(jdmenu::Name(i)).x + UiPixels(40));
        sidebar = std::min(sidebar, available * 0.42f);
        const size_t previousSection = selectedSection;
        const size_t previousMod = selectedMod;
        if (ImGui::BeginChild("Settings navigation", ImVec2(sidebar, 0), ImGuiChildFlags_Borders))
        {
            ImGui::TextDisabled("%s", SMR_TEXT_SETTINGS_GENERAL);
            NavigationItem(SMR_TEXT_SETTINGS_DISPLAY, "display", 0);
            NavigationItem(SMR_TEXT_SETTINGS_SHORTCUTS_TAB, "ui-layout.json", 1);
            NavigationItem(SMR_TEXT_SETTINGS_HOSTING, "hosting", 2);
            ImGui::Spacing();
            ImGui::TextDisabled("%s", SMR_TEXT_SETTINGS_GAMEPLAY);
            for (size_t i = 0; i < drafts.size(); ++i)
                if (!IsUpgradeDraft(drafts[i]))
                    NavigationItem(drafts[i].title, drafts[i].name, i + 3, drafts[i].dirty);
            ImGui::Spacing();
            ImGui::TextDisabled("%s", SMR_TEXT_SETTINGS_UPGRADES);
            for (size_t i = 0; i < drafts.size(); ++i)
                if (IsUpgradeDraft(drafts[i]))
                    NavigationItem(drafts[i].title, drafts[i].name, i + 3, drafts[i].dirty);
            bool heading = false;
            for (size_t i = 0; i < jdmenu::Count(); ++i)
            {
                if (strcmp(jdmenu::Id(i), "jedsdead.spend-my-resources") == 0) continue;
                if (!heading)
                {
                    ImGui::Spacing();
                    ImGui::TextDisabled("OTHER MODS");
                    heading = true;
                }
                ModNavigationItem(i);
            }
        }
        ImGui::EndChild();
        ImGui::SameLine();
        if (selectedSection != previousSection || selectedMod != previousMod) ImGui::SetNextWindowScroll(ImVec2(-1, 0));
        if (ImGui::BeginChild("Settings content", ImVec2(0, 0), ImGuiChildFlags_Borders))
        {
            const auto& style = ImGui::GetStyle();
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(style.ItemSpacing.x, std::max(style.ItemSpacing.y, UiPixels(8))));
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,
                ImVec2(style.FramePadding.x, std::max(style.FramePadding.y, (UiPixels(30) - ImGui::GetFontSize()) * 0.5f)));
            if (selectedMod != noMod)
            {
                ImGui::PushID(jdmenu::Id(selectedMod));
                ImGui::SeparatorText(jdmenu::Name(selectedMod));
                jdmenu::DrawSettings(selectedMod);
                ImGui::PopID();
            }
            else if (selectedSection == 0)
            {
                ImGui::SeparatorText(SMR_TEXT_SETTINGS_DISPLAY);
                ImGui::PushTextWrapPos(0);
                ImGui::TextDisabled("%s", SMR_TEXT_SETTINGS_IMMEDIATE);
                ImGui::PopTextWrapPos();
                UiScaleControls();
                UiFontControls();
                ImGui::SeparatorText(SMR_TEXT_SETTINGS_LAYOUT_BUTTON);
                ImGui::TextWrapped("%s", SMR_TEXT_SETTINGS_PANEL_HELP);
                if (ShopButton(SMR_TEXT_SETTINGS_LAYOUT_BUTTON, true)) OpenLayout();
                LayoutSaveStatus();
            }
            else if (selectedSection == 1)
            {
                ImGui::PushID("ui-layout.json");
                ImGui::SeparatorText(SMR_TEXT_SETTINGS_SHORTCUTS_TAB);
                ImGui::TextWrapped("%s", SMR_TEXT_SETTINGS_SHORTCUTS_HELP);
                LayoutShortcuts();
                ImGui::PopID();
            }
            else if (selectedSection == 2)
            {
                ImGui::SeparatorText(SMR_TEXT_SETTINGS_HOSTING);
                ImGui::PushTextWrapPos(0);
                ImGui::TextDisabled("%s", SMR_TEXT_SETTINGS_IMMEDIATE);
                ImGui::PopTextWrapPos();
                HostConfigSharing();
                ImGui::TextWrapped("%s", SMR_TEXT_HOST_SHARING_HELP);
            }
            else if (selectedSection - 3 < drafts.size())
            {
                auto& draft = drafts[selectedSection - 3];
                ImGui::PushID(draft.name);
                ImGui::SeparatorText(draft.title);
                if (draft.dirty)
                {
                    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kAccentText), "%s", SMR_TEXT_SETTINGS_UNSAVED);
                    ImGui::SetItemTooltip("%s", draft.name);
                }
                else ImGui::TextDisabled("%s", draft.name);
                DrawFile(draft);
                ImGui::PopID();
            }
            ImGui::PopStyleVar(2);
        }
        ImGui::EndChild();
        DrawDiscardPrompt(width);
    }
    ImGui::End();
}
}
