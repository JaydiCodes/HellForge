#ifdef NDEBUG
#undef NDEBUG
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <string_view>
#include "imgui_internal.h"
#include "json.h"
#include "../overlay/unbalance_frontend.h"
#include "../src/unbalance_pass.h"

struct HfMod { const HfApi* api; };
static std::string folder;
static HfTickCallback tick;
static unsigned registrations, liveWrites, releases;
static uint32_t players = 1, state = HF_STATE_NONE, secondPassive = HF_PASSIVE_KIT;
static double mitigation = 0.55, armor = 0.1;
static bool refuseMitigation;

static void Log(HfMod*, const char*, ...) {}
static const char* ModFolder(HfMod*) { return folder.c_str(); }
static uint32_t State(HfMod*) { return state; }
static int SetPassives(HfMod*, uint32_t kit, uint32_t second)
{
    assert(kit == HF_PASSIVE_KIT && (second == 40 || second == HF_PASSIVE_KIT));
    secondPassive = second;
    return 1;
}
static int GetPassives(HfMod*, HfPassives* out)
{
    *out = {};
    out->players = players;
    out->want_armor = HF_PASSIVE_KIT;
    out->want_second = secondPassive;
    out->held = secondPassive != HF_PASSIVE_KIT;
    return 1;
}
static int OnGameThread(HfMod*, HfTickCallback callback, void*)
{
    ++registrations;
    tick = callback;
    return 1;
}
static int GetLive(HfMod*, HfRef target, const HfField*, HfLiveValue* out)
{
    assert(target == 640 || target == 642);
    const bool knockdown = target == 640;
    out->now = HF_F32(knockdown ? mitigation : armor);
    out->base = HF_F32(knockdown ? 0.55 : 0.1);
    out->mod = "other-balance-mod";
    return 1;
}
static int SetLive(HfMod*, HfRef target, const HfField*, const HfValue* value, uint32_t flags)
{
    assert(target == 640 || target == 642);
    assert(flags == HF_LIVE_SHARED);
    if (target == 640 && refuseMitigation) return 0;
    ++liveWrites;
    if (!value) ++releases;
    if (target == 640) mitigation = value ? value->number : 0.55;
    else armor = value ? value->number : 0.1;
    return HF_APPLIES_NOW;
}
static int GetStat(HfMod*, const HfStat*, HfLiveValue*) { assert(false); return 0; }
static int SetStat(HfMod*, const HfStat*, const HfValue*, uint32_t) { assert(false); return 0; }
static int LoadPackage(HfMod*, uint64_t) { assert(false); return 0; }

static void DrawHost()
{
    ImGui::SetNextWindowPos(ImVec2(0, 0), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(420, 500), ImGuiCond_Always);
    ImGui::Begin("Shared menu");
    UnbalanceMenuDraw();
    ImGui::End();
}

static void Frame()
{
    ImGui::NewFrame();
    DrawHost();
    ImGui::Render();
}

static void ClickMaster()
{
    auto* window = ImGui::FindWindowByName("Shared menu");
    const ImGuiID id = ImHashStr("All changes", 0, window->GetID("UnbalancePass"));
    ImGui::NewFrame();
    GImGui->NavWindow = window;
    GImGui->NavId = id;
    GImGui->NavIdIsAlive = false;
    DrawHost();
    ImGui::Render();
    assert(GImGui->NavIdIsAlive);
    const auto rect = ImGui::WindowRectRelToAbs(window, window->NavRectRel[ImGuiNavLayer_Main]);
    auto& io = ImGui::GetIO();
    io.AddMousePosEvent(rect.Min.x + ImGui::GetFrameHeight() / 2, rect.GetCenter().y);
    Frame();
    io.AddMouseButtonEvent(0, true);
    Frame();
    io.AddMouseButtonEvent(0, false);
    Frame();
    char error[256];
    assert(UnbalanceStatus(error, sizeof error) == UNBALANCE_PENDING);
}

