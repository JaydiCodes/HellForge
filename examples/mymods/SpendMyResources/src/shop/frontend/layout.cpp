#include "frontend_internal.h"
#include "../../config/config_path.h"
#include "json.h"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <cfloat>
#include <cstdio>
#include <cstring>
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
static bool positionSaveFailed;
static bool scaleSaveFailed;
static bool fontSaveFailed;
static bool shareHostConfig, sharingSaveFailed;
enum class FontSizeStatus { Ready, Invalid, SaveFailed };
static FontSizeStatus fontSizeStatus;
static constexpr int kScaleStep = 5;
static constexpr int kDefaultFontPixels = 23;
struct DisplaySettings { int percent = kDefaultScale; size_t font = kVerdanaFontIndex; int fontPixels = kDefaultFontPixels; };
static DisplaySettings display;

float UiScale() { return static_cast<float>(display.percent) / kBaseScale; }
size_t UiFontIndex() { return display.font; }
static int AutoFontPixels(float scale) { return static_cast<int>(13.0f * scale + 1.0f); }
int UiFontPixels(float scale) { return display.fontPixels ? display.fontPixels : AutoFontPixels(scale); }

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
static bool layoutKeyWasDown;
static bool LayoutKeyDown(unsigned key)
{
    DWORD process = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &process);
    return process == GetCurrentProcessId() && (GetAsyncKeyState(key) & 0x8000);
}
// The host forwards new key presses only while it holds input, so the layout shortcut is polled.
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
    scaleSaveFailed = fontSaveFailed = false;
    sharingSaveFailed = false;
    fontSizeStatus = FontSizeStatus::Ready;
    const auto folder = SmrUserDataFolder();
    if (!folder.empty()) panelPositionsPath = folder + L"\\ui-layout.json";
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

static int ReadUiScale(const hfjson::Value& document)
{
    const hfjson::Value* value = document.Find("scale_percent");
    if (!value) return kDefaultScale;
    const double percent = value->AsNumber(0);
    if (percent >= kMinScale && percent <= kMaxScale && std::fmod(percent, kScaleStep) == 0)
        return static_cast<int>(percent);
    if (api->log) api->log(mod, "Spend My Resources UI size is invalid; using %d%%.", kDefaultScale);
    return kDefaultScale;
}

static size_t ReadUiFont(const hfjson::Value& document)
{
    const hfjson::Value* value = document.Find("font");
    if (!value) return kVerdanaFontIndex;
    if (value->kind == hfjson::Value::String)
        for (size_t i = 0; i < IM_ARRAYSIZE(kUiFonts); ++i)
            if (value->text == kUiFonts[i].label) return i;
    if (api->log) api->log(mod, "Spend My Resources UI font is invalid; using %s.", kUiFonts[kVerdanaFontIndex].label);
    return kVerdanaFontIndex;
}

static int ReadUiFontPixels(const hfjson::Value& document)
{
    const hfjson::Value* value = document.Find("font_size_px");
    // Saved layouts omit this field when Match UI size is selected.
    if (!value) return 0;
    const double pixels = value->AsNumber(-1);
    if (pixels >= kMinFontPixels && pixels <= kMaxFontPixels && std::trunc(pixels) == pixels)
        return static_cast<int>(pixels);
    if (api->log) api->log(mod, "Spend My Resources font size is invalid; using %d px.", kDefaultFontPixels);
    return kDefaultFontPixels;
}

