#include "frontend_internal.h"
#include "sounds.h"
#include <cstring>

namespace
{
constexpr const char* kBlipEvents[editorapp::kKillBlipCount] = {
    "jedsdead_smr_req_m4", "jedsdead_smr_req_m2", "jedsdead_smr_req_0",
    "jedsdead_smr_req_p2", "jedsdead_smr_req_p4"
};
constexpr uintptr_t kUiSound = 0x1327F50, kWwiseApi = 0x3326318, kGame = 0x3326340;
constexpr size_t kPreviewBlips = 2 * editorapp::kKillBlipCount;
uintptr_t wwiseGlobal, gameGlobal;
volatile LONG pendingPitch, previewRequestedState, audioReady;
uint32_t audioState;
size_t previewStep = kPreviewBlips;
ULONGLONG previewNextAt;
bool reportedPlaying, reportedFailure;

template <typename T> bool Read(const HfApi* api, uintptr_t address, T& out)
{
    return api->read(address, &out, sizeof out) == 0;
}

LONG NextBlip(uint32_t state)
{
    const LONG pitch = InterlockedExchange(&pendingPitch, 0);
    const auto requested = static_cast<uint32_t>(InterlockedExchange(&previewRequestedState, 0));
    if (state != audioState)
    {
        audioState = state;
        previewStep = kPreviewBlips;
        reportedPlaying = reportedFailure = false;
    }
    if (state != HF_STATE_SHIP && state != HF_STATE_MISSION) return 0;
    if (requested == state)
    {
        previewStep = 0;
        previewNextAt = 0;
    }
    if (previewStep < kPreviewBlips)
    {
        const auto now = editorapp::killClock();
        if (now < previewNextAt) return 0;
        previewNextAt = now + editorapp::kKillBlipIntervalMs;
        return static_cast<LONG>(previewStep++ % editorapp::kKillBlipCount + 1);
    }
    return state == HF_STATE_MISSION ? pitch : 0;
}

void PostKillBlip(HfMod* mod, float, void*)
{
    const auto* api = HF_API(mod);
    const LONG pitch = NextBlip(api->game_state(mod));
    if (!pitch) return;
    const char* event = kBlipEvents[pitch - 1];
    const char* failure = "no active Wwise world or source";
    uintptr_t table = 0, context = 0, world = 0;
    using Post = uint64_t (*)(void*, uint32_t, void*, uint64_t);
    using MenuObject = void* (*)(void*);
    Post post = nullptr;
    MenuObject menuObject = nullptr;
    if (Read(api, wwiseGlobal, table) && table && Read(api, gameGlobal, context) && context &&
        Read(api, context + 0x10F8, world) && world && Read(api, table + 0x338, post) && post)
    {
        auto* wwiseWorld = reinterpret_cast<void*>(world);
        uint32_t source = 0;
        void* object = nullptr;
        if (Read(api, world + 0x4148, source) && source)
            object = reinterpret_cast<void*>(static_cast<uintptr_t>(source));
        else if (Read(api, table + 0x288, menuObject) && menuObject)
            object = menuObject(wwiseWorld);
        if (object)
        {
            if (post(wwiseWorld, hf_wwise_id(event), object, 0))
            {
                if (!reportedPlaying) api->log(mod, "Kill reward Wwise cue accepted: %s.", event);
                reportedPlaying = true;
                return;
            }
            failure = "Wwise returned no playing ID; check that the kill reward bank is loaded";
        }
    }
    if (!reportedFailure) api->log(mod, "Cannot play kill reward Wwise cue %s: %s.", event, failure);
    reportedFailure = true;
}
}

void editorapp::QueueKillBlip(size_t pitch)
{
    InterlockedExchange(&pendingPitch, static_cast<LONG>(pitch + 1));
}

bool editorapp::CanPreviewKillBlips(uint32_t state)
{
    return (state == HF_STATE_SHIP || state == HF_STATE_MISSION) &&
        InterlockedCompareExchange(&audioReady, 0, 0) != 0;
}

void editorapp::RequestKillBlipPreview(uint32_t state)
{
    InterlockedExchange(&previewRequestedState, static_cast<LONG>(state));
}

namespace sounds
{
bool Init(const HfApi* api, HfMod* mod)
{
    size_t size = 0;
    const uintptr_t base = api->module_base ? api->module_base("game.dll", &size) : 0;
    // Validate the stock UI routine's references to both globals and its Wwise post slot on SDK 16.
    if (!base || size < kGame + sizeof(uintptr_t) || !api->code_matches ||
        std::strcmp(api->build_id(), "25480438") ||
        !api->code_matches(base + kUiSound + 0xF,
            "48 8B 05 B2 E3 FF 01 8B DA 48 8B 0D D1 E3 FF 01 48 8B 90 88 02 00 00 48 8B 89 F8 10 00 00 48 8B B0 38 03 00 00"))
    {
        api->log(mod, "Kill reward audio disabled: the game's Wwise UI path does not match.");
        return false;
    }
    wwiseGlobal = base + kWwiseApi;
    gameGlobal = base + kGame;
    if (hf_on_game_thread(mod, PostKillBlip, nullptr))
    {
        api->log(mod, "Kill reward audio disabled: game-thread callback refused.");
        return false;
    }
    InterlockedExchange(&audioReady, 1);
    return true;
}

bool Flush() { return false; }
bool Waiting() { return false; }
bool OnGameThread() { return true; }
}
