#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <cstdio>
#include "imgui_internal.h"
#include "../overlay/unbalance_frontend.cpp"

static int requested;
static int swapsRequested = -1;
static unsigned logs;
static uint32_t gameState = HF_STATE_SHIP;

void UnbalanceRequestMitigation(int percent) { requested = percent; }
void UnbalanceSetProjectileSwaps(int enabled) { swapsRequested = enabled; }
UnbalanceMitigationState UnbalanceMitigationStatus() { return UNBALANCE_SOLO; }
static void Log(HfMod*, const char*, ...) { ++logs; }
static uint32_t State(HfMod*) { return gameState; }

int main(int argc, char** argv)
{
    assert(argc == 2);
    const auto directory = hfjson::Wide(argv[1]);
    assert(SetEnvironmentVariableW(L"LOCALAPPDATA", directory.c_str()));
    HfApi api{};
    api.log = Log;
    api.game_state = State;
    const editorapp::Host host{&api, nullptr, argv[1], {}, nullptr, nullptr, nullptr};

    assert(CanOpenOverlay(&api, nullptr));
    gameState = HF_STATE_PREPARE_MISSION;
    assert(!CanOpenOverlay(&api, nullptr));
    gameState = HF_STATE_MISSION;
    assert(CanOpenOverlay(&api, nullptr));

    editorapp::Init(host);
    assert(requested == 60 && editorapp::draft == 60 && logs == 0);
    assert(hf_overlay_hotkey == VK_F7 && std::string(hf_overlay_key_label) == "F7");
    const auto path = directory + L"\\hellforge-jedsdeads-unbalance-pass.json";
    std::string text, again;
    hfjson::Value defaults;
    assert(hfjson::ReadFile(path, &text) && hfjson::Parse(text, &defaults, nullptr));
    assert(defaults.GetString("menu_key") == "F7" && defaults.GetNumber("knockdown_mitigation_percent") == 60);
    assert(defaults.GetBool("stats_enabled") && defaults.GetBool("projectile_swaps_enabled"));
    editorapp::draft = 85;
    editorapp::Save();
    assert(requested == 85 && std::string(editorapp::changeTiming) == "Applies now.");
    editorapp::Init(host);
    assert(editorapp::draft == 85);
    editorapp::Opened();
    assert(requested == 85 && editorapp::draft == 85 && editorapp::changeTiming == nullptr);

    editorapp::settingsPath = directory + L"\\missing\\settings.json";
    editorapp::draft = 42;
    editorapp::Save();
    assert(editorapp::changeTiming == nullptr && editorapp::draft == 85 && requested == 85 && logs == 1);

    assert(hfjson::WriteAtomically(path, R"({"knockdown_mitigation_percent":100.5})"));
    editorapp::Init(host);
    assert(requested == 60 && logs == 2);
    for (int percent : {0, 60, 70, 100})
    {
        editorapp::draft = percent;
        editorapp::Save();
        editorapp::Init(host);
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
    editorapp::Init(host);
    eagle = targetNamed("enemies", "eagle_bomb");
    assert(eagle != nullptr && !eagle->enabled && editorapp::statsEnabled);
    assert(hfjson::ReadFile(statsFile, &again) && again == text);

    /* A projectile-only switch must leave a manually edited or replaced stats file alone. */
    assert(hfjson::WriteAtomically(statsFile, kUnbalanceMasterStats));
    editorapp::swapsEnabled = false;
    editorapp::SaveToggles(false);
    assert(swapsRequested == 1 && hfjson::ReadFile(statsFile, &again) && again == kUnbalanceMasterStats);
    assert(std::string(editorapp::changeTiming) == "Applies on restart.");
    editorapp::Init(host);
    assert(swapsRequested == 0);
    editorapp::swapsEnabled = true;
    editorapp::SaveToggles(false);
    assert(swapsRequested == 0);

    /* A reinstall ships the full file again: Init filters it back to the saved switches. */
    assert(hfjson::WriteAtomically(statsFile, kUnbalanceMasterStats));
    editorapp::Init(host);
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
    editorapp::Init(host);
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
    editorapp::Init(host);
    assert(swapsRequested == 0);
    editorapp::SectionNamed("weapons")->enabled = true;
    editorapp::SaveToggles(true);
    assert(swapsRequested == 0);
    editorapp::Init(host);
    assert(swapsRequested == 1);

    /* Everything off: the stats file goes; back on, the whole pass is written again. */
    editorapp::statsEnabled = false;
    editorapp::SaveToggles(true);
    assert(swapsRequested == 1 && GetFileAttributesW(statsFile.c_str()) == INVALID_FILE_ATTRIBUTES);
    editorapp::Init(host);
    assert(swapsRequested == 0);
    editorapp::statsEnabled = true;
    editorapp::SectionNamed("enemies")->enabled = true;
    editorapp::SaveToggles(true);
    assert(swapsRequested == 0 && editorapp::TogglesDefault());
    assert(hfjson::ReadFile(statsFile, &text) && hfjson::Parse(text, &stats, nullptr));
    assert(stats.Find("enemies") != nullptr && stats.Find("enemies")->Find("eagle_bomb") != nullptr);
    editorapp::Init(host);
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
    ImGui::NewFrame();
    ImGui::SetNextWindowPos(ImVec2(0, 0));
    editorapp::Frame(nullptr, 800, 600, 1);
    ImGui::Render();
    auto* window = ImGui::FindWindowByName("JedsDead's UnBalance Pass");
    const auto& style = ImGui::GetStyle();
    io.AddMousePosEvent(window->Pos.x + 200, window->Pos.y + window->TitleBarHeight +
        style.WindowPadding.y + ImGui::GetTextLineHeightWithSpacing() + ImGui::GetFrameHeight() / 2);
    ImGui::NewFrame();
    editorapp::Frame(nullptr, 800, 600, 1);
    ImGui::Render();
    io.AddMouseButtonEvent(0, true);
    ImGui::NewFrame();
    editorapp::Frame(nullptr, 800, 600, 1);
    ImGui::Render();
    assert(io.MouseDown[0] && editorapp::saved != 60 && requested == editorapp::draft);
    assert(std::string(editorapp::changeTiming) == "Applies now.");
    const int selected = requested;

    io.AddMouseButtonEvent(0, false);
    ImGui::NewFrame();
    editorapp::Frame(nullptr, 800, 600, 1);
    ImGui::Render();
    io.AddMousePosEvent(window->Pos.x + style.WindowPadding.x + 40,
        window->Pos.y + window->Size.y - style.WindowPadding.y - ImGui::GetFrameHeight() / 2);
    ImGui::NewFrame();
    editorapp::Frame(nullptr, 800, 600, 1);
    ImGui::Render();
    io.AddMouseButtonEvent(0, true);
    ImGui::NewFrame();
    editorapp::Frame(nullptr, 800, 600, 1);
    ImGui::Render();
    io.AddMouseButtonEvent(0, false);
    ImGui::NewFrame();
    editorapp::Frame(nullptr, 800, 600, 1);
    ImGui::Render();
    auto* popup = ImGui::FindWindowByName("##Combo_00");
    assert(popup != nullptr && popup->Active);
    ImGui::NewFrame();
    editorapp::Frame(nullptr, 800, 600, 1);
    ImGui::Render();
    io.AddMousePosEvent(popup->Pos.x + style.WindowPadding.x + 20,
        popup->Pos.y + style.WindowPadding.y + 3 * ImGui::GetTextLineHeightWithSpacing() + ImGui::GetTextLineHeight() / 2);
    ImGui::NewFrame();
    editorapp::Frame(nullptr, 800, 600, 1);
    ImGui::Render();
    io.AddMouseButtonEvent(0, true);
    ImGui::NewFrame();
    editorapp::Frame(nullptr, 800, 600, 1);
    ImGui::Render();
    io.AddMouseButtonEvent(0, false);
    ImGui::NewFrame();
    editorapp::Frame(nullptr, 800, 600, 1);
    ImGui::Render();
    assert(hf_overlay_hotkey == VK_F11 && std::string(hf_overlay_key_label) == "F11");
    assert(hfjson::ReadFile(path, &text) && hfjson::Parse(text, &defaults, nullptr));
    assert(defaults.GetString("menu_key") == "F11" && defaults.GetNumber("knockdown_mitigation_percent") == selected);
    assert(defaults.GetBool("custom") && defaults.GetBool("stats_enabled"));

    const unsigned beforeKeyFailure = logs;
    editorapp::settingsPath = directory + L"\\missing\\settings.json";
    editorapp::SaveMenuKey(editorapp::menuBindings[0]);
    assert(editorapp::menuKeySaveFailed && logs == beforeKeyFailure + 1 && hf_overlay_hotkey == VK_F11);
    assert(std::string(hf_overlay_key_label) == "F11");
    assert(hfjson::ReadFile(path, &again) && again == text);
    editorapp::settingsPath = path;
    ImGui::DestroyContext();
    editorapp::Init(host);
    assert(requested == selected && editorapp::draft == selected && hf_overlay_hotkey == VK_F11);

    const unsigned beforeMenuKey = logs;
    const char* custom = R"({"menu_key":"F11","custom":true})";
    assert(hfjson::WriteAtomically(path, custom));
    editorapp::Init(host);
    assert(hf_overlay_hotkey == VK_F11 && std::string(hf_overlay_key_label) == "F11");
    assert(requested == 60 && logs == beforeMenuKey);
    assert(hfjson::ReadFile(path, &again) && again == custom);
    editorapp::draft = 80;
    editorapp::Save();
    editorapp::Init(host);
    assert(hf_overlay_hotkey == VK_F11 && requested == 80 && logs == beforeMenuKey);

    for (const char* invalid : {R"({"menu_key":"F8"})", R"({"menu_key":11})"})
    {
        const unsigned beforeInvalid = logs;
        assert(hfjson::WriteAtomically(path, invalid));
        editorapp::Init(host);
        assert(hf_overlay_hotkey == VK_F7 && std::string(hf_overlay_key_label) == "F7" && logs == beforeInvalid + 1);
    }

    const unsigned beforeInvalidJson = logs;
    assert(hfjson::WriteAtomically(path, "{"));
    editorapp::Init(host);
    assert(logs == beforeInvalidJson + 1 && hfjson::ReadFile(path, &again) && again == "{");
    assert(DeleteFileW(path.c_str()));

    assert(SetEnvironmentVariableW(L"LOCALAPPDATA", (directory + L"\\missing").c_str()));
    const unsigned beforeFailedCreate = logs;
    editorapp::Init(host);
    assert(logs == beforeFailedCreate + 1 && hf_overlay_hotkey == VK_F7 && requested == 60);
    puts("UnBalance Pass settings tests passed");
}
