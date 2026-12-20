#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <algorithm>
#include <atomic>
#include <vector>
#include "imgui.h"
#include "json.h"
#include "theme.h"
#include "unbalance_frontend.h"
#include "unbalance_pass.h"
#include "unbalance_stats.inc"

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
static int saved = UNBALANCE_DEFAULT_MITIGATION, draft = saved;
static const char* changeTiming;
static const char* menuKeyError;
static constexpr const char* settingKey = "knockdown_mitigation_percent";
static constexpr const char* menuKey = "menu_key";
static constexpr const char* explicitMenuKey = "menu_key_explicit";
static constexpr const char* pendingKey = "stats_sync_pending";

/* The menu's switches over the balance pass: every section and entry of the built-in stats, each on by default. */
struct StatsTarget { std::string name; bool enabled; };
struct StatsSection { std::string name; bool enabled; std::vector<StatsTarget> targets; };
static hfjson::Value settings;   /* the settings file's document, written back with every change */
static bool settingsLoaded;
static hfjson::Value master;     /* the full balance pass, as built into the DLL */
static bool masterParsed;
static std::vector<StatsSection> sections;
static bool statsEnabled = true; /* the "all together" switch */
static bool swapsEnabled = true; /* the gameplay code's projectile swaps, shown under weapons */
static std::wstring statsPath;

static const MenuBinding* FindBinding(unsigned key)
{
    for (const MenuBinding& binding : menuBindings)
        if (binding.key == key) return &binding;
    return nullptr;
}

static StatsSection* SectionNamed(const std::string& name)
{
    for (StatsSection& section : sections)
        if (section.name == name) return &section;
    return nullptr;
}

static bool SectionOn(const std::string& name)
{
    const StatsSection* section = SectionNamed(name);
    return section == nullptr || section->enabled;
}

static int EffectiveSwaps() { return statsEnabled && swapsEnabled && SectionOn("weapons"); }

static void LoadMaster()
{
    sections.clear();
    std::string error;
    masterParsed = hfjson::Parse(kUnbalanceMasterStats, &master, &error);
    if (!masterParsed)
    {
        host.api->log(host.mod, "UnBalance Pass: the built-in stats did not parse: %s.", error.c_str());
        return;
    }
    for (const auto& member : master.members)
    {
        if (member.first == "format" || member.second.kind != hfjson::Value::Object) continue;
        StatsSection section{member.first, true, {}};
        for (const auto& target : member.second.members) section.targets.push_back({target.first, true});
        sections.push_back(std::move(section));
    }
}

/* The saved switches onto the sections; a name the built-in stats no longer have is dropped. */
static void LoadToggles()
{
    statsEnabled = settings.GetBool("stats_enabled", true);
    swapsEnabled = settings.GetBool("projectile_swaps_enabled", true);
    for (StatsSection& section : sections)
    {
        section.enabled = true;
        for (StatsTarget& target : section.targets) target.enabled = true;
    }
    const hfjson::Value* off = settings.Find("disabled_sections", hfjson::Value::Array);
    if (off != nullptr)
        for (const hfjson::Value& item : off->items)
            if (StatsSection* section = item.kind == hfjson::Value::String ? SectionNamed(item.text) : nullptr)
                section->enabled = false;
    const hfjson::Value* changes = settings.Find("disabled_changes", hfjson::Value::Object);
    if (changes == nullptr) return;
    for (const auto& member : changes->members)
    {
        StatsSection* section = member.second.kind == hfjson::Value::Array ? SectionNamed(member.first) : nullptr;
        if (section == nullptr) continue;
        for (const hfjson::Value& item : member.second.items)
            if (item.kind == hfjson::Value::String)
                for (StatsTarget& target : section->targets)
                    if (target.name == item.text) target.enabled = false;
    }
}

/* Whether hellforge-stats.json would hold the whole pass: then the shipped file is left alone. */
static bool TogglesDefault()
{
    if (!statsEnabled) return false;
    for (const StatsSection& section : sections)
    {
        if (!section.enabled) return false;
        for (const StatsTarget& target : section.targets)
            if (!target.enabled) return false;
    }
    return true;
}