void LoadPanelPositions()
{
    if (panelPositionsLoaded) return;
    panelPositionsLoaded = true;
    display = {};
    shareHostConfig = false;
    SmrSetHostConfigSharing(false);
    if (panelPositionsPath.empty()) return;

    std::string text, why;
    if (!hfjson::ReadFile(panelPositionsPath, &text, &why))
    {
        if (why != "is missing" && api->log)
            api->log(mod, "Cannot read Spend My Resources UI settings: %s.", why.c_str());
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
    display = {ReadUiScale(document), ReadUiFont(document), ReadUiFontPixels(document)};
    if (const auto* share = document.Find("share_host_config"))
    {
        if (share->kind == hfjson::Value::Bool) shareHostConfig = share->boolean;
        else if (api->log) api->log(mod, "Spend My Resources host settings sharing is invalid; leaving it off.");
        SmrSetHostConfigSharing(shareHostConfig);
    }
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

static bool SaveSettings(unsigned exchangeKey, unsigned layoutKey, DisplaySettings selected,
    bool share = shareHostConfig)
{
    if (panelPositionsPath.empty())
    {
        if (api->log) api->log(mod, "Cannot save Spend My Resources UI settings: LOCALAPPDATA is unavailable.");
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
    document.At("scale_percent") = hfjson::Value::MakeNumber(selected.percent, true);
    document.At("font") = hfjson::Value::MakeString(kUiFonts[selected.font].label);
    if (share) document.At("share_host_config") = hfjson::Value::MakeBool(true);
    if (selected.fontPixels) document.At("font_size_px") = hfjson::Value::MakeNumber(selected.fontPixels, true);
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
    positionSaveFailed = !SaveSettings(hf_overlay_hotkey.load(), layoutHotkey, display);
}

void HostConfigSharing()
{
    bool share = shareHostConfig;
    HfSession session{};
    if (api->session) api->session(mod, &session);
    ImGui::BeginDisabled(session.role == HF_SESSION_JOINER);
    if (ImGui::Checkbox("Share gameplay settings when hosting", &share))
    {
        sharingSaveFailed = !SaveSettings(hf_overlay_hotkey.load(), layoutHotkey, display, share);
        if (!sharingSaveFailed)
        {
            shareHostConfig = share;
            SmrSetHostConfigSharing(share);
        }
    }
    ImGui::SetItemTooltip("Shares saved prices, exchange rates, kill rewards, and upgrades. Wallets and local files are not shared.");
    ImGui::EndDisabled();
    if (sharingSaveFailed)
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kWarning), "Could not save host sharing. Previous setting kept.");
    if (SmrUsingHostConfig()) ImGui::TextDisabled("Playing with the host's gameplay settings.");
}

bool SetShortcut(bool exchange, unsigned key)
{
    const Shortcut* shortcut = FindShortcut(key);
    if (!shortcut || key == (exchange ? layoutHotkey : hf_overlay_hotkey.load())) return false;
    if (!SaveSettings(exchange ? key : hf_overlay_hotkey.load(), exchange ? layoutHotkey : key, display))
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
    positionSaveFailed = false;
    return true;
}

static ImVec2 OnScreen(ImVec2 position, float width, float height, ImVec2 size)
{
    return ImVec2(std::clamp(position.x, 0.0f, std::max(0.0f, width - size.x)),
        std::clamp(position.y, 0.0f, std::max(0.0f, height - size.y)));
}

// Checkout, exchange, loadout cost, kill reward and Auto-Stim spots chosen for a 1080p screen.
static constexpr ImVec2 kDefaultPositions[kPanelCount] = {{479, 189}, {693, 245}, {577, 88}, {1221, 27}, {936, 933}};

static ImVec2 FitPanel(PositionPanel panel, ImVec2 position, float width, float height, bool placed)
{
    const bool enlarged = display.percent > kBaseScale;
    ImVec2 size(UiPixels(80), UiPixels(40));
    if (panel == PositionPanel::Checkout && (enlarged || !placed)) size = CheckoutSize(width, height);
    else if (panel == PositionPanel::AutoStim) size = ImVec2(UiPixels(kAutoStimLayoutWidth), UiPixels(kAutoStimLayoutHeight));
    else if (panel == PositionPanel::KillReward && (enlarged || !placed)) size.x = UiPixels(kKillCardMinWidth);
    // At the original size, do not move a panel away from the spot the player chose.
    if (enlarged)
    {
        const ImVec2 seen = panelPositions[PositionIndex(panel)].baseSize;
        size.x = std::max(size.x, UiPixels(seen.x));
        size.y = std::max(size.y, UiPixels(seen.y));
    }
    return OnScreen(position, width, height, size);
}

void PanelPlace(PositionPanel panel, float width, float height, ImVec2* position, ImVec2* pivot)
{
    LoadPanelPositions();
    const size_t i = PositionIndex(panel);
    const PanelPosition& state = panelPositions[i];
    *pivot = ImVec2(0, 0);
    *position = FitPanel(panel, state.hasPosition ? state.position : kDefaultPositions[i], width, height, state.hasPosition);
}

void PreparePanel(PositionPanel panel, float width, float height)
{
    ImVec2 position, pivot;
    PanelPlace(panel, width, height, &position, &pivot);
    ImGui::SetNextWindowPos(position, ImGuiCond_Always, pivot);
}

void TrackPanel(PositionPanel panel)
{
    const ImVec2 size = ImGui::GetWindowSize();
    panelPositions[PositionIndex(panel)].baseSize = ImVec2(size.x / UiScale(), size.y / UiScale());
}

void OpenLayout()
{
    for (LayoutPreview& preview : layoutPreviews) preview = {};
    SetScreens(shopOpen, SettingsScreen::Layout);
}

// A panel that was not dragged keeps what it had: its saved position, or its default spot.
void CloseLayout()
{
    for (size_t i = 0; i < IM_ARRAYSIZE(panelPositions); ++i)
    {
        if (!layoutPreviews[i].moved) continue;
        panelPositions[i].position = layoutPreviews[i].position;
        panelPositions[i].hasPosition = true;
    }
    SavePanelPositions();
    SetScreens(shopOpen, SettingsScreen::Config);
}

void FollowLayoutKey()
{
    const bool down = layoutKeyDown(layoutHotkey);
    const bool pressed = down && !layoutKeyWasDown;
    layoutKeyWasDown = down;
    if (pressed) ToggleSettings();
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
    // Fit the preview without overwriting its chosen position when the UI grows.
    const bool dragging = preview.grabbed && ImGui::IsMouseDragging(ImGuiMouseButton_Left);
    if (!preview.grabbed)
    {
        ImVec2 place, pivot(0, 0);
        if (preview.moved) place = FitPanel(panel, preview.position, width, height, true);
        else PanelPlace(panel, width, height, &place, &pivot);
        ImGui::SetNextWindowPos(place, ImGuiCond_Always, pivot);
    }
    const bool checkout = panel == PositionPanel::Checkout;
    const bool titled = checkout || panel == PositionPanel::Exchange;
    if (checkout) ImGui::SetNextWindowSize(CheckoutSize(width, height), ImGuiCond_Always);
    else if (panel == PositionPanel::AutoStim)
        ImGui::SetNextWindowSizeConstraints(ImVec2(UiPixels(kAutoStimLayoutWidth), UiPixels(kAutoStimLayoutHeight)),
            ImVec2(FLT_MAX, FLT_MAX));
    else
    {
        // The preview is as large as the panel was when last shown, so it is placed by its real outline.
        const ImVec2 seen = panelPositions[i].baseSize;
        ImGui::SetNextWindowSizeConstraints(ImVec2(UiPixels(std::max(seen.x, kKillCardMinWidth)), UiPixels(seen.y)),
            ImVec2(FLT_MAX, FLT_MAX));
    }
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse |
        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoNav |
        (checkout ? 0 : ImGuiWindowFlags_AlwaysAutoResize) | (titled ? 0 : ImGuiWindowFlags_NoTitleBar);
    if (ImGui::Begin(kPreviews[i].window, nullptr, flags))
    {
        if (panel == PositionPanel::AutoStim)
        {
            const float side = UiPixels(kAutoStimSquareSize);
            DrawAutoStimIndicator(ImGui::GetWindowDrawList(), ImGui::GetCursorScreenPos(),
                side, 0.6f, 1.0f);
            ImGui::Dummy(ImVec2(side, side));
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
    if (dragging)
    {
        preview.moved = true;
        preview.position = ImGui::GetWindowPos();
    }
    ImGui::End();
}

static void ShortcutCombo(const char* label, bool exchange)
{
    const unsigned selected = exchange ? hf_overlay_hotkey.load() : layoutHotkey;
    const unsigned other = exchange ? layoutHotkey : hf_overlay_hotkey.load();
    ImGui::SetNextItemWidth(UiPixels(100));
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

void LayoutShortcuts()
{
    ShortcutCombo("Exchange key", true);
    ShortcutCombo("Settings key", false);
    if (shortcutSaveFailed)
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kWarning), "Could not save the shortcut. Previous key kept.");
}

void LayoutSaveStatus()
{
    if (positionSaveFailed)
    {
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kWarning), "Could not save panel positions.");
        ImGui::SameLine();
        if (ShopButton("Retry", true)) SavePanelPositions();
    }
}

