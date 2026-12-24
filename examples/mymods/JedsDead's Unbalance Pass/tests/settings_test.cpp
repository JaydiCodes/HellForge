#ifdef NDEBUG
#undef NDEBUG
#endif
#include <array>
#include <cassert>
#include <cstdio>
#include <cstring>
#include "imgui_internal.h"
#include "../overlay/unbalance_frontend.cpp"

namespace menu = unbalance_menu;
static UnbalanceSelection initial, requested;
static UnbalanceState runtimeState;
static int (*persistSelection)(void*);
static void* persistContext;
static int initResult;
static bool blocked;
static unsigned logs, initCalls, requests;
static const char* fixtureFolder;
static uint32_t gameState = HF_STATE_SHIP;

void UnbalanceDefaultSelection(UnbalanceSelection* out)
{
    out->enabled = out->swaps = 1;
    out->mitigation = UNBALANCE_DEFAULT_MITIGATION;
    std::fill_n(out->sections, UNBALANCE_SECTION_COUNT, 1);
    std::fill_n(out->targets, UNBALANCE_TARGET_COUNT, 1);
}

const char* UnbalanceSectionName(size_t index)
{
    static const auto names = [] {
        std::array<std::string, UNBALANCE_SECTION_COUNT> names;
        names[0] = "enemies";
        names[1] = "weapons";
        for (size_t i = 2; i < names.size(); ++i) names[i] = "section_" + std::to_string(i);
        return names;
    }();
    return names[index].c_str();
}

const UnbalanceTarget* UnbalanceTargetInfo(size_t index)
{
    struct FixtureTargets
    {
        std::array<std::string, UNBALANCE_TARGET_COUNT> names;
        std::array<UnbalanceTarget, UNBALANCE_TARGET_COUNT> targets;
        FixtureTargets()
        {
            for (size_t i = 0; i < names.size(); ++i)
            {
                names[i] = i == 0 ? "lieutenant_artillery" : "target_" + std::to_string(i);
                targets[i] = {i % UNBALANCE_SECTION_COUNT, names[i].c_str(), 1u << HF_APPLIES_RESPAWN};
            }
        }
    };
    static const FixtureTargets fixture;
    return &fixture.targets[index];
}

int UnbalanceInit(const HfApi*, HfMod*, const UnbalanceSelection* selection, int stale)
{
    ++initCalls;
    initial = *selection;
    blocked = stale != 0;
    runtimeState = blocked ? UNBALANCE_BLOCKED : UNBALANCE_READY;
    return initResult;
}

int UnbalanceRequest(const UnbalanceSelection* selection, int (*persist)(void*), void* context)
{
    ++requests;
    assert(runtimeState != UNBALANCE_PENDING && !blocked);
    requested = *selection;
    persistSelection = persist;
    persistContext = context;
    runtimeState = UNBALANCE_PENDING;
    return 1;
}

UnbalanceState UnbalanceStatus(char* error, size_t capacity)
{
    if (runtimeState == UNBALANCE_REJECTED) std::snprintf(error, capacity, "Change refused.");
    return runtimeState;
}
UnbalanceMitigationState UnbalanceMitigationStatus() { return UNBALANCE_SOLO; }
static void Log(HfMod*, const char*, ...) { ++logs; }
static uint32_t State(HfMod*) { return gameState; }
static const char* ModFolder(HfMod*) { return fixtureFolder; }

static void FinishRequest(bool writesSucceeded, bool expectedSuccess)
{
    assert(runtimeState == UNBALANCE_PENDING);
    const bool accepted = writesSucceeded && gameState == HF_STATE_SHIP && persistSelection(persistContext);
    assert(accepted == expectedSuccess);
    runtimeState = accepted ? UNBALANCE_ACCEPTED : UNBALANCE_REJECTED;
}

static hfjson::Value ReadSettings(const std::wstring& path)
{
    std::string text;
    hfjson::Value settings;
    assert(hfjson::ReadFile(path, &text) && hfjson::Parse(text, &settings, nullptr));
    return settings;
}

static float hostHeight = 400;
static bool hostOpen = true;
static void DrawHost()
{
    ImGui::SetNextWindowPos(ImVec2(0, 0), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(390, hostHeight), ImGuiCond_Always);
    ImGui::Begin("Shared menu", &hostOpen, ImGuiWindowFlags_NoSavedSettings);
    const auto* window = ImGui::GetCurrentWindow();
    UnbalanceMenuDraw();
    assert(ImGui::GetCurrentWindow() == window && hostOpen);
    ImGui::End();
}