/* The stats file with the disabled parts left out; false when nothing of it is on (the file should be gone). */
static bool DesiredStats(std::string* text)
{
    if (!statsEnabled) return false;
    hfjson::Value document = master;
    bool any = false;
    for (const StatsSection& s : sections)
    {
        if (!s.enabled) { document.Erase(s.name); continue; }
        hfjson::Value* section = document.Find(s.name);
        if (section == nullptr) continue;
        for (const StatsTarget& target : s.targets)
            if (!target.enabled) section->Erase(target.name);
        if (section->members.empty()) document.Erase(s.name);
        else any = true;
    }
    if (!any) return false;
    *text = hfjson::Write(document);
    return true;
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

/* Keep pending changes across sessions, even when the unsaved change restores every default switch. */
static bool SyncStats()
{
    DWORD error = ERROR_SUCCESS;
    std::string desired, current;
    if (statsPath.empty()) error = ERROR_PATH_NOT_FOUND;
    else if (!masterParsed) error = ERROR_INVALID_DATA;
    else if (!DesiredStats(&desired))
    {
        if (!DeleteFileW(statsPath.c_str()))
        {
            error = GetLastError();
            if (error == ERROR_FILE_NOT_FOUND) error = ERROR_SUCCESS;
        }
    }
    else if (!hfjson::ReadFile(statsPath, &current) || current != desired)
    {
        if (!hfjson::WriteAtomically(statsPath, desired)) error = GetLastError();
    }
    if (error != ERROR_SUCCESS)
    {
        host.api->log(host.mod, "UnBalance Pass: could not update hellforge-stats.json (Windows error %lu).", error);
        return false;
    }
    if (settings.GetBool(pendingKey, false))
    {
        hfjson::Value next = settings;
        next.Erase(pendingKey);
        if (!StoreSettings(std::move(next)))
            host.api->log(host.mod, "UnBalance Pass: stats file updated, but could not clear the pending save in settings.");
    }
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

static void Init(const HfApi* api, HfMod* mod, const char* modFolder)
{
    host = {api, mod};
    menuHotkey = defaultMenuBinding.key;
    settingsPath.clear();
    statsPath.clear();
    saved = draft = UNBALANCE_DEFAULT_MITIGATION;
    changeTiming = nullptr;
    menuKeyError = nullptr;
    statsEnabled = swapsEnabled = true;
    settingsLoaded = false;
    settings = hfjson::Value();
    settings.kind = hfjson::Value::Object;
    LoadMaster();
    if (modFolder != nullptr && *modFolder) statsPath = hfjson::Wide(modFolder) + L"\\hellforge-stats.json";
    UnbalanceRequestMitigation(saved);
    UnbalanceSetProjectileSwaps(1);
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
        {
            saved = draft = static_cast<int>(value);
            UnbalanceRequestMitigation(saved);
        }
        else host.api->log(host.mod, "UnBalance Pass: invalid mitigation setting; using the %d%% default.", UNBALANCE_DEFAULT_MITIGATION);
    }
    LoadToggles();
    UnbalanceSetProjectileSwaps(EffectiveSwaps());
    if (settings.GetBool(pendingKey, false) || !TogglesDefault()) SyncStats();
}

static bool WriteSettings(bool statsChanged = false)
{
    hfjson::Value next = settings;
    next.At(settingKey) = hfjson::Value::MakeNumber(draft, true);
    next.At("stats_enabled") = hfjson::Value::MakeBool(statsEnabled);
    next.At("projectile_swaps_enabled") = hfjson::Value::MakeBool(swapsEnabled);
    if (statsChanged) next.At(pendingKey) = hfjson::Value::MakeBool(true);
    hfjson::Value offSections, offChanges;
    offSections.kind = hfjson::Value::Array;
    offChanges.kind = hfjson::Value::Object;
    for (const StatsSection& section : sections)
    {
        if (!section.enabled) offSections.items.push_back(hfjson::Value::MakeString(section.name));
        hfjson::Value targets;
        targets.kind = hfjson::Value::Array;
        for (const StatsTarget& target : section.targets)
            if (!target.enabled) targets.items.push_back(hfjson::Value::MakeString(target.name));
        if (!targets.items.empty()) offChanges.At(section.name) = targets;
    }
    if (offSections.items.empty()) next.Erase("disabled_sections");
    else next.At("disabled_sections") = std::move(offSections);
    if (offChanges.members.empty()) next.Erase("disabled_changes");
    else next.At("disabled_changes") = std::move(offChanges);
    return StoreSettings(std::move(next));
}

/* The slider's save: a failure puts the shown value back. */
static void Save()
{
    changeTiming = nullptr;
    if (!WriteSettings())
    {
        host.api->log(host.mod, "UnBalance Pass: could not save the mitigation setting. Previous setting kept.");
        draft = saved;
        return;
    }
    saved = draft;
    UnbalanceRequestMitigation(saved);
    changeTiming = "Applies now.";
}

static void SaveToggles(bool statsChanged)
{
    changeTiming = nullptr;
    if (!WriteSettings(statsChanged))
    {
        LoadToggles();
        host.api->log(host.mod, "UnBalance Pass: could not save the mod's settings. Previous settings kept.");
        return;
    }
    if (!statsChanged || SyncStats()) changeTiming = "Applies on restart.";
}

static int SetMenuKey(unsigned key)
{
    const MenuBinding* binding = FindBinding(key);
    if (binding == nullptr || host.api == nullptr) return 0;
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

static void Opened() { draft = saved; changeTiming = nullptr; }

static void Draw()
{
    ImGui::PushID("UnbalancePass");
    const ImVec4 accent = ImGui::GetStyleColorVec4(ImGuiCol_TabSelectedOverline);
    const ImVec4 accentText = ImGui::GetStyleColorVec4(ImGuiCol_NavCursor);
    ImGui::PushStyleColor(ImGuiCol_CheckMark, accentText);
    ImGui::PushStyleColor(ImGuiCol_SliderGrab, accent);
    ImGui::PushStyleColor(ImGuiCol_SliderGrabActive, accentText);
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextDisabled("%s", changeTiming ? changeTiming : "Changes save automatically.");
    ImGui::PopTextWrapPos();
    if (menuKeyError != nullptr) ImGui::TextWrapped("%s", menuKeyError);

    const auto state = UnbalanceMitigationStatus();
    const bool enabled = state == UNBALANCE_SOLO || state == UNBALANCE_REFUSED;
    if (!enabled) draft = saved;
    ImGui::SeparatorText("Blunt-Force Mitigation");
    ImGui::TextUnformatted("Knockdown mitigation");
    ImGui::BeginDisabled(!enabled);
    ImGui::SetNextItemWidth(-1.0f);
    if (ImGui::SliderInt("##knockdown", &draft, 0, 100, "%d%%", ImGuiSliderFlags_AlwaysClamp) &&
        enabled && draft != saved) Save();
    ImGui::EndDisabled();
    if (state == UNBALANCE_COOP) ImGui::TextWrapped("Solo only. Co-op uses the balance pass default.");
    if (state == UNBALANCE_WAITING) ImGui::TextWrapped("Waiting for solo loadout and perk data.");
    if (state == UNBALANCE_REFUSED) ImGui::TextWrapped("The game could not apply the saved setting.");
    if (state == UNBALANCE_RESTORE_REFUSED) ImGui::TextWrapped("Could not restore the balance pass default.");

    ImGui::SeparatorText("Balance pass changes");
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextDisabled("Changes apply on restart.");
    ImGui::PopTextWrapPos();
    bool statsChanged = ImGui::Checkbox("All changes", &statsEnabled);
    bool swapsChanged = false;
    ImGui::BeginDisabled(!statsEnabled);
    const float listHeight = std::max(ImGui::GetFrameHeightWithSpacing() * 3.0f, ImGui::GetContentRegionAvail().y);
    if (ImGui::BeginChild("sections", ImVec2(0, listHeight)))
        for (StatsSection& section : sections)
        {
            ImGui::PushID(section.name.c_str());
            statsChanged |= ImGui::Checkbox("##section", &section.enabled);
            ImGui::SameLine();
            const std::string label = jdmenu::SettingName(section.name);
            ImGui::PushStyleColor(ImGuiCol_Text, accentText);
            const bool open = ImGui::TreeNodeEx(section.name.c_str(),
                ImGuiTreeNodeFlags_FramePadding | ImGuiTreeNodeFlags_SpanAvailWidth, "%s", label.c_str());
            ImGui::PopStyleColor();
            if (open)
            {
                ImGui::BeginDisabled(!section.enabled);
                for (StatsTarget& target : section.targets)
                {
                    std::string name = jdmenu::SettingName(target.name);
                    const bool renamed = name != target.name;
                    if (renamed) name += "###" + target.name;
                    statsChanged |= ImGui::Checkbox(name.c_str(), &target.enabled);
                    if (renamed) ImGui::SetItemTooltip("%s", target.name.c_str());
                }
                if (section.name == "weapons") swapsChanged = ImGui::Checkbox("projectile swaps (code)", &swapsEnabled);
                ImGui::EndDisabled();
                ImGui::TreePop();
            }
            ImGui::PopID();
        }
    ImGui::EndChild();
    ImGui::EndDisabled();
    if (statsChanged || swapsChanged) SaveToggles(statsChanged);
    ImGui::PopStyleColor(3);
    ImGui::PopID();
}
} // namespace unbalance_menu

int UnbalanceMenuInit(const HfApi* api, HfMod* mod)
{
    if (api == nullptr || api->size < offsetof(HfApi, mod_folder) + sizeof api->mod_folder || !api->mod_folder)
        return 1;
    const char* path = api->mod_folder(mod);
    if (path == nullptr || !*path)
    {
        if (api->log) api->log(mod, "UnBalance Pass: could not locate the mod folder.");
        return 1;
    }
    const std::string folder(path);
    const int result = UnbalanceInit(api, mod);
    if (result != 0) return result;
    unbalance_menu::Init(api, mod, folder.c_str());
    return 0;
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
