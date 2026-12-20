#ifdef NDEBUG
#undef NDEBUG
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <string>
#include "imgui.h"
#include "json.h"
#include "../overlay/unbalance_frontend.h"
#include "../src/unbalance_pass.h"

struct HfMod { const HfApi* api; };
static std::string folder;
static HfTickCallback tick;
static unsigned registrations, passiveCalls, liveCalls, releases, swapCalls;
static uint32_t players = 1;
static double multiplier = 0.4;

static void Log(HfMod*, const char*, ...) {}
static const char* ModFolder(HfMod*) { return folder.c_str(); }
static int SetPassives(HfMod*, uint32_t armor, uint32_t second)
{
    assert(armor == HF_PASSIVE_KIT && second == 40);
    ++passiveCalls;
    return 1;
}
static int GetPassives(HfMod*, HfPassives* out)
{
    *out = {};
    out->players = players;
    out->want_armor = HF_PASSIVE_KIT;
    out->want_second = 40;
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
    assert(target == 640);
    out->now = HF_F32(multiplier);
    return 1;
}
static int SetLive(HfMod*, HfRef target, const HfField*, const HfValue* value, uint32_t flags)
{
    if (target != 640) { ++swapCalls; return HF_APPLIES_NOW; }
    assert(flags == HF_LIVE_SHARED);
    ++liveCalls;
    if (value) multiplier = value->number;
    else { ++releases; multiplier = 0.4; }
    return HF_APPLIES_NOW;
}
static int GetStat(HfMod*, const HfStat*, HfLiveValue*) { return 0; }
static int SetStat(HfMod*, const HfStat*, const HfValue*, uint32_t) { return HF_APPLIES_NOW; }
static int LoadPackage(HfMod*, uint64_t) { return HF_PACKAGE_LOADING; }

int main(int argc, char** argv)
{
    assert(argc == 2);
    folder = argv[1];
    const std::wstring directory = hfjson::Wide(folder);
    assert(SetEnvironmentVariableW(L"LOCALAPPDATA", directory.c_str()));
    const auto path = directory + L"\\hellforge-jedsdeads-unbalance-pass.json";
    assert(hfjson::WriteAtomically(path,
        R"({"menu_key":"F7","knockdown_mitigation_percent":73,"projectile_swaps_enabled":false,"custom":true})"));
    HfApi api{};
    api.version = 9;
    api.size = sizeof api;
    api.log = Log;
    api.mod_folder = ModFolder;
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
    assert(registrations == 1 && passiveCalls == 1 && tick != nullptr && liveCalls == 0 && swapCalls == 0);
    assert(UnbalanceMenuKey() == VK_F2);
    std::string text;
    hfjson::Value settings;
    assert(hfjson::ReadFile(path, &text) && hfjson::Parse(text, &settings, nullptr));
    assert(settings.GetString("menu_key") == "F2" && settings.GetBool("custom"));

    tick(&mod, 0.0f, nullptr);
    assert(liveCalls == 1 && swapCalls == 0 && std::fabs(multiplier - 0.27) < 0.00001);
    assert(UnbalanceMitigationStatus() == UNBALANCE_SOLO);
    UnbalanceRequestMitigation(80);
    assert(liveCalls == 1);
    tick(&mod, 0.25f, nullptr);
    assert(liveCalls == 2 && std::fabs(multiplier - 0.2) < 0.00001);
    players = 2;
    tick(&mod, 0.25f, nullptr);
    assert(liveCalls == 3 && releases == 1 && UnbalanceMitigationStatus() == UNBALANCE_COOP);
    assert(registrations == 1 && swapCalls == 0);
    puts("UnBalance Pass menu/gameplay integration tests passed");
}
