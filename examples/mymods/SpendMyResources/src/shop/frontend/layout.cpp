#include "frontend_internal.h"
#include "json.h"
#include <algorithm>
#include <cmath>
#include <cfloat>
#include <limits>

std::atomic<unsigned> hf_overlay_hotkey{VK_F2};
const char* hf_overlay_key_label = "F2";

namespace editorapp
{
PanelPosition panelPositions[kPanelCount];
std::wstring panelPositionsPath;
bool panelPositionsLoaded;
unsigned layoutHotkey = VK_F3;

struct Shortcut { unsigned key; const char* label; };
static constexpr Shortcut shortcuts[] = {
    {VK_F1, "F1"}, {VK_F2, "F2"}, {VK_F3, "F3"}, {VK_F4, "F4"}, {VK_F5, "F5"},
    {VK_F6, "F6"}, {VK_F7, "F7"}, {VK_F8, "F8"}, {VK_F9, "F9"},
    {VK_F11, "F11"}, {VK_F12, "F12"}
};
static bool shortcutSaveFailed;

static const Shortcut* FindShortcut(unsigned key)
{
    for (const Shortcut& shortcut : shortcuts)
        if (shortcut.key == key) return &shortcut;
    return nullptr;
}

const char* LayoutKeyLabel() { return FindShortcut(layoutHotkey)->label; }

/* A preview of each panel, dragged into place and saved on leaving. */
struct LayoutPreview
{
    ImVec2 position;
    bool grabbed, moved;
};
static LayoutPreview layoutPreviews[IM_ARRAYSIZE(panelPositions)];
bool layoutOpen;
static bool layoutKeyWasDown;
static bool LayoutKeyDown(unsigned key)
{
    DWORD process = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &process);
    return process == GetCurrentProcessId() && (GetAsyncKeyState(key) & 0x8000);
}
// The host forwards keys only while it holds input, so the layout shortcut is polled.
bool (*layoutKeyDown)(unsigned key) = LayoutKeyDown;

static const char* PositionName(PositionPanel panel)
{
    static constexpr const char* names[] = {"checkout", "exchange", "loadout_cost", "kill_reward", "auto_stim"};
    static_assert(static_cast<size_t>(IM_ARRAYSIZE(names)) == kPanelCount, "Each panel needs a position key.");
    return names[PositionIndex(panel)];
}

static bool ReadPosition(const hfjson::Value* value, ImVec2* position)
{
    if (!value || value->kind != hfjson::Value::Object) return false;
    const hfjson::Value* x = value->Find("x");
    const hfjson::Value* y = value->Find("y");
    if (!x || x->kind != hfjson::Value::Number || !y || y->kind != hfjson::Value::Number) return false;
    const double px = x->AsNumber(std::numeric_limits<double>::quiet_NaN());
    const double py = y->AsNumber(std::numeric_limits<double>::quiet_NaN());
    if (!std::isfinite(px) || !std::isfinite(py) ||
        std::abs(px) > std::numeric_limits<float>::max() || std::abs(py) > std::numeric_limits<float>::max())
        return false;
    *position = ImVec2(static_cast<float>(px), static_cast<float>(py));
    return true;
}

void InitPanelPositions()
{
    panelPositionsPath.clear();
    panelPositionsLoaded = false;
    hf_overlay_hotkey = VK_F2;
    hf_overlay_key_label = "F2";
    layoutHotkey = VK_F3;
    DWORD needed = GetEnvironmentVariableW(L"LOCALAPPDATA", nullptr, 0);
    if (needed)
    {
        std::wstring folder(needed, L'\0');
        DWORD length = GetEnvironmentVariableW(L"LOCALAPPDATA", &folder[0], needed);
        if (length && length < needed)
        {
            folder.resize(length);
            panelPositionsPath = folder + L"\\SpendMyResources\\ui-layout.json";
        }
    }
}

static unsigned ReadShortcut(const hfjson::Value& document, const char* name, unsigned fallback)
{
    const hfjson::Value* value = document.Find(name);
    if (!value) return fallback;
    if (value->kind == hfjson::Value::String)
        for (const Shortcut& shortcut : shortcuts)
            if (value->text == shortcut.label) return shortcut.key;
    if (api->log) api->log(mod, "Spend My Resources shortcut '%s' is invalid; using its default.", name);
    return fallback;
}

