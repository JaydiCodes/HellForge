#include "imgui.h"
#include "menu.h"

#if defined(JD_FAKE_SMR)
static constexpr const char* id = "jedsdead.spend-my-resources";
static constexpr const char* name = "Spend My Resources";
#elif defined(JD_FAKE_BALANCE)
static constexpr const char* id = "jedsdead.unbalance-pass";
static constexpr const char* name = "UnBalance Pass";
#elif defined(JD_FAKE_JAMMER)
static constexpr const char* id = "jedsdead.jammer-overhaul";
static constexpr const char* name = "Jammer Overhaul";
#elif defined(JD_FAKE_DEBUG)
static constexpr const char* id = "jedsdead.debug-menu";
static constexpr const char* name = "Debug Menu";
#else
#error Select a fixture mod.
#endif

static int starts, draws, opens;
static void Draw() { ++draws; ImGui::TextUnformatted(name); }
static void Open() { ++opens; }
static int Start(const HfApi*, HfMod*) { ++starts; return 0; }

extern "C" HF_MOD_EXPORT int fixture_init(const HfApi* api, HfMod* mod)
{
    return jdmenu::Initialize(api, mod, id, name, Draw, Open, Start);
}
extern "C" HF_MOD_EXPORT int fixture_starts() { return starts; }
extern "C" HF_MOD_EXPORT int fixture_draws() { return draws; }
extern "C" HF_MOD_EXPORT int fixture_opens() { return opens; }
extern "C" HF_MOD_EXPORT int fixture_warning() { return jdmenu::CompatibilityWarning() ? 1 : 0; }
extern "C" HF_MOD_EXPORT size_t fixture_count() { return jdmenu::Count(); }
extern "C" HF_MOD_EXPORT const char* fixture_id(size_t index) { return jdmenu::Id(index); }
extern "C" HF_MOD_EXPORT void fixture_open_all()
{
    for (size_t i = 0; i < jdmenu::Count(); ++i) jdmenu::Open(i);
}
extern "C" HF_MOD_EXPORT void fixture_draw_all()
{
    for (size_t i = 0; i < jdmenu::Count(); ++i) jdmenu::DrawSettings(i);
}
extern "C" HF_MOD_EXPORT void fixture_bind(ImGuiContext* context, ImGuiMemAllocFunc allocate,
    ImGuiMemFreeFunc release, void* user)
{
    ImGui::SetAllocatorFunctions(allocate, release, user);
    ImGui::SetCurrentContext(context);
}
