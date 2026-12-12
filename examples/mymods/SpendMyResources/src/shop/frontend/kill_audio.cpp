#include "frontend_internal.h"
#include "sounds.h"
#include <cstring>

namespace
{
// Both the ship and mission UI banks carry this cue.
constexpr char kBlipEvent[] = "ui_generic_select";
constexpr uintptr_t kUiSound = 0x1327F50, kWwiseApi = 0x3326318, kGame = 0x3326340;
editorapp::PostKillAudio postEvent;
uintptr_t wwiseGlobal, gameGlobal;
volatile LONG blipPending;
uint32_t audioState;
bool reportedFailure;

template <typename T> bool Read(const HfApi* api, uintptr_t address, T& out)
{
    return api->read(address, &out, sizeof out) == 0;
}

void PostKillBlip(HfMod* mod, float, void*)
{
    const auto* api = HF_API(mod);
    const uint32_t state = api->game_state(mod);
    const bool pending = InterlockedExchange(&blipPending, 0) != 0;
    if (state != audioState)
    {
        audioState = state;
        reportedFailure = false;
    }
    if (state != HF_STATE_MISSION || !pending) return;
    uintptr_t table = 0, context = 0, world = 0;
    using MenuObject = uint64_t (*)(void*);
    MenuObject menuObject = nullptr;
    const bool ready = Read(api, wwiseGlobal, table) && table && Read(api, gameGlobal, context) && context &&
        Read(api, context + 0x10F8, world) && world && Read(api, table + 0x288, menuObject) && menuObject;
    const uint64_t object = ready ? menuObject(reinterpret_cast<void*>(world)) : 0;
    const char* failure = "no active Wwise world or source";
    if (object && object != UINT32_MAX && object != UINT64_MAX)
    {
        // The Stingray wrapper can return a queued request ID for an event Wwise has not loaded.
        if (postEvent(hf_wwise_id(kBlipEvent), object, 0, nullptr, nullptr, 0, nullptr, 0)) return;
        failure = "Wwise returned no playing ID";
    }
    if (!reportedFailure) api->log(mod, "Cannot play kill reward Wwise cue %s: %s.", kBlipEvent, failure);
    reportedFailure = true;
}
}

void editorapp::QueueKillBlip()
{
    InterlockedExchange(&blipPending, 1);
}

bool editorapp::InitKillAudio(const HfApi* api, HfMod* mod, PostKillAudio post)
{
    size_t size = 0;
    const uintptr_t base = api->module_base ? api->module_base("game.dll", &size) : 0;
    // Validate the stock UI routine's references before asking it for the registered menu object.
    if (!base || size < kGame + sizeof(uintptr_t) || !api->code_matches ||
        std::strcmp(api->build_id(), "25480438") ||
        !api->code_matches(base + kUiSound + 0xF,
            "48 8B 05 B2 E3 FF 01 8B DA 48 8B 0D D1 E3 FF 01 48 8B 90 88 02 00 00 48 8B 89 F8 10 00 00 48 8B B0 38 03 00 00"))
    {
        api->log(mod, "Kill reward audio disabled: the game's Wwise UI path does not match.");
        return false;
    }
    if (!post)
    {
        api->log(mod, "Kill reward audio disabled: the native Wwise PostEvent export is unavailable.");
        return false;
    }
    postEvent = post;
    wwiseGlobal = base + kWwiseApi;
    gameGlobal = base + kGame;
    if (hf_on_game_thread(mod, PostKillBlip, nullptr))
    {
        api->log(mod, "Kill reward audio disabled: game-thread callback refused.");
        return false;
    }
    return true;
}

namespace sounds
{
bool Init(const HfApi* api, HfMod* mod)
{
    const auto dll = GetModuleHandleW(L"wwise_pluginw64_release.dll");
    const auto post = dll ? reinterpret_cast<editorapp::PostKillAudio>(
        GetProcAddress(dll, "?PostEvent@SoundEngine@AK@@YAII_KIP6AXW4AkCallbackType@@PEAUAkCallbackInfo@@@ZPEAXIPEAUAkExternalSourceInfo@@I@Z")) : nullptr;
    return editorapp::InitKillAudio(api, mod, post);
}

bool Flush() { return false; }
bool Waiting() { return false; }
bool OnGameThread() { return true; }
}
