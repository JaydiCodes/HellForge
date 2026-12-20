#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <cstring>
#include "imgui_internal.h"
#include "../overlay/jammer_frontend.cpp"

static JammerSettings active{50, 300, 60, 1000};
static int saves;
static bool allowSave = true;
static float windowWidth = 900;

extern "C" void JammerGetSettings(JammerSettings* out) { *out = active; }
extern "C" int JammerSaveSettings(const JammerSettings* settings)
{
    ++saves;
    if (!allowSave) return 0;
    active = *settings;
    return 1;
}

static void Draw()
{
    ImGui::SetNextWindowPos(ImVec2(0, 0), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(windowWidth, 650), ImGuiCond_Always);
    const jdmenu::Theme theme(1.2f);
    ImGui::Begin("Settings", nullptr, ImGuiWindowFlags_NoSavedSettings);
    JammerMenuDraw();
    ImGui::End();
}

static void Frame(const char* activate = nullptr, const char* scope = nullptr)
{
    ImGui::NewFrame();
    if (activate)
    {
        ImGuiWindow* window = ImGui::FindWindowByName("Settings");
        assert(window);
        const ImGuiID id = scope ? ImHashStr(activate, 0, window->GetID(scope)) : window->GetID(activate);
        GImGui->NavWindow = window;
        GImGui->NavId = GImGui->NavActivateId = GImGui->NavActivateDownId = GImGui->NavActivatePressedId = id;
        GImGui->NavActivateFlags = ImGuiActivateFlags_PreferInput;
        GImGui->NavInputSource = ImGuiInputSource_Keyboard;
    }
    Draw();
    ImGui::Render();
}

static void EnterNumber(const char* slider, const char* text, bool finish = true)
{
    Frame("##value", slider);
    ImGuiWindow* window = ImGui::FindWindowByName("Settings");
    assert(ImGui::GetActiveID() == ImHashStr("##value", 0, window->GetID(slider)));
    ImGuiIO& io = ImGui::GetIO();
    for (; *text; ++text)
    {
        const char character[] = {*text, '\0'};
        io.AddInputCharactersUTF8(character);
        Frame();
    }
    if (!finish) return;
    io.AddKeyEvent(ImGuiKey_Enter, true);
    Frame();
    io.AddKeyEvent(ImGuiKey_Enter, false);
    Frame();
}

static void CheckRanges(const char* minimum, const char* base, const char* extra)
{
    ImGui::NewFrame();
    ImGui::LogToBuffer();
    Draw();
    const char* text = GImGui->LogBuffer.c_str();
    assert(std::strstr(text, minimum) && std::strstr(text, base) && std::strstr(text, extra));
    assert(std::strstr(text, "Pulse interval (min 250, max 5000 ms)"));
    ImGui::LogFinish();
    ImGui::Render();
}

static ImRect ItemRect(ImGuiID id)
{
    ImGuiWindow* window = ImGui::FindWindowByName("Settings");
    ImGui::NewFrame();
    GImGui->NavWindow = window;
    GImGui->NavId = id;
    GImGui->NavIdIsAlive = false;
    Draw();
    ImGui::Render();
    assert(GImGui->NavIdIsAlive);
    return ImGui::WindowRectRelToAbs(window, window->NavRectRel[ImGuiNavLayer_Main]);
}

