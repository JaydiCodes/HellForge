#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <cstdio>
#include <cstring>
#include "imgui_internal.h"
#include "../overlay/unbalance_frontend.cpp"

namespace editorapp = unbalance_menu;
static int requested;
static int swapsRequested = -1;
static int initResult;
static unsigned logs, initCalls, stateCalls;
static const char* fixtureFolder;
static uint32_t gameState = HF_STATE_SHIP;

int UnbalanceInit(const HfApi*, HfMod*) { ++initCalls; return initResult; }
void UnbalanceRequestMitigation(int percent) { requested = percent; }
void UnbalanceSetProjectileSwaps(int enabled) { swapsRequested = enabled; }
UnbalanceMitigationState UnbalanceMitigationStatus() { return UNBALANCE_SOLO; }
static void Log(HfMod*, const char*, ...) { ++logs; }
static uint32_t State(HfMod*) { ++stateCalls; return gameState; }
static const char* ModFolder(HfMod*) { return fixtureFolder; }

static void Reload(const HfApi& api)
{
    assert(UnbalanceMenuInit(&api, nullptr) == 0);
}

static bool hostOpen = true;
static float hostHeight = 400;
static void DrawHost()
{
    ImGui::SetNextWindowPos(ImVec2(0, 0), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(390, hostHeight), ImGuiCond_Always);
    ImGui::Begin("Shared menu", &hostOpen, ImGuiWindowFlags_NoSavedSettings);
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    const unsigned key = UnbalanceMenuKey();
    UnbalanceMenuDraw();
    assert(ImGui::GetCurrentWindow() == window && UnbalanceMenuKey() == key);
    ImGui::TextUnformatted("Host content after the balance controls");
    ImGui::End();
    assert(hostOpen);
}

static ImGuiWindow* SectionsWindow(ImGuiWindow* parent)
{
    for (ImGuiWindow* window : GImGui->Windows)
        if (window->ParentWindow == parent && std::strstr(window->Name, "/sections_")) return window;
    return nullptr;
}

static ImRect ItemRect(ImGuiWindow* window, ImGuiID id)
{
    ImGui::NewFrame();
    GImGui->NavWindow = window;
    GImGui->NavId = id;
    GImGui->NavIdIsAlive = false;
    DrawHost();
    ImGui::Render();
    assert(GImGui->NavIdIsAlive);
    return ImGui::WindowRectRelToAbs(window, window->NavRectRel[ImGuiNavLayer_Main]);
}

static bool DrawHasColor(ImU32 color)
{
    const ImDrawData* data = ImGui::GetDrawData();
    for (int i = 0; i < data->CmdListsCount; ++i)
        for (const ImDrawVert& vertex : data->CmdLists[i]->VtxBuffer)
            if (vertex.col == color) return true;
    return false;
}