static bool SaveDisplay(DisplaySettings selected)
{
    if (!SaveSettings(hf_overlay_hotkey.load(), layoutHotkey, selected)) return false;
    display = selected;
    positionSaveFailed = false;
    return true;
}

void UiScaleControls()
{
    const int percent = display.percent;
    int next = percent;
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kAccentText), "UI size: %d%%", percent);
    ImGui::SameLine();
    if (ShopButton("-5%##UiSize", percent > kMinScale)) next = percent - kScaleStep;
    ImGui::SameLine();
    if (ShopButton("+5%##UiSize", percent < kMaxScale, true)) next = percent + kScaleStep;
    ImGui::SameLine();
    if (ShopButton("Reset##UiSize", percent != kDefaultScale)) next = kDefaultScale;
    if (next != percent) scaleSaveFailed = !SaveDisplay({next, display.font, display.fontPixels});
    if (scaleSaveFailed)
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kWarning), "Could not save UI size. Previous size kept.");
}

static void SetFontPixels(int pixels)
{
    fontSizeStatus = SaveDisplay({display.percent, display.font, pixels}) ?
        FontSizeStatus::Ready : FontSizeStatus::SaveFailed;
}

static void UiFontSizeControls()
{
    bool automatic = display.fontPixels == 0;
    const int current = UiFontPixels(UiScale());
    const ImGuiStyle& style = ImGui::GetStyle();
    char text[16];
    snprintf(text, sizeof text, "%d", current);
    ImGui::SetNextItemWidth(std::max(UiPixels(55), ImGui::CalcTextSize("30").x + 2 * style.FramePadding.x + 2));
    // ImGui holds the draft while editing, so the font only changes on commit.
    ImGui::BeginDisabled(automatic);
    const bool entered = ImGui::InputText("Font size (px)", text, sizeof text,
        ImGuiInputTextFlags_CharsDecimal | ImGuiInputTextFlags_AutoSelectAll | ImGuiInputTextFlags_EnterReturnsTrue);
    const bool commit = entered || ImGui::IsItemDeactivatedAfterEdit();
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Checkbox("Match UI size", &automatic))
        SetFontPixels(automatic ? 0 : current);
    else if (!automatic && commit)
    {
        int pixels = 0;
        const char* end = text + strlen(text);
        const auto result = std::from_chars(text, end, pixels);
        if (result.ec != std::errc{} || result.ptr != end || pixels < kMinFontPixels || pixels > kMaxFontPixels)
            fontSizeStatus = FontSizeStatus::Invalid;
        else if (pixels != display.fontPixels) SetFontPixels(pixels);
        else fontSizeStatus = FontSizeStatus::Ready;
    }

    switch (fontSizeStatus)
    {
    case FontSizeStatus::Invalid:
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kWarning),
            "Enter a whole number: %d-%d px.", kMinFontPixels, kMaxFontPixels);
        break;
    case FontSizeStatus::SaveFailed:
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kWarning), "Could not save font size.");
        break;
    case FontSizeStatus::Ready:
        ImGui::TextDisabled("Fixed font size: %d-%d px.", kMinFontPixels, kMaxFontPixels);
        break;
    }
}