void LoadPanelPositions()
{
    if (panelPositionsLoaded) return;
    panelPositionsLoaded = true;
    if (panelPositionsPath.empty()) return;

    std::string text, why;
    if (!hfjson::ReadFile(panelPositionsPath, &text, &why))
    {
        if (why != "is missing" && api->log)
            api->log(mod, "Cannot read Spend My Resources UI positions: %s.", why.c_str());
        return;
    }
    hfjson::Value document;
    if (!hfjson::Parse(text, &document, &why) || document.kind != hfjson::Value::Object ||
        document.GetNumber("version", -1) != 1)
    {
        if (api->log) api->log(mod, "Spend My Resources UI settings are invalid; using defaults.");
        return;
    }
    unsigned exchangeKey = ReadShortcut(document, "exchange_key", VK_F2);
    unsigned layoutKey = ReadShortcut(document, "layout_key", VK_F3);
    if (exchangeKey == layoutKey)
    {
        if (api->log) api->log(mod, "Spend My Resources shortcuts conflict; using defaults.");
        exchangeKey = VK_F2;
        layoutKey = VK_F3;
    }
    hf_overlay_hotkey = exchangeKey;
    hf_overlay_key_label = FindShortcut(exchangeKey)->label;
    layoutHotkey = layoutKey;
    for (size_t i = 0; i < IM_ARRAYSIZE(panelPositions); ++i)
    {
        const hfjson::Value* value = document.Find(PositionName(static_cast<PositionPanel>(i)));
        if (!value) continue;
        if (ReadPosition(value, &panelPositions[i].position))
            panelPositions[i].hasPosition = true;
        else if (api->log)
            api->log(mod, "Spend My Resources UI position '%s' is invalid; using its default.", PositionName(static_cast<PositionPanel>(i)));
    }
}

