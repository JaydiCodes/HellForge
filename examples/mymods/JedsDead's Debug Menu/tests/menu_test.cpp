#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "debug_frontend.h"
#include "debug_menu.h"
#include "imgui.h"

static const DbgItem items[] = {{DBG_PRIMARY, 1, 2, "Test Rifle", nullptr}, {DBG_DEFENSE, 3, 0, "Test Sentry", "a.mod"}};
static int requests;
static DbgStatus status = {DBG_READY, 1, 7, "Ready."};
extern "C" const DbgItem* DbgItems(size_t* count) { *count = 2; return items; }
extern "C" int DbgRequest(const DbgItem* item, int) { requests += item == &items[0]; return 1; }
extern "C" void DbgGetStatus(DbgStatus* out) { *out = status; }
extern "C" size_t DbgChecks(DbgCheck* out, size_t) { out[0] = {1, 276, 135, 276, DBG_SWAP_WRONG, 1, "Gun"}; return 1; }
extern "C" void DbgClearChecks(void) {}
extern "C" const char* DbgProjectileName(uint32_t type) { return type == 135 ? "Round" : nullptr; }

/* Presses every spot of the page once; the only primary must be asked for only while the page is enabled. */
static int Sweep()
{
    requests = 0;
    ImGuiIO& io = ImGui::GetIO();
    for (int y = 100; y < 260; y += 8)
        for (int down = 0; down < 3; ++down)
        {
            io.AddMousePosEvent(60, static_cast<float>(y));
            io.AddMouseButtonEvent(0, down == 1);
            ImGui::NewFrame();
            ImGui::SetNextWindowPos(ImVec2(0, 0));
            ImGui::SetNextWindowSize(ImVec2(1000, 600));
            ImGui::Begin("test", nullptr, ImGuiWindowFlags_NoTitleBar);
            DebugMenuDraw();
            ImGui::End();
            ImGui::Render();
        }
    return requests;
}

int main()
{
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = ImVec2(1000, 600);
    io.DeltaTime = 1.0f / 60;
    io.IniFilename = nullptr;
    unsigned char* pixels;
    int width, height;
    io.Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);
    DebugMenuOpened();
    if (Sweep() < 1) { std::fprintf(stderr, "FAIL debug menu: picking a weapon asked for nothing\n"); return 1; }
    status.available = 0;
    if (Sweep()) { std::fprintf(stderr, "FAIL debug menu: a disabled page asked for a weapon\n"); return 1; }
    ImGui::DestroyContext();
    std::puts("PASS debug menu: page");
    return 0;
}