int main(int argc, char** argv)
{
    assert(argc == 2);
    folder = argv[1];
    const std::wstring directory = hfjson::Wide(folder);
    assert(SetEnvironmentVariableW(L"LOCALAPPDATA", directory.c_str()));
    const auto path = directory + L"\\hellforge-jedsdeads-unbalance-pass.json";
    hfjson::Value legacy;
    legacy.kind = hfjson::Value::Object;
    legacy.At("menu_key") = hfjson::Value::MakeString("F7");
    legacy.At("knockdown_mitigation_percent") = hfjson::Value::MakeNumber(73, true);
    legacy.At("projectile_swaps_enabled") = hfjson::Value::MakeBool(false);
    legacy.At("custom") = hfjson::Value::MakeBool(true);
    auto& offSections = legacy.At("disabled_sections");
    offSections.kind = hfjson::Value::Array;
    for (size_t i = 0; i < UNBALANCE_SECTION_COUNT; ++i)
        if (std::string_view(UnbalanceSectionName(i)) != "perks")
            offSections.items.push_back(hfjson::Value::MakeString(UnbalanceSectionName(i)));
    assert(hfjson::WriteAtomically(path, hfjson::Write(legacy)));

    HfApi api{};
    api.version = 9;
    api.size = sizeof api;
    api.log = Log;
    api.mod_folder = ModFolder;
    api.game_state = State;
    api.set_passives = SetPassives;
    api.get_passives = GetPassives;
    api.on_game_thread = OnGameThread;
    api.get_live = GetLive;
    api.set_live = SetLive;
    api.get_stat = GetStat;
    api.set_stat = SetStat;
    api.load_package = LoadPackage;
    HfMod mod{&api};

    assert(ImGui::GetCurrentContext() == nullptr);
    assert(UnbalanceMenuInit(&api, &mod) == 0);
    assert(registrations == 1 && tick && liveWrites == 0 && secondPassive == HF_PASSIVE_KIT);
    assert(UnbalanceMenuKey() == VK_F2);
    std::string text;
    hfjson::Value settings;
    assert(hfjson::ReadFile(path, &text) && hfjson::Parse(text, &settings, nullptr));
    assert(settings.GetString("menu_key") == "F2" && settings.GetBool("custom"));

    tick(&mod, 0.25f, nullptr);
    assert(liveWrites == 0);
    state = HF_STATE_SHIP;
    tick(&mod, 0.25f, nullptr);
    assert(liveWrites == 2 && secondPassive == 40);
    assert(std::fabs(mitigation - 0.27) < 0.00001 && armor == 0.25);
    assert(UnbalanceMitigationStatus() == UNBALANCE_SOLO);

    players = 2;
    state = HF_STATE_MISSION;
    tick(&mod, 0.25f, nullptr);
    assert(liveWrites == 3 && releases == 0 && UnbalanceMitigationStatus() == UNBALANCE_COOP);
    assert(std::fabs(mitigation - 0.4) < 0.00001 && armor == 0.25);
    players = 1;
    state = HF_STATE_SHIP;
    tick(&mod, 0.25f, nullptr);
    assert(liveWrites == 4 && std::fabs(mitigation - 0.27) < 0.00001);

    ImGui::CreateContext();
    auto& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = ImVec2(800, 600);
    unsigned char* pixels;
    int width, height;
    io.Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);
    Frame();

    ClickMaster();
    state = HF_STATE_PREPARE_MISSION;
    tick(&mod, 0.25f, nullptr);
    char error[256];
    assert(UnbalanceStatus(error, sizeof error) == UNBALANCE_REJECTED);
    assert(liveWrites == 4 && secondPassive == 40);
    assert(hfjson::ReadFile(path, &text) && hfjson::Parse(text, &settings, nullptr));
    assert(settings.GetBool("stats_enabled", true));
    state = HF_STATE_SHIP;
    tick(&mod, 0.25f, nullptr);
    Frame();

    ClickMaster();
    refuseMitigation = true;
    tick(&mod, 0.25f, nullptr);
    assert(UnbalanceStatus(error, sizeof error) == UNBALANCE_REJECTED);
    assert(std::string_view(error).find("perk.knock_prone_resistance") != std::string_view::npos);
    assert(std::fabs(mitigation - 0.27) < 0.00001 && armor == 0.25 && secondPassive == 40);
    assert(hfjson::ReadFile(path, &text) && hfjson::Parse(text, &settings, nullptr));
    assert(settings.GetBool("stats_enabled", true));
    Frame();

    ClickMaster();
    refuseMitigation = false;
    tick(&mod, 0.25f, nullptr);
    assert(UnbalanceStatus(error, sizeof error) == UNBALANCE_ACCEPTED);
    assert(mitigation == 0.55 && armor == 0.1 && secondPassive == HF_PASSIVE_KIT);
    assert(hfjson::ReadFile(path, &text) && hfjson::Parse(text, &settings, nullptr));
    assert(!settings.GetBool("stats_enabled", true) && settings.GetBool("custom"));
    assert(settings.GetNumber("knockdown_mitigation_percent") == 73 && !settings.GetBool("projectile_swaps_enabled"));
    assert(GetFileAttributesW((directory + L"\\hellforge-stats.json").c_str()) == INVALID_FILE_ATTRIBUTES);
    ImGui::DestroyContext();
    puts("UnBalance Pass menu/gameplay integration tests passed");
}