int main(int argc, char** argv)
{
    assert(argc == 2);
    const auto directory = hfjson::Wide(argv[1]);
    assert(SetEnvironmentVariableW(L"LOCALAPPDATA", directory.c_str()));
    HfApi api{};
    api.size = sizeof api;
    api.log = Log;
    api.game_state = State;
    api.mod_folder = ModFolder;
    fixtureFolder = argv[1];
    assert(!UnbalanceMenuSetKey(VK_F2));
    assert(UnbalanceMenuInit(nullptr, nullptr) != 0 && initCalls == 0);
    api.mod_folder = nullptr;
    assert(UnbalanceMenuInit(&api, nullptr) != 0 && initCalls == 0);
    api.mod_folder = ModFolder;
    initResult = 7;
    assert(UnbalanceMenuInit(&api, nullptr) == 7 && initCalls == 1);
    initResult = 0;
    Reload(api);
    assert(requested == 60 && editorapp::draft == 60 && logs == 0);
    assert(UnbalanceMenuKey() == VK_F2 && std::string(UnbalanceMenuKeyLabel()) == "F2");
    const auto path = directory + L"\\hellforge-jedsdeads-unbalance-pass.json";
    std::string text, again;
    hfjson::Value defaults;
    assert(hfjson::ReadFile(path, &text) && hfjson::Parse(text, &defaults, nullptr));
    assert(defaults.GetString("menu_key") == "F2" && defaults.GetNumber("knockdown_mitigation_percent") == 60);
    assert(defaults.GetBool("stats_enabled") && defaults.GetBool("projectile_swaps_enabled"));
    editorapp::draft = 85;
    editorapp::Save();
    assert(requested == 85 && std::string(editorapp::changeTiming) == "Applies now.");
    Reload(api);
    assert(editorapp::draft == 85);
    UnbalanceMenuOpened();
    assert(requested == 85 && editorapp::draft == 85 && editorapp::changeTiming == nullptr);

    editorapp::settingsPath = directory + L"\\missing\\settings.json";
    editorapp::draft = 42;
    editorapp::Save();
    assert(editorapp::changeTiming == nullptr && editorapp::draft == 85 && requested == 85 && logs == 1);

    assert(hfjson::WriteAtomically(path, R"({"knockdown_mitigation_percent":100.5})"));
    Reload(api);
    assert(requested == 60 && logs == 2);
    for (int percent : {0, 60, 70, 100})
    {
        editorapp::draft = percent;
        editorapp::Save();
        Reload(api);
        assert(requested == percent && editorapp::draft == percent);
    }
    editorapp::draft = 60;
    editorapp::Save();

    /* The stats switches: hellforge-stats.json is regenerated from the built-in pass, and left alone on defaults. */
    const std::wstring statsFile = editorapp::statsPath;
    assert(editorapp::masterParsed && !editorapp::sections.empty());
    assert(statsFile == directory + L"\\hellforge-stats.json");
    assert(editorapp::statsEnabled && editorapp::swapsEnabled && swapsRequested == 1);
    assert(GetFileAttributesW(statsFile.c_str()) == INVALID_FILE_ATTRIBUTES);
    auto targetNamed = [](const char* section, const char* name) -> editorapp::StatsTarget* {
        editorapp::StatsSection* s = editorapp::SectionNamed(section);
        if (s == nullptr) return nullptr;
        for (editorapp::StatsTarget& t : s->targets)
            if (t.name == name) return &t;
        return nullptr;
    };
    editorapp::StatsTarget* eagle = targetNamed("enemies", "eagle_bomb");
    assert(eagle != nullptr && editorapp::SectionNamed("weapons") != nullptr);

    /* One entry off: the file appears without it, everything else kept. */
    eagle->enabled = false;
    editorapp::SaveToggles(true);
    assert(std::string(editorapp::changeTiming) == "Applies on restart.");
    hfjson::Value stats;
    assert(hfjson::ReadFile(statsFile, &text) && hfjson::Parse(text, &stats, nullptr));
    assert(stats.GetNumber("format", 0) == 1);
    assert(stats.Find("enemies") != nullptr && stats.Find("enemies")->Find("eagle_bomb") == nullptr);
    assert(stats.Find("enemies")->Find("Charger") != nullptr && stats.Find("weapons") != nullptr);

    /* The switch comes back after a restart, and the regenerated file is not written again. */
    Reload(api);
    eagle = targetNamed("enemies", "eagle_bomb");
    assert(eagle != nullptr && !eagle->enabled && editorapp::statsEnabled);
    assert(hfjson::ReadFile(statsFile, &again) && again == text);

    /* A projectile-only switch must leave a manually edited or replaced stats file alone. */
    assert(hfjson::WriteAtomically(statsFile, kUnbalanceMasterStats));
    editorapp::swapsEnabled = false;
    editorapp::SaveToggles(false);
    assert(swapsRequested == 1 && hfjson::ReadFile(statsFile, &again) && again == kUnbalanceMasterStats);
    assert(std::string(editorapp::changeTiming) == "Applies on restart.");
    Reload(api);
    assert(swapsRequested == 0);
    editorapp::swapsEnabled = true;
    editorapp::SaveToggles(false);
    assert(swapsRequested == 0);

    /* A reinstall ships the full file again: Init filters it back to the saved switches. */
    assert(hfjson::WriteAtomically(statsFile, kUnbalanceMasterStats));
    Reload(api);
    assert(swapsRequested == 1 && hfjson::ReadFile(statsFile, &again) && again == text);

    editorapp::settingsPath = directory + L"\\missing\\settings.json";
    editorapp::statsEnabled = false;
    editorapp::SaveToggles(true);
    assert(editorapp::changeTiming == nullptr && editorapp::statsEnabled && swapsRequested == 1);
    assert(hfjson::ReadFile(statsFile, &again) && again == text);
    editorapp::settingsPath = path;

    /* A reader that denies deletion blocks replacement without losing the requested reset. */
    HANDLE reader = CreateFileW(statsFile.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    assert(reader != INVALID_HANDLE_VALUE);
    targetNamed("enemies", "eagle_bomb")->enabled = true;
    const unsigned beforeFailure = logs;
    editorapp::SaveToggles(true);
    assert(editorapp::changeTiming == nullptr && logs == beforeFailure + 1);
    assert(CloseHandle(reader) && hfjson::ReadFile(statsFile, &again) && again == text);
    Reload(api);
    assert(editorapp::TogglesDefault());
    assert(hfjson::ReadFile(statsFile, &again) && hfjson::Parse(again, &stats, nullptr));
    assert(stats.Find("enemies")->Find("eagle_bomb") != nullptr);

    /* A whole section off. */
    editorapp::SectionNamed("enemies")->enabled = false;
    editorapp::SaveToggles(true);
    assert(hfjson::ReadFile(statsFile, &text) && hfjson::Parse(text, &stats, nullptr));
    assert(stats.Find("enemies") == nullptr && stats.Find("weapons") != nullptr);

    /* The weapons section and the master switch gate the code's projectile swaps on restart. */
    editorapp::SectionNamed("weapons")->enabled = false;
    editorapp::SaveToggles(true);
    assert(swapsRequested == 1);
    Reload(api);
    assert(swapsRequested == 0);
    editorapp::SectionNamed("weapons")->enabled = true;
    editorapp::SaveToggles(true);
    assert(swapsRequested == 0);
    Reload(api);
    assert(swapsRequested == 1);

    /* Everything off: the stats file goes; back on, the whole pass is written again. */
    editorapp::statsEnabled = false;
    editorapp::SaveToggles(true);
    assert(swapsRequested == 1 && GetFileAttributesW(statsFile.c_str()) == INVALID_FILE_ATTRIBUTES);
    Reload(api);
    assert(swapsRequested == 0);
    editorapp::statsEnabled = true;
    editorapp::SectionNamed("enemies")->enabled = true;
    editorapp::SaveToggles(true);
    assert(swapsRequested == 0 && editorapp::TogglesDefault());
    assert(hfjson::ReadFile(statsFile, &text) && hfjson::Parse(text, &stats, nullptr));
    assert(stats.Find("enemies") != nullptr && stats.Find("enemies")->Find("eagle_bomb") != nullptr);
    Reload(api);
    assert(swapsRequested == 1 && hfjson::ReadFile(statsFile, &again) && again == text);
    assert(DeleteFileW(statsFile.c_str()));
    editorapp::settings.At("custom") = hfjson::Value::MakeBool(true);

    ImGui::CreateContext();
    auto& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = ImVec2(800, 600);
    unsigned char* pixels;
    int width, height;
    io.Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);
    auto& style = ImGui::GetStyle();
    const ImVec4 originalCheck = style.Colors[ImGuiCol_CheckMark];
    const ImVec4 originalGrab = style.Colors[ImGuiCol_SliderGrab];
    const ImU32 accent = IM_COL32(250, 219, 67, 255), accentText = IM_COL32(255, 235, 147, 255);
    style.Colors[ImGuiCol_TabSelectedOverline] = ImGui::ColorConvertU32ToFloat4(accent);
    style.Colors[ImGuiCol_NavCursor] = ImGui::ColorConvertU32ToFloat4(accentText);
    ImGui::NewFrame();
    DrawHost();
    ImGui::Render();
    auto* window = ImGui::FindWindowByName("Shared menu");
    assert(window != nullptr && ImGui::FindWindowByName("JedsDead's UnBalance Pass") == nullptr);
    auto* list = SectionsWindow(window);
    assert(list != nullptr && !(list->ChildFlags & ImGuiChildFlags_Borders));
    const float compactHeight = list->Size.y;
    assert(DrawHasColor(accent) && DrawHasColor(accentText));
    assert(std::memcmp(&style.Colors[ImGuiCol_CheckMark], &originalCheck, sizeof originalCheck) == 0);
    assert(std::memcmp(&style.Colors[ImGuiCol_SliderGrab], &originalGrab, sizeof originalGrab) == 0);
    hostHeight = 580;
    ImGui::NewFrame();
    DrawHost();
    ImGui::Render();
    assert(list->Size.y > compactHeight + 100);
    hostHeight = 400;
    const ImGuiID scope = window->GetID("UnbalancePass");
    const ImRect slider = ItemRect(window, ImHashStr("##knockdown", 0, scope));
    io.AddMousePosEvent(slider.Min.x + slider.GetWidth() * 0.45f, slider.GetCenter().y);
    ImGui::NewFrame();
    DrawHost();
    ImGui::Render();
    io.AddMouseButtonEvent(0, true);
    ImGui::NewFrame();
    DrawHost();
    ImGui::Render();
    assert(io.MouseDown[0] && editorapp::saved != 60 && requested == editorapp::draft);
    assert(std::string(editorapp::changeTiming) == "Applies now.");
    const int selected = requested;

    io.AddMouseButtonEvent(0, false);
    ImGui::NewFrame();
    DrawHost();
    ImGui::Render();
    io.AddKeyEvent(ImGuiKey_Escape, true);
    gameState = HF_STATE_PREPARE_MISSION;
    ImGui::NewFrame();
    assert(ImGui::IsKeyPressed(ImGuiKey_Escape, false));
    DrawHost();
    ImGui::Render();
    assert(hostOpen && stateCalls == 0 && UnbalanceMenuKey() == VK_F2);
    io.AddKeyEvent(ImGuiKey_Escape, false);

    const ImRect master = ItemRect(window, ImHashStr("All changes", 0, scope));
    io.AddMousePosEvent(master.Min.x + ImGui::GetFrameHeight() / 2, master.GetCenter().y);
    ImGui::NewFrame();
    DrawHost();
    ImGui::Render();
    auto click = [&io]() {
        io.AddMouseButtonEvent(0, true);
        ImGui::NewFrame();
        DrawHost();
        ImGui::Render();
        io.AddMouseButtonEvent(0, false);
        ImGui::NewFrame();
        DrawHost();
        ImGui::Render();
    };
    click();
    assert(!editorapp::statsEnabled && swapsRequested == 1);
    assert(hfjson::ReadFile(path, &text) && hfjson::Parse(text, &defaults, nullptr));
    assert(!defaults.GetBool("stats_enabled", true) && defaults.GetBool("custom"));
    click();
    assert(editorapp::statsEnabled && swapsRequested == 1);

    hostHeight = 580;
    const ImGuiID enemyScope = ImHashStr("enemies", 0, list->ID);
    const ImGuiID enemyTree = ImHashStr("enemies", 0, enemyScope);
    const ImRect group = ItemRect(list, enemyTree);
    io.AddMousePosEvent(group.Min.x + ImGui::GetFrameHeight() / 2, group.GetCenter().y);
    ImGui::NewFrame();
    DrawHost();
    ImGui::Render();
    click();
    assert(list->StateStorage.GetInt(enemyTree, 0) == 1);
    ImGui::NewFrame();
    ImGui::LogToBuffer(0);
    DrawHost();
    assert(std::strstr(GImGui->LogBuffer.c_str(), "Lieutenant artillery") != nullptr);
    assert(std::strstr(GImGui->LogBuffer.c_str(), "lieutenant_artillery") == nullptr);
    ImGui::LogFinish();
    ImGui::Render();
    editorapp::StatsTarget* firstEnemy = targetNamed("enemies", "lieutenant_artillery");
    assert(firstEnemy != nullptr && firstEnemy->enabled);
    const std::string targetId = "###" + firstEnemy->name;
    const ImRect target = ItemRect(list, ImHashStr(targetId.c_str(), 0, enemyTree));
    io.AddMousePosEvent(target.Min.x + ImGui::GetFrameHeight() / 2, target.GetCenter().y);
    ImGui::NewFrame();
    DrawHost();
    ImGui::Render();
    click();
    assert(!firstEnemy->enabled && hfjson::ReadFile(statsFile, &text) && hfjson::Parse(text, &stats, nullptr));
    assert(stats.Find("enemies")->Find(firstEnemy->name) == nullptr);
    click();
    assert(firstEnemy->enabled);

    const ImRect groupToggle = ItemRect(list, ImHashStr("##section", 0, enemyScope));
    io.AddMousePosEvent(groupToggle.Min.x + ImGui::GetFrameHeight() / 2, groupToggle.GetCenter().y);
    ImGui::NewFrame();
    DrawHost();
    ImGui::Render();
    click();
    assert(!editorapp::SectionNamed("enemies")->enabled);
    click();
    assert(editorapp::SectionNamed("enemies")->enabled);
    assert(DeleteFileW(statsFile.c_str()));

    assert(UnbalanceMenuSetKey(VK_F11));
    assert(UnbalanceMenuKey() == VK_F11 && std::string(UnbalanceMenuKeyLabel()) == "F11");
    assert(hfjson::ReadFile(path, &text) && hfjson::Parse(text, &defaults, nullptr));
    assert(defaults.GetString("menu_key") == "F11" && defaults.GetNumber("knockdown_mitigation_percent") == selected);
    assert(defaults.GetBool("custom") && defaults.GetBool("stats_enabled"));

    assert(!UnbalanceMenuSetKey(0) && !UnbalanceMenuSetKey(VK_F13));
    assert(UnbalanceMenuKey() == VK_F11 && hfjson::ReadFile(path, &again) && again == text);
    const unsigned beforeKeyFailure = logs;
    editorapp::settingsPath = directory + L"\\missing\\settings.json";
    assert(!UnbalanceMenuSetKey(VK_F1));
    assert(editorapp::menuKeyError != nullptr && logs == beforeKeyFailure + 1 && UnbalanceMenuKey() == VK_F11);
    assert(std::string(UnbalanceMenuKeyLabel()) == "F11");
    assert(hfjson::ReadFile(path, &again) && again == text);
    UnbalanceMenuOpened();
    assert(std::string(editorapp::menuKeyError) == "Could not save the menu key. Previous key kept.");
    ImGui::NewFrame();
    DrawHost();
    ImGui::Render();
    editorapp::settingsPath = path;
    assert(UnbalanceMenuSetKey(VK_F11) && editorapp::menuKeyError == nullptr);
    ImGui::DestroyContext();
    Reload(api);
    assert(requested == selected && editorapp::draft == selected && UnbalanceMenuKey() == VK_F11);

    const unsigned beforeMenuKey = logs;
    const char* custom = R"({"menu_key":"F11","custom":true})";
    assert(hfjson::WriteAtomically(path, custom));
    Reload(api);
    assert(UnbalanceMenuKey() == VK_F11 && std::string(UnbalanceMenuKeyLabel()) == "F11");
    assert(requested == 60 && logs == beforeMenuKey);
    assert(hfjson::ReadFile(path, &again) && again == custom);
    editorapp::draft = 80;
    editorapp::Save();
    Reload(api);
    assert(UnbalanceMenuKey() == VK_F11 && requested == 80 && logs == beforeMenuKey);

    const char* legacy =
        R"({"menu_key":"F7","custom":{"keep":true},"knockdown_mitigation_percent":73,)"
        R"("stats_enabled":true,"projectile_swaps_enabled":false,"disabled_sections":["weapons","future_section"],)"
        R"("disabled_changes":{"enemies":["eagle_bomb","future_enemy"],"custom_section":["custom_change"]}})";
    assert(hfjson::WriteAtomically(path, legacy));
    Reload(api);
    assert(UnbalanceMenuKey() == VK_F2 && std::string(UnbalanceMenuKeyLabel()) == "F2");
    assert(requested == 73 && swapsRequested == 0 && !editorapp::SectionNamed("weapons")->enabled);
    assert(!targetNamed("enemies", "eagle_bomb")->enabled);
    assert(hfjson::ReadFile(path, &again) && hfjson::Parse(again, &defaults, nullptr));
    assert(defaults.GetString("menu_key") == "F2" && defaults.GetNumber("knockdown_mitigation_percent") == 73);
    assert(defaults.Find("custom", hfjson::Value::Object)->GetBool("keep"));
    assert(defaults.Find("disabled_sections", hfjson::Value::Array)->items[0].text == "weapons");
    assert(defaults.Find("disabled_changes", hfjson::Value::Object)->Find("enemies")->items[0].text == "eagle_bomb");
    assert(UnbalanceMenuSetKey(VK_F4) && hfjson::ReadFile(path, &again) && hfjson::Parse(again, &defaults, nullptr));
    assert(defaults.Find("disabled_sections")->items[1].text == "future_section");
    assert(defaults.Find("disabled_changes")->Find("enemies")->items[1].text == "future_enemy");
    assert(defaults.Find("disabled_changes")->Find("custom_section")->items[0].text == "custom_change");
    assert(DeleteFileW(statsFile.c_str()));

    const char* lockedLegacy = R"({"menu_key":"F7","custom":123})";
    assert(hfjson::WriteAtomically(path, lockedLegacy));
    HANDLE settingsReader = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    assert(settingsReader != INVALID_HANDLE_VALUE);
    const unsigned beforeMigrationFailure = logs;
    Reload(api);
    assert(UnbalanceMenuKey() == VK_F2 && logs == beforeMigrationFailure + 1 && editorapp::menuKeyError != nullptr);
    UnbalanceMenuOpened();
    assert(std::string(editorapp::menuKeyError) == "Could not save the F2 menu key. It will be retried next time.");
    assert(hfjson::ReadFile(path, &again) && again == lockedLegacy);
    assert(CloseHandle(settingsReader));
    Reload(api);
    assert(editorapp::menuKeyError == nullptr && hfjson::ReadFile(path, &again));
    assert(hfjson::Parse(again, &defaults, nullptr) && defaults.GetString("menu_key") == "F2");
    assert(defaults.GetNumber("custom") == 123);

    assert(UnbalanceMenuSetKey(VK_F7));
    Reload(api);
    assert(UnbalanceMenuKey() == VK_F7 && std::string(UnbalanceMenuKeyLabel()) == "F7");
    assert(hfjson::ReadFile(path, &again) && hfjson::Parse(again, &defaults, nullptr));
    assert(defaults.GetBool("menu_key_explicit") && defaults.GetNumber("custom") == 123);

    for (const editorapp::MenuBinding& binding : editorapp::menuBindings)
    {
        if (binding.key == VK_F7) continue;
        const std::string valid = std::string("{\"menu_key\":\"") + binding.label + "\",\"custom\":true}";
        assert(hfjson::WriteAtomically(path, valid));
        Reload(api);
        assert(UnbalanceMenuKey() == binding.key && std::string(UnbalanceMenuKeyLabel()) == binding.label);
        assert(hfjson::ReadFile(path, &again) && again == valid);
    }

    for (const char* invalid : {R"({"menu_key":"F13"})", R"({"menu_key":11})"})
    {
        const unsigned beforeInvalid = logs;
        assert(hfjson::WriteAtomically(path, invalid));
        Reload(api);
        assert(UnbalanceMenuKey() == VK_F2 && std::string(UnbalanceMenuKeyLabel()) == "F2" && logs == beforeInvalid + 1);
    }

    const unsigned beforeInvalidJson = logs;
    assert(hfjson::WriteAtomically(path, "{"));
    Reload(api);
    assert(logs == beforeInvalidJson + 1 && hfjson::ReadFile(path, &again) && again == "{");
    assert(!UnbalanceMenuSetKey(VK_F4) && logs == beforeInvalidJson + 2);
    assert(hfjson::ReadFile(path, &again) && again == "{");
    assert(DeleteFileW(path.c_str()));

    assert(SetEnvironmentVariableW(L"LOCALAPPDATA", (directory + L"\\missing").c_str()));
    const unsigned beforeFailedCreate = logs;
    Reload(api);
    assert(logs == beforeFailedCreate + 1 && UnbalanceMenuKey() == VK_F2 && requested == 60);
    puts("UnBalance Pass settings tests passed");
}
