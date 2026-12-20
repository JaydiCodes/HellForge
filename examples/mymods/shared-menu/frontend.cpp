#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <algorithm>
#include <climits>
#include <cstring>
#include <string>
#include "app.h"
#include "canvas.h"
#include "frontend.h"
#include "json.h"
#include "local_stats.h"
#include "menu.h"
#include "theme.h"
#ifdef JD_MENU_BALANCE
#include "unbalance_frontend.h"
#endif

std::atomic<unsigned> hf_overlay_hotkey{VK_F2};
const char* hf_overlay_key_label = "F2";

namespace
{
struct Shortcut { unsigned key; const char* label; };
constexpr Shortcut shortcuts[] = {
    {VK_F1, "F1"}, {VK_F2, "F2"}, {VK_F3, "F3"}, {VK_F4, "F4"}, {VK_F5, "F5"},
    {VK_F6, "F6"}, {VK_F7, "F7"}, {VK_F8, "F8"}, {VK_F9, "F9"},
    {VK_F10, "F10"}, {VK_F11, "F11"}, {VK_F12, "F12"}
};
constexpr float scale = 1.2f;
constexpr size_t shortcutsPage = static_cast<size_t>(-1);
editorapp::Host host;
std::wstring preferencesPath;
std::string fontData;
ImFont* titleFont;
bool settingsOpen, shortcutSaveFailed;
size_t selectedPage;

const Shortcut* FindShortcut(unsigned key)
{
    for (const Shortcut& shortcut : shortcuts)
        if (shortcut.key == key) return &shortcut;
    return nullptr;
}

const Shortcut* FindShortcut(const std::string& label)
{
    for (const Shortcut& shortcut : shortcuts)
        if (label == shortcut.label) return &shortcut;
    return nullptr;
}

void SetShortcut(const Shortcut& shortcut)
{
    hf_overlay_hotkey = shortcut.key;
    hf_overlay_key_label = shortcut.label;
}

void LoadShortcut()
{
    const Shortcut* fallback = FindShortcut(VK_F2);
#ifdef JD_MENU_BALANCE
    if (const Shortcut* saved = FindShortcut(UnbalanceMenuKey())) fallback = saved;
#endif
    SetShortcut(*fallback);
    wchar_t local[MAX_PATH];
    const DWORD length = GetEnvironmentVariableW(L"LOCALAPPDATA", local, MAX_PATH);
    if (!length || length >= MAX_PATH)
    {
        host.api->log(host.mod, "Shared menu: LOCALAPPDATA is unavailable; the shortcut cannot be saved.");
        return;
    }
    preferencesPath = std::wstring(local, length) + L"\\hellforge-jedsdead-menu.json";
    std::string text, error;
    if (!hfjson::ReadFile(preferencesPath, &text, &error))
    {
        if (error != "is missing") host.api->log(host.mod, "Shared menu: could not read preferences: %s.", error.c_str());
        return;
    }
    hfjson::Value document;
    if (!hfjson::Parse(text, &document, &error) || document.kind != hfjson::Value::Object)
    {
        host.api->log(host.mod, "Shared menu: preferences are invalid; retaining the existing shortcut.");
        return;
    }
    const hfjson::Value* value = document.Find("menu_key");
    const Shortcut* saved = value && value->kind == hfjson::Value::String ? FindShortcut(value->text) : nullptr;
    if (!saved)
        host.api->log(host.mod, "Shared menu: the saved shortcut is invalid; retaining the existing shortcut.");
    else SetShortcut(*saved);
}

bool SaveShortcut(const Shortcut& shortcut)
{
    if (preferencesPath.empty())
    {
        host.api->log(host.mod, "Shared menu: cannot save the shortcut without LOCALAPPDATA.");
        return false;
    }
    hfjson::Value document;
    document.kind = hfjson::Value::Object;
    std::string text, error;
    if (hfjson::ReadFile(preferencesPath, &text, &error))
    {
        if (!hfjson::Parse(text, &document, &error) || document.kind != hfjson::Value::Object)
        {
            host.api->log(host.mod, "Shared menu: cannot overwrite invalid preferences.");
            return false;
        }
    }
    else if (error != "is missing")
    {
        host.api->log(host.mod, "Shared menu: cannot read preferences for saving: %s.", error.c_str());
        return false;
    }
    document.At("menu_key") = hfjson::Value::MakeString(shortcut.label);
    if (!hfjson::WriteAtomically(preferencesPath, hfjson::Write(document)))
    {
        host.api->log(host.mod, "Shared menu: could not save the shortcut.");
        return false;
    }
    SetShortcut(shortcut);
    return true;
}

void PrepareWindow(float width, float height)
{
    ImGui::SetNextWindowPos(ImVec2(width * 0.5f, height * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(std::min(1020.0f * scale, width), std::min(700.0f * scale, height)), ImGuiCond_Always);
}

void Home(float width, float height)
{
    const jdmenu::Theme theme(scale);
    PrepareWindow(width, height);
    if (ImGui::Begin("JedsDead's Mods - Main Menu", nullptr, ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoTitleBar))
    {
        const ImVec2 available = ImGui::GetContentRegionAvail();
        const float left = ImGui::GetCursorPosX();
        ImGui::Dummy(ImVec2(0, std::max(0.0f, available.y * 0.20f)));
        const auto center = [left, available](const char* text) {
            ImGui::SetCursorPosX(left + std::max(0.0f, (available.x - ImGui::CalcTextSize(text).x) * 0.5f));
            ImGui::TextUnformatted(text);
        };
        ImGui::PushStyleColor(ImGuiCol_Text, jdmenu::accentText);
        if (titleFont) ImGui::PushFont(titleFont);
        center("JEDSDEAD'S MODS");
        if (titleFont) ImGui::PopFont();
        ImGui::PopStyleColor();
        ImGui::Dummy(ImVec2(0, 12.0f * scale));
        center("MAIN MENU");
        ImGui::Dummy(ImVec2(0, 32.0f * scale));
        const float buttonWidth = std::min(420.0f * scale, available.x);
        ImGui::SetCursorPosX(left + (available.x - buttonWidth) * 0.5f);
        if (ImGui::Button("Settings", ImVec2(buttonWidth, 54.0f * scale)))
        {
            settingsOpen = true;
            selectedPage = jdmenu::Count() ? 0 : shortcutsPage;
            if (selectedPage != shortcutsPage) jdmenu::Open(selectedPage);
        }
        jdmenu::HoverHighlight("Settings");
        ImGui::Dummy(ImVec2(0, 20.0f * scale));
        char help[80];
        snprintf(help, sizeof help, "%s or Esc closes the menu.", hf_overlay_key_label);
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        center(help);
        ImGui::PopStyleColor();
        if (jdmenu::CompatibilityWarning())
        {
            ImGui::Spacing();
            ImGui::PushStyleColor(ImGuiCol_Text, jdmenu::accentText);
            ImGui::TextWrapped("Some installed JedsDead mods have incompatible menus. Update them to unify their settings.");
            ImGui::PopStyleColor();
        }
    }
    ImGui::End();
}

void ShortcutSettings()
{
    ImGui::SeparatorText("Shortcuts");
    ImGui::TextWrapped("Shortcut changes apply immediately.");
    ImGui::SetNextItemWidth(150.0f * scale);
    if (ImGui::BeginCombo("Menu key", hf_overlay_key_label))
    {
        for (const Shortcut& shortcut : shortcuts)
            if (ImGui::Selectable(shortcut.label, hf_overlay_hotkey == shortcut.key))
                shortcutSaveFailed = !SaveShortcut(shortcut);
        ImGui::EndCombo();
    }
    if (shortcutSaveFailed) ImGui::TextWrapped("Could not save the shortcut. Previous key kept.");
}

void Settings(float width, float height)
{
    const jdmenu::Theme theme(scale);
    PrepareWindow(width, height);
    if (ImGui::Begin("JedsDead's Mods - Settings", nullptr, ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse))
    {
        if (jdmenu::Button("Back", true)) settingsOpen = false;
        ImGui::SameLine();
        ImGui::TextWrapped("Back or Esc returns to the menu. %s closes it.", hf_overlay_key_label);
        ImGui::Separator();
        const float available = ImGui::GetContentRegionAvail().x;
        float sidebar = 200.0f * scale;
        for (size_t i = 0; i < jdmenu::Count(); ++i)
            sidebar = std::max(sidebar, ImGui::CalcTextSize(jdmenu::Name(i)).x + 40.0f * scale);
        sidebar = std::min(sidebar, available * 0.42f);
        const size_t previous = selectedPage;
        if (ImGui::BeginChild("Settings navigation", ImVec2(sidebar, 0), ImGuiChildFlags_Borders))
        {
            ImGui::TextDisabled("GENERAL");
            if (ImGui::Selectable("Shortcuts", selectedPage == shortcutsPage, ImGuiSelectableFlags_None,
                ImVec2(0, 30.0f * scale)))
                selectedPage = shortcutsPage;
            ImGui::Spacing();
            ImGui::TextDisabled("MODS");
            for (size_t i = 0; i < jdmenu::Count(); ++i)
            {
                ImGui::PushID(jdmenu::Id(i));
                const bool selected = selectedPage == i;
                if (selected) ImGui::PushStyleColor(ImGuiCol_Text, jdmenu::accentText);
                if (ImGui::Selectable(jdmenu::Name(i), selected, ImGuiSelectableFlags_None, ImVec2(0, 30.0f * scale)))
                {
                    if (!selected) jdmenu::Open(i);
                    selectedPage = i;
                }
                if (selected) ImGui::PopStyleColor();
                ImGui::PopID();
            }
        }
        ImGui::EndChild();
        ImGui::SameLine();
        if (selectedPage != previous) ImGui::SetNextWindowScroll(ImVec2(-1, 0));
        if (ImGui::BeginChild("Settings content", ImVec2(0, 0), ImGuiChildFlags_Borders))
        {
            const auto& style = ImGui::GetStyle();
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(style.ItemSpacing.x, std::max(style.ItemSpacing.y, 8.0f * scale)));
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,
                ImVec2(style.FramePadding.x, std::max(style.FramePadding.y, (30.0f * scale - ImGui::GetFontSize()) * 0.5f)));
            if (selectedPage == shortcutsPage) ShortcutSettings();
            else if (selectedPage < jdmenu::Count())
            {
                ImGui::PushID(jdmenu::Id(selectedPage));
                ImGui::SeparatorText(jdmenu::Name(selectedPage));
                jdmenu::DrawSettings(selectedPage);
                ImGui::PopID();
            }
            ImGui::PopStyleVar(2);
        }
        ImGui::EndChild();
    }
    ImGui::End();
}
}