void UiFontControls()
{
    const size_t active = UiFontAvailable(display.font) ? display.font : 0;
    const float previewWidth = ImGui::CalcTextSize(kUiFonts[active].label).x + ImGui::GetFrameHeight() +
        2 * ImGui::GetStyle().FramePadding.x;
    ImGui::SetNextItemWidth(std::max(UiPixels(155), previewWidth));
    if (ImGui::BeginCombo("Font", kUiFonts[active].label))
    {
        for (size_t i = 0; i < IM_ARRAYSIZE(kUiFonts); ++i)
        {
            const bool available = UiFontAvailable(i);
            ImGui::BeginDisabled(!available);
            std::string label = kUiFonts[i].label;
            if (!available) label += " (unavailable)";
            if (ImGui::Selectable(label.c_str(), active == i) && available && display.font != i)
                fontSaveFailed = !SaveDisplay({display.percent, i, display.fontPixels});
            ImGui::EndDisabled();
        }
        ImGui::EndCombo();
    }
    UiFontSizeControls();
    if (fontSaveFailed)
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kWarning), "Could not save font. Previous font kept.");
    else if (!UiFontAvailable(display.font))
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kWarning), "%s is unavailable. Using ProggyClean.",
            kUiFonts[display.font].label);
}

void LayoutFrame(float width, float height)
{
    const ShopTheme theme;
    ImGui::GetBackgroundDrawList()->AddRectFilled(ImVec2(0, 0), ImVec2(width, height), IM_COL32(0, 0, 0, 110));
    for (size_t i = 0; i < IM_ARRAYSIZE(panelPositions); ++i) LayoutPanel(static_cast<PositionPanel>(i), width, height);
    ImGui::SetNextWindowPos(ImVec2(20, 20), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(std::min(UiPixels(340), width), 0), ImGuiCond_Always);
    if (ImGui::Begin("UI panel layout", nullptr, ImGuiWindowFlags_AlwaysAutoResize |
        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoCollapse))
    {
        UiScaleControls();
        ImGui::Separator();
        ImGui::TextWrapped("Drag panels to move them. %s or Esc saves positions and returns to settings.", LayoutKeyLabel());
    }
    ImGui::End();
}
}