static void CheckNumericInputs()
{
    CheckRanges("Minimum hard-block radius (min 1, max 300 m)", "Base range (min 50, max 1000 m)",
        "Extra range per tower (min 0, max 150 m)");
    ImGuiWindow* window = ImGui::FindWindowByName("Settings");
    const ImGuiID minimumInput = ImHashStr("##value", 0, window->GetID("##minimum-radius"));
    const ImRect minimumRect = ItemRect(minimumInput);
    ImGuiIO& io = ImGui::GetIO();
    io.AddMousePosEvent(minimumRect.GetCenter().x, minimumRect.GetCenter().y);
    Frame();
    io.AddMouseButtonEvent(0, true);
    Frame();
    io.AddMouseButtonEvent(0, false);
    Frame();
    assert(ImGui::GetActiveID() == minimumInput);
    io.AddInputCharactersUTF8("73");
    Frame();
    io.AddKeyEvent(ImGuiKey_Enter, true);
    Frame();
    io.AddKeyEvent(ImGuiKey_Enter, false);
    Frame();
    EnterNumber("##base-range", "987");
    EnterNumber("##extra-range", "125");
    EnterNumber("##pulse-interval", "3750", false);
    assert(draft.minimum_radius == 73 && draft.base_range == 987 && draft.extra_range == 125 && draft.pulse_ms == 3750);
    assert(active.minimum_radius == 50 && active.base_range == 300 && active.extra_range == 60 && active.pulse_ms == 1000);
    CheckRanges("Minimum hard-block radius (min 1, max 987 m)", "Base range (min 73, max 1000 m)",
        "Extra range per tower (min 0, max 143 m)");
    Frame("Save settings");
    assert(saves == 5 && SameSettings(active, draft));

    EnterNumber("##base-range", "1000");
    assert(draft.base_range == 1000);
    EnterNumber("##base-range", "1001");
    assert(draft.base_range == 1000);
    EnterNumber("##extra-range", "150");
    assert(draft.extra_range == 142);
    EnterNumber("##minimum-radius", "1001");
    assert(draft.minimum_radius == 1000);
    EnterNumber("##pulse-interval", "250");
    assert(draft.pulse_ms == 250);
    EnterNumber("##pulse-interval", "249");
    assert(draft.pulse_ms == 250);
    EnterNumber("##pulse-interval", "5000");
    assert(draft.pulse_ms == 5000);
    EnterNumber("##pulse-interval", "5001");
    assert(draft.pulse_ms == 5000);
    CheckRanges("Minimum hard-block radius (min 1, max 1000 m)", "Base range (min 1000, max 1000 m)",
        "Extra range per tower (min 0, max 142 m)");

    Frame("Discard");
    EnterNumber("##minimum-radius", "10");
    EnterNumber("##base-range", "550");
    EnterNumber("##extra-range", "150");
    CheckRanges("Minimum hard-block radius (min 1, max 550 m)", "Base range (min 10, max 550 m)",
        "Extra range per tower (min 0, max 150 m)");
    EnterNumber("##base-range", "700");
    assert(draft.base_range == 550);
    EnterNumber("##minimum-radius", "0");
    assert(draft.minimum_radius == 1);
    Frame("Discard");
    assert(SameSettings(active, draft));

    EnterNumber("##minimum-radius", "900");
    EnterNumber("##base-range", "100");
    assert(draft.base_range == 900);
    Frame("Discard");

    const ImGuiID slider = window->GetID("##base-range");
    const ImRect sliderRect = ItemRect(slider);
    const ImRect inputRect = ItemRect(ImHashStr("##value", 0, slider));
    assert(inputRect.Min.x >= sliderRect.Max.x && inputRect.Min.y == sliderRect.Min.y);
    io.AddMousePosEvent(sliderRect.Min.x + sliderRect.GetWidth() * 0.4f, sliderRect.GetCenter().y);
    Frame();
    io.AddMouseButtonEvent(0, true);
    Frame();
    io.AddMouseButtonEvent(0, false);
    Frame();
    assert(draft.base_range != active.base_range);
    Frame("Discard");
    assert(SameSettings(active, draft));

    windowWidth = 110;
    Frame();
    const ImGuiID narrowSlider = window->GetID("##minimum-radius");
    const ImRect narrowSliderRect = ItemRect(narrowSlider);
    const ImRect narrowInputRect = ItemRect(ImHashStr("##value", 0, narrowSlider));
    assert(narrowInputRect.Min.y >= narrowSliderRect.Max.y);
    windowWidth = 900;
    Frame();
}

int main()
{
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = ImVec2(1280, 720);
    io.DeltaTime = 1.0f / 60.0f;
    unsigned char* pixels;
    int width, height;
    io.Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);
    JammerMenuOpened();
    Frame();
    assert(ImGui::GetDrawData()->TotalVtxCount > 0);
    Frame("Save settings");
    assert(saves == 0);

    draft.base_range = 450;
    JammerMenuOpened();
    assert(draft.base_range == 450 && active.base_range == 300);
    Frame("Save settings");
    assert(saves == 1 && active.base_range == 450);

    draft.extra_range = 80;
    allowSave = false;
    Frame("Save settings");
    assert(saves == 2 && active.extra_range == 60);
    ImGui::NewFrame();
    ImGui::LogToBuffer();
    Draw();
    assert(std::strstr(GImGui->LogBuffer.c_str(), "Could not save settings"));
    ImGui::LogFinish();
    ImGui::Render();
    allowSave = true;
    Frame("Save settings");
    assert(saves == 3 && active.extra_range == 80);

    Frame("Defaults");
    assert(active.base_range == 450 && draft.base_range == JAMMER_DEFAULT_BASE_RANGE);
    Frame("Discard");
    assert(draft.base_range == 450 && draft.extra_range == 80);
    Frame("Defaults");
    Frame("Save settings");
    assert(saves == 4 && active.base_range == JAMMER_DEFAULT_BASE_RANGE &&
        active.extra_range == JAMMER_DEFAULT_EXTRA_RANGE);
    CheckNumericInputs();
    ImGui::DestroyContext();
    return 0;
}
