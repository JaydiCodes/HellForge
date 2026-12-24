#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <atomic>
#include <cstring>
#include "imgui.h"
#include "menu.h"

namespace
{
struct Layout
{
    const char* version;
    size_t io, style, vec2, vec4, vertex, index;
};

struct Frame
{
    size_t size;
    Layout layout;
    void* context;
    void* (*allocate)(size_t, void*);
    void (*release)(void*, void*);
    void* allocatorUser;
};

struct Provider
{
    size_t size;
    unsigned version;
    const char* id;
    const char* name;
    Layout layout;
    void (*open)();
    int (*draw)(const Frame*);
};

struct Candidate { const char* id; const wchar_t* dll; };
constexpr Candidate candidates[] = {
    {"jedsdead.spend-my-resources", L"spend_my_resources.dll"},
    {"jedsdead.unbalance-pass", L"unbalance_pass.dll"},
    {"jedsdead.jammer-overhaul", L"jammer_overhaul.dll"},
    {"jedsdead.debug-menu", L"debug_menu.dll"},
};
constexpr size_t candidateCount = sizeof candidates / sizeof candidates[0];
constexpr Layout layout = {IMGUI_VERSION, sizeof(ImGuiIO), sizeof(ImGuiStyle), sizeof(ImVec2),
    sizeof(ImVec4), sizeof(ImDrawVert), sizeof(ImDrawIdx)};

const HfApi* menuApi;
HfMod* menuMod;
jdmenu::Draw localDraw;
jdmenu::Opened localOpened;
jdmenu::Start startOverlay;
Provider localProvider;
std::atomic<bool> active{false};
std::atomic<bool> started{false};
const Provider* providers[candidateCount];
size_t providerCount;
bool warned[candidateCount];
bool compatibilityWarning;

bool SameLayout(const Layout& left, const Layout& right)
{
    return left.version && right.version && std::strcmp(left.version, right.version) == 0 &&
        left.io == right.io && left.style == right.style && left.vec2 == right.vec2 &&
        left.vec4 == right.vec4 && left.vertex == right.vertex && left.index == right.index;
}

void OpenLocal()
{
    if (localOpened) localOpened();
}

int DrawLocal(const Frame* frame)
{
    if (!frame || frame->size < sizeof(Frame) || !SameLayout(frame->layout, layout) ||
        !frame->context || !frame->allocate || !frame->release || !localDraw)
        return 0;
    ImGui::SetAllocatorFunctions(frame->allocate, frame->release, frame->allocatorUser);
    ImGui::SetCurrentContext(static_cast<ImGuiContext*>(frame->context));
    localDraw();
    return 1;
}

int Loaded(const char* id)
{
    if (!menuApi || menuApi->version < 10 ||
        menuApi->size < offsetof(HfApi, mods) + sizeof menuApi->mods || !menuApi->mods)
        return -1;
    for (uint32_t index = 0;; ++index)
    {
        HfModInfo info{};
        info.size = sizeof info;
        if (!menuApi->mods(menuMod, index, &info)) return false;
        if (info.id && std::strcmp(info.id, id) == 0) return info.loaded != 0;
    }
}

const Provider* Find(const Candidate& candidate)
{
    if (std::strcmp(candidate.id, localProvider.id) == 0) return &localProvider;
    const int loaded = Loaded(candidate.id);
    if (!loaded) return nullptr;
    HMODULE module = GetModuleHandleW(candidate.dll);
    if (!module)
    {
        if (loaded > 0)
        {
            compatibilityWarning = true;
            if (menuApi->log) menuApi->log(menuMod, "Shared menu: %s has no recognized menu DLL.", candidate.id);
        }
        return nullptr;
    }
    using GetProvider = const Provider* (*)();
    const auto get = reinterpret_cast<GetProvider>(reinterpret_cast<void*>(
        GetProcAddress(module, "jeds_menu_provider_v1")));
    if (!get)
    {
        compatibilityWarning = true;
        if (menuApi->log) menuApi->log(menuMod, "Shared menu: %s has no compatible menu interface.", candidate.id);
        return nullptr;
    }
    const Provider* provider = get();
    if (!provider || provider->size < sizeof(Provider) || provider->version != 1 ||
        !provider->id || !provider->name || !provider->draw ||
        std::strcmp(provider->id, candidate.id) != 0)
    {
        compatibilityWarning = true;
        if (menuApi->log) menuApi->log(menuMod, "Shared menu: %s is not ready or has an incompatible interface.", candidate.id);
        return nullptr;
    }
    if (!SameLayout(provider->layout, layout)) compatibilityWarning = true;
    return provider;
}

void Discover()
{
    providerCount = 0;
    compatibilityWarning = false;
    for (const Candidate& candidate : candidates)
        if (const Provider* provider = Find(candidate))
            providers[providerCount++] = provider;
}

void Ready(HfMod* mod, HfEvent, void*)
{
    if (started.load(std::memory_order_acquire)) return;
    Discover();
    if (!providerCount || providers[0] != &localProvider || started.exchange(true)) return;
    if (startOverlay(menuApi, mod))
    {
        if (menuApi->log) menuApi->log(mod, "Shared menu: could not initialize the overlay.");
        return;
    }
    if (menuApi->log) menuApi->log(mod, "Shared menu: hosting %u mod section(s).", (unsigned)providerCount);
}
}