static bool SaveSettings(unsigned exchangeKey, unsigned layoutKey)
{
    if (panelPositionsPath.empty())
    {
        if (api->log) api->log(mod, "Cannot save Spend My Resources UI positions: LOCALAPPDATA is unavailable.");
        return false;
    }
    const std::wstring folder = panelPositionsPath.substr(0, panelPositionsPath.find_last_of(L'\\'));
    if (!CreateDirectoryW(folder.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS)
    {
        if (api->log) api->log(mod, "Cannot create the Spend My Resources UI settings folder.");
        return false;
    }
    hfjson::Value document;
    document.kind = hfjson::Value::Object;
    document.At("version") = hfjson::Value::MakeNumber(1, true);
    document.At("exchange_key") = hfjson::Value::MakeString(FindShortcut(exchangeKey)->label);
    document.At("layout_key") = hfjson::Value::MakeString(FindShortcut(layoutKey)->label);
    for (size_t i = 0; i < IM_ARRAYSIZE(panelPositions); ++i)
    {
        const PanelPosition& panel = panelPositions[i];
        if (!panel.hasPosition) continue;
        hfjson::Value& value = document.At(PositionName(static_cast<PositionPanel>(i)));
        value.kind = hfjson::Value::Object;
        value.At("x") = hfjson::Value::MakeNumber(panel.position.x, false);
        value.At("y") = hfjson::Value::MakeNumber(panel.position.y, false);
    }
    if (hfjson::WriteAtomically(panelPositionsPath, hfjson::Write(document))) return true;
    if (api->log) api->log(mod, "Cannot save Spend My Resources UI settings.");
    return false;
}

void SavePanelPositions()
{
    SaveSettings(hf_overlay_hotkey.load(), layoutHotkey);
}

bool SetShortcut(bool exchange, unsigned key)
{
    const Shortcut* shortcut = FindShortcut(key);
    if (!shortcut || key == (exchange ? layoutHotkey : hf_overlay_hotkey.load())) return false;
    if (!SaveSettings(exchange ? key : hf_overlay_hotkey.load(), exchange ? layoutHotkey : key))
    {
        shortcutSaveFailed = true;
        return false;
    }
    if (exchange)
    {
        hf_overlay_key_label = shortcut->label;
        hf_overlay_hotkey = key;
    }
    else layoutHotkey = key;
    shortcutSaveFailed = false;
    return true;
}

static ImVec2 OnScreen(ImVec2 position, float width, float height, float panelWidth = 80.0f, float panelHeight = 40.0f)
{
    return ImVec2(std::clamp(position.x, 0.0f, std::max(0.0f, width - panelWidth)),
        std::clamp(position.y, 0.0f, std::max(0.0f, height - panelHeight)));
}

static bool SavedPosition(PositionPanel panel, float width, float height, ImVec2* out)
{
    const PanelPosition& state = panelPositions[PositionIndex(panel)];
    if (!state.hasPosition) return false;
    *out = panel == PositionPanel::AutoStim ?
        OnScreen(state.position, width, height, kAutoStimLayoutWidth, kAutoStimLayoutHeight) :
        OnScreen(state.position, width, height);
    return true;
}

// Checkout, exchange, loadout cost, kill reward and Auto-Stim spots chosen for a 1080p screen.
static constexpr ImVec2 kDefaultPositions[kPanelCount] = {{479, 189}, {693, 245}, {577, 88}, {1221, 27}, {936, 933}};

void PanelPlace(PositionPanel panel, float width, float height, ImVec2* position, ImVec2* pivot)
{
    LoadPanelPositions();
    *pivot = ImVec2(0, 0);
    if (SavedPosition(panel, width, height, position)) return;
    *position = OnScreen(kDefaultPositions[PositionIndex(panel)], width, height);
    // Two panels have a known size, so their defaults keep the whole panel on a small screen.
    if (panel == PositionPanel::Checkout || panel == PositionPanel::KillReward || panel == PositionPanel::AutoStim)
    {
        const ImVec2 size =
            panel == PositionPanel::Checkout ? CheckoutSize(width, height) :
            panel == PositionPanel::KillReward ? ImVec2(kKillCardMinWidth, 40) :
                ImVec2(kAutoStimLayoutWidth, kAutoStimLayoutHeight);
        position->x = std::min(position->x, std::max(0.0f, width - size.x));
        position->y = std::min(position->y, std::max(0.0f, height - size.y));
    }
}

void PreparePanel(PositionPanel panel, float width, float height)
{
    PanelPosition& state = panelPositions[PositionIndex(panel)];
    if (state.initialized) return;
    state.initialized = true;
    ImVec2 position, pivot;
    PanelPlace(panel, width, height, &position, &pivot);
    ImGui::SetNextWindowPos(position, ImGuiCond_Always, pivot);
}

void TrackPanel(PositionPanel panel)
{
    panelPositions[PositionIndex(panel)].size = ImGui::GetWindowSize();
}

void OpenLayout()
{
    if (exchangeOpen)
    {
        closeWindow();
        exchangeOpen = false;
    }
    for (LayoutPreview& preview : layoutPreviews) preview = {};
    SetScreens(shopOpen, true);
}

// A panel that was not dragged keeps what it had: its saved position, or its default spot.
void CloseLayout()
{
    SetScreens(shopOpen, false);
    for (size_t i = 0; i < IM_ARRAYSIZE(panelPositions); ++i)
    {
        panelPositions[i].initialized = false;
        if (!layoutPreviews[i].moved) continue;
        panelPositions[i].position = layoutPreviews[i].position;
        panelPositions[i].hasPosition = true;
    }
    SavePanelPositions();
}

void FollowLayoutKey()
{
    const bool down = layoutKeyDown(layoutHotkey);
    const bool pressed = down && !layoutKeyWasDown;
    layoutKeyWasDown = down;
    if (!pressed) return;
    if (layoutOpen) CloseLayout();
    else OpenLayout();
}

static void LayoutPanel(PositionPanel panel, float width, float height)
{
    static constexpr struct { const char* window; const char* title; const char* about; } kPreviews[] = {
        {"Spend My Resources###layout-checkout", "Checkout", "Opens when you press Ready with gear or upgrades to buy."},
        {"Spend My Resources - Currency Exchange###layout-exchange", "Currency exchange", "Opens on the ship."},
        {"###layout-loadout-cost", "Loadout cost", "Shows while the loadout picker is open."},
        {"###layout-kill-reward", "Kill reward", "Shows for 5 seconds after each counted kill."},
        {"###layout-auto-stim", "Auto-stim indicator", "Shows during cooldown and fades when ready."},
    };
    static_assert(static_cast<size_t>(IM_ARRAYSIZE(kPreviews)) == kPanelCount, "Each panel needs a layout preview.");
    const size_t i = PositionIndex(panel);
    LayoutPreview& preview = layoutPreviews[i];
    // Until dragged, the preview stays on the panel's spot while its auto-fitted size settles. The drag is seen
    // before Begin, so the move ImGui made this frame is not placed back.
    if (preview.grabbed && ImGui::IsMouseDragging(ImGuiMouseButton_Left)) preview.moved = true;
    if (!preview.moved)
    {
        ImVec2 place, pivot;
        PanelPlace(panel, width, height, &place, &pivot);
        ImGui::SetNextWindowPos(place, ImGuiCond_Always, pivot);
    }
    const bool checkout = panel == PositionPanel::Checkout;
    const bool titled = checkout || panel == PositionPanel::Exchange;
    if (checkout) ImGui::SetNextWindowSize(CheckoutSize(width, height), ImGuiCond_Always);
    else if (panel == PositionPanel::AutoStim)
        ImGui::SetNextWindowSizeConstraints(ImVec2(kAutoStimLayoutWidth, kAutoStimLayoutHeight),
            ImVec2(FLT_MAX, FLT_MAX));
    else
    {
        // The preview is as large as the panel was when last shown, so it is placed by its real outline.
        const ImVec2 seen = panelPositions[i].size;
        ImGui::SetNextWindowSizeConstraints(ImVec2(std::max(seen.x, kKillCardMinWidth), seen.y), ImVec2(FLT_MAX, FLT_MAX));
    }
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse |
        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoNav |
        (checkout ? 0 : ImGuiWindowFlags_AlwaysAutoResize) | (titled ? 0 : ImGuiWindowFlags_NoTitleBar);
    if (ImGui::Begin(kPreviews[i].window, nullptr, flags))
    {
        if (panel == PositionPanel::AutoStim)
        {
            DrawAutoStimIndicator(ImGui::GetWindowDrawList(), ImGui::GetCursorScreenPos(),
                kAutoStimSquareSize, 0.6f, 1.0f);
            ImGui::Dummy(ImVec2(kAutoStimSquareSize, kAutoStimSquareSize));
            ImGui::SameLine();
            ImGui::BeginGroup();
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kAccentText), "%s", kPreviews[i].title);
            ImGui::TextDisabled("%s", kPreviews[i].about);
            ImGui::EndGroup();
        }
        else
        {
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kAccentText), "%s", kPreviews[i].title);
            ImGui::TextDisabled("%s", kPreviews[i].about);
        }
    }
    // Only text is inside, so a press on the preview grabs the window.
    if (ImGui::IsWindowHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) preview.grabbed = true;
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) preview.grabbed = false;
    preview.position = ImGui::GetWindowPos();
    ImGui::End();
}

