#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <algorithm>
#include <atomic>
#include <cctype>
#include <mutex>
#include <string>
#include <string_view>
#include "imgui.h"
#include "json.h"
#include "theme.h"
#include "unbalance_frontend.h"
#include "unbalance_pass.h"

namespace unbalance_menu
{
struct MenuBinding { unsigned key; const char* label; };
static constexpr MenuBinding defaultMenuBinding{VK_F2, "F2"};
static constexpr MenuBinding menuBindings[] = {
    {VK_F1, "F1"}, defaultMenuBinding, {VK_F3, "F3"},
    {VK_F4, "F4"}, {VK_F5, "F5"}, {VK_F6, "F6"},
    {VK_F7, "F7"}, {VK_F8, "F8"}, {VK_F9, "F9"},
    {VK_F10, "F10"}, {VK_F11, "F11"}, {VK_F12, "F12"}
};
static std::atomic<unsigned> menuHotkey{defaultMenuBinding.key};
struct Host { const HfApi* api; HfMod* mod; };
static Host host;
static std::wstring settingsPath;
static std::mutex settingsMutex;
static UnbalanceSelection committed, controls, pending;
static int mitigationDraft;
static bool requestPending;
static bool staleStats;
static const char* submissionError;
static const char* menuKeyError;
static char search[64];
static constexpr const char* settingKey = "knockdown_mitigation_percent";
static constexpr const char* menuKey = "menu_key";
static constexpr const char* explicitMenuKey = "menu_key_explicit";
static constexpr const char* pendingKey = "stats_sync_pending";

static hfjson::Value settings;
static bool settingsLoaded;

static const MenuBinding* FindBinding(unsigned key)
{
    for (const MenuBinding& binding : menuBindings)
        if (binding.key == key) return &binding;
    return nullptr;
}

static bool IncludesName(const hfjson::Value* list, const char* name)
{
    if (list == nullptr) return false;
    for (const hfjson::Value& item : list->items)
        if (item.kind == hfjson::Value::String && item.text == name) return true;
    return false;
}

static void LoadToggles()
{
    committed.enabled = settings.GetBool("stats_enabled", true);
    committed.swaps = settings.GetBool("projectile_swaps_enabled", true);
    const hfjson::Value* offSections = settings.Find("disabled_sections", hfjson::Value::Array);
    for (size_t section = 0; section < UNBALANCE_SECTION_COUNT; ++section)
        committed.sections[section] = !IncludesName(offSections, UnbalanceSectionName(section));
    const hfjson::Value* changes = settings.Find("disabled_changes", hfjson::Value::Object);
    for (size_t index = 0; index < UNBALANCE_TARGET_COUNT; ++index)
    {
        const UnbalanceTarget& target = *UnbalanceTargetInfo(index);
        const char* name = UnbalanceSectionName(target.section);
        committed.targets[index] = !changes || !IncludesName(changes->Find(name, hfjson::Value::Array), target.name);
    }
}

static bool StoreSettings(hfjson::Value next)
{
    if (!settingsLoaded || settingsPath.empty() || !hfjson::WriteAtomically(settingsPath, hfjson::Write(next))) return false;
    settings = std::move(next);
    return true;
}

static bool CreateDefaultSettings()
{
    hfjson::Value defaults;
    defaults.kind = hfjson::Value::Object;
    defaults.At(menuKey) = hfjson::Value::MakeString(defaultMenuBinding.label);
    defaults.At(settingKey) = hfjson::Value::MakeNumber(UNBALANCE_DEFAULT_MITIGATION, true);
    defaults.At("stats_enabled") = hfjson::Value::MakeBool(true);
    defaults.At("projectile_swaps_enabled") = hfjson::Value::MakeBool(true);
    const std::string text = hfjson::Write(defaults);

    // Another session or an editor may create the file after the first read.
    HANDLE file = CreateFileW(settingsPath.c_str(), GENERIC_WRITE | DELETE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
    {
        const DWORD error = GetLastError();
        if (error == ERROR_FILE_EXISTS || error == ERROR_ALREADY_EXISTS) return true;
        host.api->log(host.mod, "UnBalance Pass: could not create the mod's settings (Windows error %lu).", error);
        return false;
    }

    DWORD written = 0;
    const bool wrote = WriteFile(file, text.data(), static_cast<DWORD>(text.size()), &written, nullptr) != 0;
    if (!wrote || written != text.size())
    {
        const DWORD error = wrote ? ERROR_WRITE_FAULT : GetLastError();
        FILE_DISPOSITION_INFO remove = {TRUE};
        const bool removed = SetFileInformationByHandle(file, FileDispositionInfo, &remove, sizeof remove) != 0;
        CloseHandle(file);
        host.api->log(host.mod, "UnBalance Pass: could not write the mod's default settings (Windows error %lu)%s.",
            error, removed ? "" : "; incomplete file could not be removed");
        return false;
    }
    if (CloseHandle(file)) return true;
    host.api->log(host.mod, "UnBalance Pass: could not close the mod's settings (Windows error %lu).", GetLastError());
    return false;
}

static bool HasInstalledStats(const char* modFolder)
{
    const std::wstring statsPath = hfjson::Wide(modFolder) + L"\\hellforge-stats.json";
    if (GetFileAttributesW(statsPath.c_str()) != INVALID_FILE_ATTRIBUTES) return true;
    const DWORD error = GetLastError();
    if (error == ERROR_FILE_NOT_FOUND) return false;
    host.api->log(host.mod, "UnBalance Pass: cannot check for installed hellforge-stats.json (Windows error %lu).", error);
    return true;
}

static void LoadMenuKey()
{
    const hfjson::Value* value = settings.Find(menuKey);
    if (value == nullptr) return;

    if (value->kind == hfjson::Value::String)
    {
        // Legacy F7 defaults have no marker; an explicitly selected F7 must survive later launches.
        if (value->text == "F7" && !settings.GetBool(explicitMenuKey, false))
        {
            hfjson::Value next = settings;
            next.At(menuKey) = hfjson::Value::MakeString(defaultMenuBinding.label);
            if (!StoreSettings(std::move(next)))
            {
                menuKeyError = "Could not save the F2 menu key. It will be retried next time.";
                host.api->log(host.mod, "UnBalance Pass: could not migrate the menu key to F2.");
            }
            return;
        }
        for (const MenuBinding& binding : menuBindings)
            if (value->text == binding.label)
            {
                menuHotkey = binding.key;
                return;
            }
    }
    host.api->log(host.mod, "UnBalance Pass: invalid menu_key; choose F1 through F12. Using %s.", defaultMenuBinding.label);
}

static void LoadSettings()
{
    wchar_t local[MAX_PATH];
    DWORD size = GetEnvironmentVariableW(L"LOCALAPPDATA", local, MAX_PATH);
    if (!size || size >= MAX_PATH)
    {
        host.api->log(host.mod, "UnBalance Pass: could not locate LOCALAPPDATA for the mod's settings.");
        return;
    }
    settingsPath = std::wstring(local, size) + L"\\hellforge-jedsdeads-unbalance-pass.json";
    std::string text, error;
    bool loaded = hfjson::ReadFile(settingsPath, &text, &error);
    if (!loaded && error == "is missing")
    {
        if (!CreateDefaultSettings()) return;
        loaded = hfjson::ReadFile(settingsPath, &text, &error);
    }
    if (!loaded)
    {
        host.api->log(host.mod, "UnBalance Pass: cannot read the mod's settings: %s.", error.c_str());
        return;
    }
    if (!hfjson::Parse(text, &settings, nullptr) || settings.kind != hfjson::Value::Object)
    {
        settings = hfjson::Value();
        settings.kind = hfjson::Value::Object;
        host.api->log(host.mod, "UnBalance Pass: invalid settings JSON; using defaults.");
        return;
    }
    settingsLoaded = true;
    LoadMenuKey();
    if (const hfjson::Value* mitigation = settings.Find(settingKey))
    {
        const double value = mitigation->AsNumber(-1);
        if (value >= 0 && value <= 100 && value == static_cast<int>(value))
            committed.mitigation = static_cast<int>(value);
        else host.api->log(host.mod, "UnBalance Pass: invalid mitigation setting; using the %d%% default.", UNBALANCE_DEFAULT_MITIGATION);
    }
    LoadToggles();
    if (settings.Find(pendingKey))
    {
        hfjson::Value next = settings;
        next.Erase(pendingKey);
        if (!StoreSettings(std::move(next)))
            host.api->log(host.mod, "UnBalance Pass: could not clear the obsolete stats-file setting.");
    }
}

static int Init(const HfApi* api, HfMod* mod, const char* modFolder)
{
    host = {api, mod};
    menuHotkey = defaultMenuBinding.key;
    settingsPath.clear();
    submissionError = nullptr;
    menuKeyError = nullptr;
    settingsLoaded = false;
    requestPending = false;
    search[0] = '\0';
    settings = hfjson::Value();
    settings.kind = hfjson::Value::Object;
    UnbalanceDefaultSelection(&committed);
    staleStats = HasInstalledStats(modFolder);
    LoadSettings();
    controls = committed;
    mitigationDraft = controls.mitigation;
    const int result = UnbalanceInit(api, mod, &committed, staleStats);
    if (result != 0) host = {};
    return result;
}

static void SetDisabled(hfjson::Value& list, const char* name, bool disabled)
{
    if (list.kind != hfjson::Value::Array)
    {
        list = hfjson::Value();
        list.kind = hfjson::Value::Array;
    }
    auto matches = [name](const hfjson::Value& item) {
        return item.kind == hfjson::Value::String && item.text == name;
    };
    if (disabled)
    {
        if (!IncludesName(&list, name)) list.items.push_back(hfjson::Value::MakeString(name));
    }
    else list.items.erase(std::remove_if(list.items.begin(), list.items.end(), matches), list.items.end());
}

// Run after the game-thread writes succeed so a rejected request never changes saved selections.
static int PersistSelection(void* user)
{
    const auto& selection = *static_cast<const UnbalanceSelection*>(user);
    const std::lock_guard<std::mutex> lock(settingsMutex);
    hfjson::Value next = settings;
    next.At(settingKey) = hfjson::Value::MakeNumber(selection.mitigation, true);
    next.At("stats_enabled") = hfjson::Value::MakeBool(selection.enabled != 0);
    next.At("projectile_swaps_enabled") = hfjson::Value::MakeBool(selection.swaps != 0);
    next.Erase(pendingKey);
    hfjson::Value& offSections = next.At("disabled_sections");
    for (size_t section = 0; section < UNBALANCE_SECTION_COUNT; ++section)
        SetDisabled(offSections, UnbalanceSectionName(section), !selection.sections[section]);
    if (offSections.items.empty()) next.Erase("disabled_sections");

    hfjson::Value& offChanges = next.At("disabled_changes");
    if (offChanges.kind != hfjson::Value::Object)
    {
        offChanges = hfjson::Value();
        offChanges.kind = hfjson::Value::Object;
    }
    for (size_t index = 0; index < UNBALANCE_TARGET_COUNT; ++index)
    {
        const UnbalanceTarget& target = *UnbalanceTargetInfo(index);
        const char* section = UnbalanceSectionName(target.section);
        hfjson::Value& targets = offChanges.At(section);
        SetDisabled(targets, target.name, !selection.targets[index]);
        if (targets.items.empty()) offChanges.Erase(section);
    }
    if (offChanges.members.empty()) next.Erase("disabled_changes");
    if (!StoreSettings(std::move(next))) return 0;
    committed = selection;
    return 1;
}

static void RestoreControls()
{
    const std::lock_guard<std::mutex> lock(settingsMutex);
    controls = committed;
    mitigationDraft = controls.mitigation;
}

static void Submit()
{
    pending = controls;
    requestPending = UnbalanceRequest(&pending, PersistSelection, &pending) != 0;
    submissionError = requestPending ? nullptr : "The game could not accept this change. Saved settings were kept.";
    if (!requestPending) RestoreControls();
}

static UnbalanceState Poll(char* error, size_t capacity)
{
    const UnbalanceState state = UnbalanceStatus(error, capacity);
    if (requestPending && state != UNBALANCE_PENDING)
    {
        requestPending = false;
        RestoreControls();
    }
    return state;
}

static int SetMenuKey(unsigned key)
{
    const MenuBinding* binding = FindBinding(key);
    if (binding == nullptr || host.api == nullptr) return 0;
    const std::lock_guard<std::mutex> lock(settingsMutex);
    hfjson::Value next = settings;
    next.At(menuKey) = hfjson::Value::MakeString(binding->label);
    next.At(explicitMenuKey) = hfjson::Value::MakeBool(true);
    if (!StoreSettings(std::move(next)))
    {
        menuKeyError = "Could not save the menu key. Previous key kept.";
        host.api->log(host.mod, "UnBalance Pass: could not save the menu key. Previous key kept.");
        return 0;
    }
    menuHotkey = binding->key;
    menuKeyError = nullptr;
    return 1;
}

template <typename T>
static bool Toggle(const char* label, T& control)
{
    bool value = control != 0;
    if (!ImGui::Checkbox(label, &value)) return false;
    control = value;
    return true;
}

static void TimingTooltip(const UnbalanceTarget& target)
{
    if (!ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip | ImGuiHoveredFlags_AllowWhenDisabled)) return;
    ImGui::BeginTooltip();
    if (target.timing & (1u << HF_APPLIES_NOW)) ImGui::TextUnformatted("Applies on the next use or hit.");
    if (target.timing & (1u << HF_APPLIES_RESPAWN)) ImGui::TextUnformatted("Re-equip, respawn or call in again.");
    if (target.timing & (1u << HF_APPLIES_MISSION)) ImGui::TextUnformatted("Applies when the next mission loads.");
    ImGui::EndTooltip();
}

static bool Matches(std::string_view name)
{
    const std::string_view query = search;
    const auto same = [](unsigned char left, unsigned char right) { return std::tolower(left) == std::tolower(right); };
    return query.empty() || std::search(name.begin(), name.end(), query.begin(), query.end(), same) != name.end();
}

// A matching section name lists the whole section.
static bool SectionMatches(size_t section)
{
    const char* name = UnbalanceSectionName(section);
    if (Matches(jdmenu::SettingName(name))) return true;
    for (size_t index = 0; index < UNBALANCE_TARGET_COUNT; ++index)
    {
        const UnbalanceTarget& target = *UnbalanceTargetInfo(index);
        if (target.section == section && Matches(jdmenu::SettingName(target.name))) return true;
    }
    return std::string_view(name) == "weapons" && Matches("Projectile swaps");
}

static bool SearchBar()
{
    const float clearWidth = ImGui::CalcTextSize("Clear").x + ImGui::GetStyle().FramePadding.x * 2.0f;
    ImGui::SetNextItemWidth(-clearWidth - ImGui::GetStyle().ItemSpacing.x);
    bool edited = ImGui::InputTextWithHint("##search", "Search changes", search, sizeof search);
    ImGui::SameLine();
    ImGui::BeginDisabled(search[0] == '\0');
    if (ImGui::Button("Clear"))
    {
        search[0] = '\0';
        edited = true;
    }
    ImGui::EndDisabled();
    return edited;
}

static void Opened()
{
    search[0] = '\0';
    mitigationDraft = controls.mitigation;
}

static void Draw()
{
    ImGui::PushID("UnbalancePass");
    const ImVec4 accent = ImGui::GetStyleColorVec4(ImGuiCol_TabSelectedOverline);
    const ImVec4 accentText = ImGui::GetStyleColorVec4(ImGuiCol_NavCursor);
    ImGui::PushStyleColor(ImGuiCol_CheckMark, accentText);
    ImGui::PushStyleColor(ImGuiCol_SliderGrab, accent);
    ImGui::PushStyleColor(ImGuiCol_SliderGrabActive, accentText);
    char error[512] = {};
    const auto state = Poll(error, sizeof error);
    const bool onShip = host.api->game_state(host.mod) == HF_STATE_SHIP;
    const bool ready = state != UNBALANCE_BLOCKED && state != UNBALANCE_WAITING && state != UNBALANCE_PENDING;
    const bool enabled = onShip && ready && settingsLoaded && !staleStats;
    if (staleStats)
        ImGui::TextWrapped("Installed hellforge-stats.json may already be active. Back it up outside the installation, remove it from this mod folder and restart the game.");
    else if (!onShip) ImGui::TextWrapped("Balance changes can only be configured on the Destroyer.");
    else if (!settingsLoaded) ImGui::TextWrapped("Could not load saved settings. Balance controls are disabled.");
    else if (state == UNBALANCE_WAITING && error[0] == '\0') ImGui::TextWrapped("Waiting for game data.");
    else if (state == UNBALANCE_PENDING) ImGui::TextWrapped("Applying changes...");
    else if (state == UNBALANCE_ACCEPTED) ImGui::TextWrapped("Changes saved.");
    if (state == UNBALANCE_MISMATCH) ImGui::TextWrapped("Some game values do not match the saved settings.");
    if (!staleStats && error[0] != '\0') ImGui::TextWrapped("%s", error);
    if (submissionError != nullptr) ImGui::TextWrapped("%s", submissionError);
    if (menuKeyError != nullptr) ImGui::TextWrapped("%s", menuKeyError);

    ImGui::BeginDisabled(!enabled);
    const auto mitigation = UnbalanceMitigationStatus();
    const bool sliderEnabled = enabled && (mitigation == UNBALANCE_SOLO || mitigation == UNBALANCE_REFUSED);
    if (!sliderEnabled) mitigationDraft = controls.mitigation;
    ImGui::SeparatorText("Blunt-Force Mitigation");
    ImGui::TextUnformatted("Knockdown mitigation");
    ImGui::BeginDisabled(!sliderEnabled);
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::SliderInt("##knockdown", &mitigationDraft, 0, 100, "%d%%", ImGuiSliderFlags_AlwaysClamp);
    const bool mitigationChanged = sliderEnabled && ImGui::IsItemDeactivatedAfterEdit() &&
        mitigationDraft != controls.mitigation;
    if (mitigationChanged) controls.mitigation = mitigationDraft;
    ImGui::EndDisabled();
    if (mitigation == UNBALANCE_COOP) ImGui::TextWrapped("Solo only. Co-op uses the balance pass default.");
    if (mitigation == UNBALANCE_MITIGATION_OFF) ImGui::TextWrapped("Enable the Blunt-Force Mitigation perk to adjust this value.");
    if (mitigation == UNBALANCE_MITIGATION_WAITING) ImGui::TextWrapped("Waiting for solo loadout and perk data.");
    if (mitigation == UNBALANCE_REFUSED) ImGui::TextWrapped("The game refused the saved solo mitigation value.");
    if (mitigation == UNBALANCE_RESTORE_REFUSED) ImGui::TextWrapped("Could not restore the balance pass mitigation value.");

    ImGui::SeparatorText("Balance pass changes");
    ImGui::TextWrapped("Some changes need re-equipping, respawning or starting another mission.");
    bool changed = Toggle("All changes", controls.enabled);
    ImGui::EndDisabled();
    // Searching changes nothing, so it stays usable while the toggles are locked.
    const bool searchEdited = SearchBar();
    const bool searching = search[0] != '\0';
    ImGui::BeginDisabled(!enabled || !controls.enabled);
    const float listHeight = std::max(ImGui::GetFrameHeightWithSpacing() * 3.0f, ImGui::GetContentRegionAvail().y);
    if (searchEdited) ImGui::SetNextWindowScroll(ImVec2(-1, 0));
    if (ImGui::BeginChild("sections", ImVec2(0, listHeight)))
    {
        bool found = false;
        // Search results keep their own open state, so clearing the search restores the list as it was.
        if (searching) ImGui::PushID("found");
        for (size_t section = 0; section < UNBALANCE_SECTION_COUNT; ++section)
        {
            if (!SectionMatches(section)) continue;
            found = true;
            const char* name = UnbalanceSectionName(section);
            ImGui::PushID(name);
            changed |= Toggle("##section", controls.sections[section]);
            ImGui::SameLine();
            const std::string label = jdmenu::SettingName(name);
            const bool wholeSection = Matches(label);
            if (searching && searchEdited) ImGui::SetNextItemOpen(true);
            ImGui::PushStyleColor(ImGuiCol_Text, accentText);
            const bool open = ImGui::TreeNodeEx(name,
                ImGuiTreeNodeFlags_FramePadding | ImGuiTreeNodeFlags_SpanAvailWidth, "%s", label.c_str());
            ImGui::PopStyleColor();
            if (open)
            {
                ImGui::BeginDisabled(!controls.sections[section]);
                for (size_t index = 0; index < UNBALANCE_TARGET_COUNT; ++index)
                {
                    const UnbalanceTarget& target = *UnbalanceTargetInfo(index);
                    if (target.section != section) continue;
                    const std::string targetName = jdmenu::SettingName(target.name);
                    if (!wholeSection && !Matches(targetName)) continue;
                    changed |= Toggle((targetName + "###" + target.name).c_str(), controls.targets[index]);
                    TimingTooltip(target);
                }
                if (std::string_view(name) == "weapons" && (wholeSection || Matches("Projectile swaps")))
                {
                    changed |= Toggle("Projectile swaps", controls.swaps);
                    ImGui::SetItemTooltip("Re-equip, respawn or call in again.");
                }
                ImGui::EndDisabled();
                ImGui::TreePop();
            }
            ImGui::PopID();
        }
        if (searching) ImGui::PopID();
        if (!found) ImGui::TextUnformatted("No changes match.");
    }
    ImGui::EndChild();
    ImGui::EndDisabled();
    if (enabled && (changed || mitigationChanged)) Submit();
    ImGui::PopStyleColor(3);
    ImGui::PopID();
}
} // namespace unbalance_menu

int UnbalanceMenuInit(const HfApi* api, HfMod* mod)
{
    if (api == nullptr || api->size < offsetof(HfApi, game_state) + sizeof api->game_state ||
        !api->mod_folder || !api->game_state || !api->log)
        return 1;
    const char* path = api->mod_folder(mod);
    if (path == nullptr || !*path)
    {
        api->log(mod, "UnBalance Pass: could not locate the mod folder.");
        return 1;
    }
    const std::string folder(path);
    return unbalance_menu::Init(api, mod, folder.c_str());
}

void UnbalanceMenuOpened() { unbalance_menu::Opened(); }
void UnbalanceMenuDraw() { unbalance_menu::Draw(); }
unsigned UnbalanceMenuKey() { return unbalance_menu::menuHotkey.load(); }
const char* UnbalanceMenuKeyLabel()
{
    const unbalance_menu::MenuBinding* binding = unbalance_menu::FindBinding(UnbalanceMenuKey());
    return binding == nullptr ? unbalance_menu::defaultMenuBinding.label : binding->label;
}
int UnbalanceMenuSetKey(unsigned key) { return unbalance_menu::SetMenuKey(key); }