extern "C" HF_MOD_EXPORT const Provider* jeds_menu_provider_v1()
{
    return active.load(std::memory_order_acquire) ? &localProvider : nullptr;
}

#ifdef JD_MENU_TEST
extern "C" HF_MOD_EXPORT void jeds_test_incompatible(int mode)
{
    if (mode == 1) ++localProvider.version;
    else if (mode == 2) ++localProvider.layout.io;
}
#endif

namespace jdmenu
{
int Initialize(const HfApi* api, HfMod* mod, const char* id, const char* name,
    Draw draw, Opened opened, Start start)
{
    if (!api || !mod || !id || !name || !start || !api->on) return 1;
    bool known = false;
    for (const Candidate& candidate : candidates)
        if (std::strcmp(id, candidate.id) == 0) known = true;
    if (!known)
    {
        if (api->log) api->log(mod, "Shared menu: unrecognized mod id %s.", id);
        return 1;
    }
    menuApi = api;
    menuMod = mod;
    localDraw = draw;
    localOpened = opened;
    startOverlay = start;
    localProvider = {sizeof localProvider, 1, id, name, layout, OpenLocal, DrawLocal};
    active.store(true, std::memory_order_release);
    if (api->on(mod, HF_EVENT_ENTITIES_READY, Ready, nullptr))
    {
        active.store(false, std::memory_order_release);
        if (api->log) api->log(mod, "Shared menu: could not register the overlay startup.");
        return 1;
    }
    return 0;
}

size_t Count() { return providerCount; }
const char* Id(size_t index) { return index < providerCount ? providers[index]->id : ""; }
const char* Name(size_t index) { return index < providerCount ? providers[index]->name : ""; }
bool CompatibilityWarning() { return compatibilityWarning; }

void Open(size_t index)
{
    if (index < providerCount && providers[index]->open) providers[index]->open();
}

void DrawSettings(size_t index)
{
    if (index >= providerCount) return;
    const Provider* provider = providers[index];
    ImGuiMemAllocFunc allocate;
    ImGuiMemFreeFunc release;
    void* user;
    ImGui::GetAllocatorFunctions(&allocate, &release, &user);
    const Frame frame = {sizeof frame, layout, ImGui::GetCurrentContext(), allocate, release, user};
    if (SameLayout(provider->layout, layout) && provider->draw(&frame)) return;
    ImGui::TextWrapped("This mod's settings need a compatible shared menu. Update the installed mods.");
    if (!warned[index] && menuApi && menuApi->log)
    {
        menuApi->log(menuMod, "Shared menu: %s uses an incompatible ImGui layout or could not draw.", provider->id);
        warned[index] = true;
    }
}
}