static void ShortcutCombo(const char* label, bool exchange)
{
    const unsigned selected = exchange ? hf_overlay_hotkey.load() : layoutHotkey;
    const unsigned other = exchange ? layoutHotkey : hf_overlay_hotkey.load();
    ImGui::SetNextItemWidth(100);
    if (ImGui::BeginCombo(label, FindShortcut(selected)->label))
    {
        for (const Shortcut& shortcut : shortcuts)
        {
            ImGui::BeginDisabled(shortcut.key == other);
            if (ImGui::Selectable(shortcut.label, selected == shortcut.key)) SetShortcut(exchange, shortcut.key);
            ImGui::EndDisabled();
        }
        ImGui::EndCombo();
    }
}

static void LayoutHelp()
{
    ImGui::SetNextWindowPos(ImVec2(20, 200), ImGuiCond_FirstUseEver);
    if (ImGui::Begin("UI panel layout", nullptr, ImGuiWindowFlags_AlwaysAutoResize |
        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoCollapse))
    {
        ImGui::TextUnformatted("Drag the panels to move them.");
        ImGui::Text("Press %s or Esc to save positions and leave.", LayoutKeyLabel());
        ShortcutCombo("Exchange key", true);
        ShortcutCombo("Layout key", false);
        if (shortcutSaveFailed) ImGui::TextUnformatted("Could not save the shortcut. Previous key kept.");
    }
    ImGui::End();
}

void LayoutFrame(float width, float height)
{
    const ShopTheme theme;
    ImGui::GetBackgroundDrawList()->AddRectFilled(ImVec2(0, 0), ImVec2(width, height), IM_COL32(0, 0, 0, 110));
    for (size_t i = 0; i < IM_ARRAYSIZE(panelPositions); ++i) LayoutPanel(static_cast<PositionPanel>(i), width, height);
    LayoutHelp();
    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) CloseLayout();
}
}