static void Frame()
{
    ImGui::NewFrame();
    DrawHost();
    ImGui::Render();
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

static void Click(const ImRect& rect)
{
    auto& io = ImGui::GetIO();
    io.AddMousePosEvent(rect.Min.x + ImGui::GetFrameHeight() / 2, rect.GetCenter().y);
    Frame();
    io.AddMouseButtonEvent(0, true);
    Frame();
    io.AddMouseButtonEvent(0, false);
    Frame();
}

int main(int argc, char** argv)
{
    assert(argc == 2);
    const auto directory = hfjson::Wide(argv[1]);
    assert(SetEnvironmentVariableW(L"LOCALAPPDATA", directory.c_str()));
    const auto path = directory + L"\\hellforge-jedsdeads-unbalance-pass.json";
    const auto statsPath = directory + L"\\hellforge-stats.json";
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
    assert(UnbalanceMenuInit(&api, nullptr) == 0);
    assert(initial.mitigation == 60 && initial.enabled && initial.swaps && !blocked && logs == 0);
    assert(UnbalanceMenuKey() == VK_F2 && std::string(UnbalanceMenuKeyLabel()) == "F2");
    assert(ReadSettings(path).GetNumber("knockdown_mitigation_percent") == 60);
    assert(GetFileAttributesW(statsPath.c_str()) == INVALID_FILE_ATTRIBUTES);

    const char* legacy =
        R"({"menu_key":"F7","custom":{"keep":true},"knockdown_mitigation_percent":73,)"
        R"("stats_sync_pending":true,"stats_enabled":false,"projectile_swaps_enabled":false,)"
        R"("disabled_sections":["weapons","future_section"],)"
        R"("disabled_changes":{"enemies":["lieutenant_artillery","future_enemy"]}})";
    assert(hfjson::WriteAtomically(path, legacy));
    const char* oldStats = R"({"format":1,"custom":true})";
    assert(hfjson::WriteAtomically(statsPath, oldStats));
    assert(UnbalanceMenuInit(&api, nullptr) == 0);
    assert(blocked && initial.mitigation == 73 && !initial.enabled && !initial.swaps);
    assert(!initial.sections[1] && !initial.targets[0]);
    auto settings = ReadSettings(path);
    assert(!settings.Find("stats_sync_pending") && settings.GetString("menu_key") == "F2");
    std::string text;
    assert(hfjson::ReadFile(statsPath, &text) && text == oldStats);

    ImGui::CreateContext();
    auto& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = ImVec2(800, 600);
    unsigned char* pixels;
    int width, height;
    io.Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);
    const auto style = ImGui::GetStyle();
    Frame();
    auto* window = ImGui::FindWindowByName("Shared menu");
    assert(window && !ImGui::FindWindowByName("JedsDead's UnBalance Pass"));
    const ImGuiID scope = window->GetID("UnbalancePass");
    const ImGuiID masterId = ImHashStr("All changes", 0, scope);
    Click(ItemRect(window, masterId));
    assert(requests == 0 && hfjson::ReadFile(statsPath, &text) && text == oldStats);
    assert(DeleteFileW(statsPath.c_str()));
    Click(ItemRect(window, masterId));
    assert(requests == 0);

    assert(UnbalanceMenuInit(&api, nullptr) == 0 && !blocked);
    for (uint32_t state : {HF_STATE_NONE, HF_STATE_MISSION, HF_STATE_PREPARE_MISSION, HF_STATE_PREPARE_SHIP})
    {
        gameState = state;
        Click(ItemRect(window, masterId));
        assert(requests == 0 && !menu::controls.enabled);
    }
    gameState = HF_STATE_SHIP;
    Click(ItemRect(window, masterId));
    assert(requests == 1 && runtimeState == UNBALANCE_PENDING && requested.enabled);
    assert(!ReadSettings(path).GetBool("stats_enabled", true));
    Click(ItemRect(window, masterId));
    assert(requests == 1);
    gameState = HF_STATE_PREPARE_MISSION;
    FinishRequest(true, false);
    Frame();
    assert(!menu::controls.enabled && !ReadSettings(path).GetBool("stats_enabled", true));

    gameState = HF_STATE_SHIP;
    Click(ItemRect(window, masterId));
    FinishRequest(false, false);
    Frame();
    assert(!menu::controls.enabled && !ReadSettings(path).GetBool("stats_enabled", true));
    Click(ItemRect(window, masterId));
    assert(UnbalanceMenuSetKey(VK_F11));
    FinishRequest(true, true);
    settings = ReadSettings(path);
    assert(settings.GetBool("stats_enabled") && settings.GetString("menu_key") == "F11");
    assert(settings.Find("disabled_sections")->items[1].text == "future_section");
    assert(settings.Find("disabled_changes")->Find("enemies")->items[1].text == "future_enemy");
    assert(settings.Find("custom")->GetBool("keep"));
    Frame();
    assert(menu::controls.enabled && !menu::controls.sections[1] && !menu::controls.targets[0]);

    menu::settingsPath = directory + L"\\missing\\settings.json";
    Click(ItemRect(window, masterId));
    FinishRequest(true, false);
    Frame();
    assert(menu::controls.enabled && ReadSettings(path).GetBool("stats_enabled"));
    assert(!UnbalanceMenuSetKey(VK_F1) && UnbalanceMenuKey() == VK_F11);
    UnbalanceMenuOpened();
    assert(menu::menuKeyError != nullptr);
    menu::settingsPath = path;

    hostHeight = 580;
    Frame();
    auto* list = ImGui::FindWindowByID(ImHashStr("sections", 0, scope));
    if (!list)
        for (auto* child : GImGui->Windows)
            if (child->ParentWindow == window && std::strstr(child->Name, "/sections_")) list = child;
    assert(list && !(list->ChildFlags & ImGuiChildFlags_Borders));
    const ImGuiID enemyScope = ImHashStr("enemies", 0, list->ID);
    const ImGuiID enemyTree = ImHashStr("enemies", 0, enemyScope);
    Click(ItemRect(list, enemyTree));
    assert(list->StateStorage.GetInt(enemyTree, 0) == 1);
    Click(ItemRect(list, ImHashStr("###lieutenant_artillery", 0, enemyTree)));
    assert(requested.targets[0] && !requested.sections[1] && !requested.swaps);
    FinishRequest(true, true);
    Frame();
    assert(menu::controls.targets[0] && GetFileAttributesW(statsPath.c_str()) == INVALID_FILE_ATTRIBUTES);

    const ImRect slider = ItemRect(window, ImHashStr("##knockdown", 0, scope));
    io.AddMousePosEvent(slider.Min.x + slider.GetWidth() * 0.45f, slider.GetCenter().y);
    Frame();
    io.AddMouseButtonEvent(0, true);
    Frame();
    assert(runtimeState != UNBALANCE_PENDING);
    io.AddMouseButtonEvent(0, false);
    Frame();
    assert(runtimeState == UNBALANCE_PENDING && requested.mitigation != 73);
    FinishRequest(true, true);
    assert(ReadSettings(path).GetNumber("knockdown_mitigation_percent") == requested.mitigation);
    assert(std::memcmp(style.Colors, ImGui::GetStyle().Colors, sizeof style.Colors) == 0);

    // Search lists only matches, opened, without touching the saved selection or the unfiltered list's open state.
    assert(menu::SectionMatches(0) && menu::SectionMatches(1));
    const unsigned requestsBefore = requests;
    Click(ItemRect(window, ImHashStr("##search", 0, scope)));
    io.AddInputCharactersUTF8("ARTILLERY");
    Frame();
    Frame();
    assert(std::string(menu::search) == "ARTILLERY");
    assert(menu::SectionMatches(0) && !menu::SectionMatches(1));
    const ImGuiID foundTree = ImHashStr("enemies", 0, ImHashStr("enemies", 0, ImHashStr("found", 0, list->ID)));
    assert(list->StateStorage.GetInt(foundTree, 0) == 1);
    ItemRect(list, ImHashStr("###lieutenant_artillery", 0, foundTree));
    std::strcpy(menu::search, "projectile");
    assert(menu::SectionMatches(1) && !menu::SectionMatches(0));
    std::strcpy(menu::search, "nothing like this");
    for (size_t i = 0; i < UNBALANCE_SECTION_COUNT; ++i) assert(!menu::SectionMatches(i));
    assert(requests == requestsBefore);
    UnbalanceMenuOpened();
    assert(menu::search[0] == '\0');
    ImGui::DestroyContext();

    assert(!UnbalanceMenuSetKey(0) && !UnbalanceMenuSetKey(VK_F13));
    assert(UnbalanceMenuSetKey(VK_F7));
    assert(UnbalanceMenuInit(&api, nullptr) == 0 && initial.targets[0] && !initial.sections[1]);
    assert(initial.mitigation == requested.mitigation && UnbalanceMenuKey() == VK_F7);
    assert(ReadSettings(path).GetBool("menu_key_explicit"));

    for (const char* invalid : {R"({"menu_key":"F13"})", R"({"menu_key":11})", "{"})
    {
        const unsigned before = logs;
        assert(hfjson::WriteAtomically(path, invalid));
        assert(UnbalanceMenuInit(&api, nullptr) == 0 && initial.mitigation == 60);
        assert(UnbalanceMenuKey() == VK_F2 && logs == before + 1);
        assert(hfjson::ReadFile(path, &text) && text == invalid);
    }
    assert(!UnbalanceMenuSetKey(VK_F4));
    assert(DeleteFileW(path.c_str()));
    puts("UnBalance Pass settings tests passed");
}
