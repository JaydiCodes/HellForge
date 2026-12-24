#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include "hellforge_mod.h"
#include "imgui.h"

struct HfMod { unsigned index; };
struct Slot
{
    const wchar_t* dll;
    const char* id;
    HMODULE module;
    HfMod mod;
    HfEventCallback ready;
    bool loaded;
};
static Slot slots[] = {
    {L"spend_my_resources.dll", "jedsdead.spend-my-resources", nullptr, {0}, nullptr, false},
    {L"unbalance_pass.dll", "jedsdead.unbalance-pass", nullptr, {1}, nullptr, false},
    {L"jammer_overhaul.dll", "jedsdead.jammer-overhaul", nullptr, {2}, nullptr, false},
    {L"debug_menu.dll", "jedsdead.debug-menu", nullptr, {3}, nullptr, false},
};
static constexpr unsigned slotCount = sizeof slots / sizeof slots[0];
static int failed = -1;

static void Check(bool condition, const char* text)
{
    if (!condition) { std::fprintf(stderr, "FAIL shared menu: %s\n", text); std::exit(1); }
}

template<typename T> static T Proc(HMODULE module, const char* name)
{
    const auto address = GetProcAddress(module, name);
    Check(address != nullptr, name);
    return reinterpret_cast<T>(reinterpret_cast<void*>(address));
}

static void Log(HfMod*, const char*, ...) {}
static int On(HfMod* mod, HfEvent event, HfEventCallback callback, void*)
{
    if (static_cast<int>(mod->index) == failed) return 1;
    if (event == HF_EVENT_ENTITIES_READY) slots[mod->index].ready = callback;
    return 0;
}

static int Mods(HfMod*, uint32_t index, HfModInfo* out)
{
    if (index >= slotCount) return 0;
    const Slot& slot = slots[index];
    *out = {sizeof *out, HF_MOD_CODE, slot.id, "", "", slot.loaded ? 1u : 0u};
    return 1;
}

int main(int argc, char** argv)
{
    Check(argc >= 3, "expected a mod mask and load order");
    const unsigned mask = static_cast<unsigned>(std::strtoul(argv[1], nullptr, 10));
    const bool reverse = std::strcmp(argv[2], "reverse") == 0;
    if (argc > 3) failed = std::atoi(argv[3]);
    const int incompatible = argc > 4 ? std::atoi(argv[4]) : -1;
    const int incompatibility = argc > 5 ? std::atoi(argv[5]) : 0;
    Check(mask > 0 && mask < (1u << slotCount), "invalid mod mask");

    wchar_t exe[MAX_PATH];
    const DWORD length = GetModuleFileNameW(nullptr, exe, MAX_PATH);
    Check(length && length < MAX_PATH, "could not locate fixture DLLs");
    std::wstring folder(exe, length);
    const size_t slash = folder.find_last_of(L"\\/");
    Check(slash != std::wstring::npos, "fixture folder is unknown");
    folder.resize(slash + 1);

    HfApi api{};
    api.size = sizeof api;
    api.version = argc > 6 && std::strcmp(argv[6], "sdk9") == 0 ? 9 : HF_MOD_SDK_VERSION;
    api.log = Log;
    api.on = On;
    api.mods = Mods;
    using Init = int (*)(const HfApi*, HfMod*);
    using Counter = int (*)();
    using Count = size_t (*)();
    using Id = const char* (*)(size_t);
    using Action = void (*)();
    using Bind = void (*)(ImGuiContext*, ImGuiMemAllocFunc, ImGuiMemFreeFunc, void*);
    using Invalidate = void (*)(int);

    for (unsigned step = 0; step < slotCount; ++step)
    {
        const unsigned i = reverse ? slotCount - 1 - step : step;
        if (!(mask & (1u << i))) continue;
        Slot& slot = slots[i];
        slot.module = LoadLibraryW((folder + slot.dll).c_str());
        Check(slot.module != nullptr, "could not load a fixture DLL");
        slot.loaded = true;
        const int result = Proc<Init>(slot.module, "fixture_init")(&api, &slot.mod);
        if (static_cast<int>(i) == failed)
        {
            Check(result != 0, "a refused initialization succeeded");
            slot.loaded = false;
        }
        else Check(result == 0 && slot.ready, "a fixture did not register its startup");
    }
    if (incompatible >= 0)
    {
        Check(incompatible > 0 && incompatible < static_cast<int>(slotCount) && slots[incompatible].loaded, "invalid incompatibility fixture");
        Proc<Invalidate>(slots[incompatible].module, "jeds_test_incompatible")(incompatibility);
    }

    int owner = -1;
    size_t expectedCount = 0;
    for (unsigned i = 0; i < slotCount; ++i)
        if (slots[i].loaded && !(static_cast<int>(i) == incompatible && incompatibility == 1))
        { if (owner < 0) owner = static_cast<int>(i); ++expectedCount; }
    Check(owner >= 0, "no active fixture remains");

    for (unsigned step = 0; step < slotCount; ++step)
    {
        const unsigned i = reverse ? step : slotCount - 1 - step;
        if (slots[i].loaded) slots[i].ready(&slots[i].mod, HF_EVENT_ENTITIES_READY, nullptr);
    }
    for (Slot& slot : slots)
        if (slot.loaded) slot.ready(&slot.mod, HF_EVENT_ENTITIES_READY, nullptr);
    for (unsigned i = 0; i < slotCount; ++i)
        if (slots[i].module)
            Check(Proc<Counter>(slots[i].module, "fixture_starts")() == (static_cast<int>(i) == owner ? 1 : 0),
                "expected exactly one deterministic menu host");

    HMODULE host = slots[owner].module;
    Check(Proc<Count>(host, "fixture_count")() == expectedCount, "wrong number of registered sections");
    Check(Proc<Counter>(host, "fixture_warning")() == (incompatible >= 0 ? 1 : 0), "wrong compatibility warning");
    size_t position = 0;
    for (unsigned i = 0; i < slotCount; ++i)
        if (slots[i].loaded && !(static_cast<int>(i) == incompatible && incompatibility == 1))
            Check(std::strcmp(Proc<Id>(host, "fixture_id")(position++), slots[i].id) == 0, "wrong section order");

    ImGuiContext* context = ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = ImVec2(1280, 720);
    io.DeltaTime = 1.0f / 60.0f;
    unsigned char* pixels;
    int width, height;
    io.Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);
    ImGuiMemAllocFunc allocate;
    ImGuiMemFreeFunc release;
    void* user;
    ImGui::GetAllocatorFunctions(&allocate, &release, &user);
    Proc<Bind>(host, "fixture_bind")(context, allocate, release, user);
    Proc<Action>(host, "fixture_open_all")();
    ImGui::NewFrame();
    ImGui::Begin("Shared menu test");
    Proc<Action>(host, "fixture_draw_all")();
    ImGui::End();
    ImGui::Render();
    for (unsigned i = 0; i < slotCount; ++i)
        if (slots[i].module)
        {
            const bool available = slots[i].loaded && !(static_cast<int>(i) == incompatible && incompatibility == 1);
            const bool drawable = available && !(static_cast<int>(i) == incompatible && incompatibility == 2);
            Check(Proc<Counter>(slots[i].module, "fixture_opens")() == (available ? 1 : 0), "wrong section open count");
            Check(Proc<Counter>(slots[i].module, "fixture_draws")() == (drawable ? 1 : 0), "wrong section draw count");
        }
    ImGui::DestroyContext(context);
    std::printf("PASS shared menu: mask %u, %s order, failed %d, incompatible %d/%d\n",
        mask, argv[2], failed, incompatible, incompatibility);
    return 0;
}