namespace editorapp
{
void Init(const Host& context)
{
    host = context;
    preferencesPath.clear();
    shortcutSaveFailed = settingsOpen = false;
    selectedPage = shortcutsPage;
    LoadShortcut();
}
void AddModContent() {}
void ModsChanged() {}
float PixelScale(float, float) { return scale; }
void Tick() {}
void Frame(ImDrawList*, float width, float height, float)
{
    if (!CanOpenOverlay(host.api, host.mod)) { host.close(); return; }
    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false))
    {
        if (settingsOpen) settingsOpen = false;
        else host.close();
        return;
    }
    if (settingsOpen) Settings(width, height);
    else Home(width, height);
}
bool NoticeShown() { return false; }
void Overlay(ImDrawList*, float, float) {}
void Modal(ImDrawList*, float, float, float) {}
void Opened() { settingsOpen = false; }
void Closed() {}
void SaveStatus(bool, const std::string&) {}
}

namespace ui
{
bool BuildFonts(float)
{
    ImGuiIO& io = ImGui::GetIO();
    if (!io.Fonts->Fonts.empty()) return false;
    wchar_t windows[MAX_PATH];
    const UINT length = GetWindowsDirectoryW(windows, MAX_PATH);
    std::string error;
    const bool loaded = length && length < MAX_PATH &&
        hfjson::ReadFile(std::wstring(windows, length) + L"\\Fonts\\verdana.ttf", &fontData, &error);
    bool valid = false;
    if (loaded && fontData.size() > 100 && fontData.size() <= INT_MAX &&
        fontData.compare(0, 4, "\0\1\0\0", 4) == 0)
    {
        DWORD fonts = 0;
        HANDLE resource = AddFontMemResourceEx(fontData.data(), static_cast<DWORD>(fontData.size()), nullptr, &fonts);
        valid = resource && fonts;
        if (resource && !RemoveFontMemResourceEx(resource))
            host.api->log(host.mod, "Shared menu: could not release the font validation resource.");
    }
    if (valid)
    {
        ImFontConfig config;
        config.FontDataOwnedByAtlas = false;
        io.FontDefault = io.Fonts->AddFontFromMemoryTTF(&fontData[0], static_cast<int>(fontData.size()), 23.0f, &config);
        titleFont = io.Fonts->AddFontFromMemoryTTF(&fontData[0], static_cast<int>(fontData.size()), 29.0f, &config);
    }
    if (!io.FontDefault)
    {
        host.api->log(host.mod, "Shared menu: Verdana is unavailable or invalid; using the default font.");
        io.FontDefault = io.Fonts->AddFontDefault();
        titleFont = io.FontDefault;
    }
    if (io.Fonts->Build()) return true;
    host.api->log(host.mod, "Shared menu: the font atlas could not be built; using the default font.");
    io.Fonts->Clear();
    io.FontDefault = io.Fonts->AddFontDefault();
    titleFont = io.FontDefault;
    if (io.Fonts->Build()) return true;
    io.Fonts->Clear();
    io.FontDefault = titleFont = nullptr;
    host.api->log(host.mod, "Shared menu: the default font atlas could not be built.");
    return false;
}
const std::string& FontNote() { static const std::string none; return none; }
}

namespace localstats
{
void SetSandboxSaveFolder(const std::wstring&) {}
bool Pending() { return false; }
bool Save(const std::string&, std::string*) { return false; }
}
