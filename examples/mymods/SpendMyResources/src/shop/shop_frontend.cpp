#include "frontend/frontend_internal.h"
#include "json.h"
#include "canvas.h"
#include "imgui_internal.h"
#include "local_stats.h"
#include "sounds.h"
#include <array>
#include <cmath>
#include <cstdio>

namespace editorapp
{
const HfApi* api;
HfMod* mod;
static void (*showModal)(bool);
bool shopOpen;
bool exchangeOpen;
SettingsScreen settingsScreen;
static bool loadoutOpen;
static bool configWarningOpen;
static void (*closeWindow)();
static ImRect pickerButtonRect;
// The game must not receive the release of a click that began on the button.
static bool pickerButtonVisible, pickerButtonPressed, pickerButtonOwnsClick;

static bool HoldingInput()
{
    return shopOpen || settingsScreen != SettingsScreen::Closed || configWarningOpen;
}

// Other screens can cover checkout without releasing game input.
void SetScreens(bool shop, SettingsScreen settings)
{
    const bool held = HoldingInput();
    shopOpen = shop;
    settingsScreen = settings;
    const bool hold = HoldingInput();
    if (hold != held) showModal(hold);
}

static void SetConfigWarning(bool open)
{
    const bool held = HoldingInput();
    configWarningOpen = open;
    const bool hold = HoldingInput();
    if (hold != held) showModal(hold);
}

void CloseExchange()
{
    closeWindow();
    exchangeOpen = false;
}

void CloseCheckout(bool ready)
{
    if (exchangeOpen) CloseExchange();
    SetScreens(false, settingsScreen);
    SmrFinishCheckout(ready);
}

void ToggleSettings()
{
    if (settingsScreen == SettingsScreen::Layout)
        CloseLayout();
    else if (settingsScreen == SettingsScreen::Config)
    {
        ResetConfigDrafts();
        SetScreens(shopOpen, SettingsScreen::Closed);
    }
    else
    {
        if (exchangeOpen) CloseExchange();
        SetScreens(shopOpen, SettingsScreen::Config);
    }
}

static std::wstring IconCacheFolder(const Host& host)
{
    std::wstring folder = hfjson::Wide(host.modFolder);
    std::wstring mods;
    while (!folder.empty())
    {
        const size_t end = folder.find_last_not_of(L"\\/");
        if (end == std::wstring::npos) break;
        folder.resize(end + 1);
        const size_t slash = folder.find_last_of(L"\\/");
        const std::wstring name = folder.substr(slash == std::wstring::npos ? 0 : slash + 1);
        if (mods.empty() && _wcsicmp(name.c_str(), L"mods") == 0) mods = folder;
        if ((_wcsicmp(name.c_str(), L".unpacked") == 0 || _wcsicmp(name.c_str(), L".synced") == 0) &&
            slash != std::wstring::npos)
            return folder.substr(0, slash);
        if (slash == std::wstring::npos) break;
        folder.resize(slash);
    }
    return mods.empty() ? hfjson::Wide(host.modsFolder) : mods;
}

void Init(const Host& host)
{
    api = host.api;
    mod = host.mod;
    showModal = host.modal;
    closeWindow = host.close;
    configWarningOpen = false;
    InitPanelPositions();
    LoadPanelPositions();
    const std::wstring folder = IconCacheFolder(host);
    const std::wstring atlas = folder.empty() ? L"" : folder + L"\\hellforge-editor\\game-icons.bin";
    if (!icons::Load(atlas) && api->log)
        api->log(mod, "No local game icon cache available; using fallback icons and named stratagem tiles.");
    const std::wstring images = hfjson::Wide(host.modFolder) + L"\\images\\";
    for (const char* file : kCurrencyIcons)
        if ((host.modFolder.empty() || !icons::AddImage(icons::MOD, file, images + hfjson::Wide(file))) && api->log)
            api->log(mod, "Currency icon %s is missing or unreadable; using its fallback.", file);
}

void Opened()
{
    if (SmrConfigAttention()[0] || configWarningOpen || settingsScreen != SettingsScreen::Closed)
    {
        CloseExchange();
        return;
    }
    if (shopOpen)
    {
        unsigned gearCost, price[CURRENCY_COUNT];
        int pending;
        SmrCheckout(&gearCost, price, &pending);
        if (pending)
        {
            CloseExchange();
            return;
        }
    }
    exchangeOpen = true;
}
void Closed() { exchangeOpen = false; }

void Tick()
{
    if (SmrConfigAttention()[0])
    {
        const auto state = api->game_state(mod);
        if (state == HF_STATE_SHIP || state == HF_STATE_MISSION)
        {
            if (exchangeOpen) CloseExchange();
            SetConfigWarning(true);
        }
        return;
    }
    FollowKills();
    FollowKillSummary();
    FollowLayoutKey();
    bool onShip = api->game_state(mod) == HF_STATE_SHIP;
    loadoutOpen = SmrLoadoutOpen(mod) != 0;
    if (!loadoutOpen || HoldingInput() || exchangeOpen)
        pickerButtonVisible = pickerButtonPressed = false;
    if (exchangeOpen && !onShip) CloseExchange();
    if (!loadoutOpen)
    {
        if (shopOpen) CloseCheckout();
        else SmrFinishCheckout(false);
        return;
    }
    if (SmrTakeCheckoutRequest())
    {
        checkoutPanel = CheckoutPanel::Destroyer;
        tabIndicator = 0.0f;
        upgradeDetailViews = {};
        destroyerSelection = 0;
        destroyerExtra = 0;
        helldiverSelection = SMR_PERK_PRIMARY_TRADEOFF;
        SetScreens(true, settingsScreen);
        if (exchangeOpen) CloseExchange();
    }
    // Ready is pressed for the player only once the game has its input back.
    else if (shopOpen && !exchangeOpen && settingsScreen == SettingsScreen::Closed && SmrCheckoutComplete())
        CloseCheckout(true);
}

float PixelScale(float, float) { return UiScale(); }
bool NoticeShown()
{
    return (loadoutOpen || KillCardShowing(killClock()) ||
        (api->game_state(mod) == HF_STATE_MISSION && SmrGetAutoStimView().visible)) &&
        !HoldingInput() && !exchangeOpen;
}

static void AutoStimOverlay(float width, float height)
{
    if (HoldingInput() || exchangeOpen || api->game_state(mod) != HF_STATE_MISSION) return;
    const SmrAutoStimView view = SmrGetAutoStimView();
    if (!view.visible) return;

    ImVec2 position, pivot;
    PanelPlace(PositionPanel::AutoStim, width, height, &position, &pivot);
    const float progress = static_cast<float>(std::clamp(view.cooldown_progress, 0.0, 1.0));
    const float ready = static_cast<float>(std::clamp(view.ready_progress, 0.0, 1.0));
    const float pulse = progress >= 1.0f ?
        0.94f + 0.06f * (0.5f + 0.5f * std::sin(static_cast<float>(ImGui::GetTime()) * 12.5663706f)) : 1.0f;
    DrawAutoStimIndicator(ImGui::GetForegroundDrawList(), position, UiPixels(kAutoStimSquareSize), progress,
        (1.0f - ready) * pulse);
}

void AddModContent()
{
    if (!api->content) return;
    for (uint32_t i = 0;; ++i)
    {
        HfContent entry{};
        entry.size = sizeof entry;
        if (!api->content(mod, i, &entry)) break;
        if (entry.kind != HF_KIND_STRATAGEM || !entry.icon || !entry.icon[0]) continue;
        bool autoMasks = false;
        const auto file = icons::ModIconFile(entry.folder ? entry.folder : "", entry.icon, &autoMasks);
        if ((file.empty() || !icons::AddStratagem(entry.icon, file, autoMasks)) && api->log)
            api->log(mod, "Extra Stratagem Slot: icon %s could not be loaded; using the base icon or name.", entry.icon);
    }
}
void ModsChanged() {}

bool OverlayButtonInput(UINT message, LPARAM position, bool active)
{
    if (message == WM_KILLFOCUS || message == WM_CANCELMODE)
    {
        pickerButtonPressed = false;
        if (message == WM_KILLFOCUS) pickerButtonOwnsClick = false;
        return false;
    }
    const ImVec2 point(static_cast<short>(LOWORD(position)), static_cast<short>(HIWORD(position)));
    const bool hit = active && pickerButtonVisible && pickerButtonRect.Contains(point) &&
        SmrGetPickerFilter() != SMR_PICKER_FILTER_UNAVAILABLE && SmrLoadoutOpen(mod);
    if (message == WM_LBUTTONDOWN || message == WM_LBUTTONDBLCLK)
    {
        pickerButtonOwnsClick = pickerButtonPressed = hit;
        return hit;
    }
    if (message != WM_LBUTTONUP || !pickerButtonOwnsClick) return false;
    if (pickerButtonPressed && hit) SmrTogglePickerFilter();
    pickerButtonPressed = pickerButtonOwnsClick = false;
    return true;
}

void Overlay(ImDrawList*, float width, float height)
{
    pickerButtonVisible = false;
    AutoStimOverlay(width, height);
    if (!NoticeShown()) return;
    const ShopTheme theme;
    if (!loadoutOpen || KillSummaryShowing(killClock()))
    {
        pickerButtonPressed = false;
        KillRewardFrame(width, height);
        return;
    }
    SmrLoadoutQuote quote;
    bool valid = SmrQuoteLoadout(mod, &quote) != 0;
    PreparePanel(PositionPanel::LoadoutCost, width, height);
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
        ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoInputs;
    if (ImGui::Begin("Loadout cost", nullptr, flags))
    {
        if (!valid)
            ImGui::TextUnformatted("Loadout cost unavailable");
        else
        {
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kAccentText), "Loadout cost: %u Req", quote.total);
            if (quote.balance_ready) ImGui::TextDisabled("Available: %u Req", quote.balance);
            else ImGui::TextDisabled("Requisition balance unavailable");
            if (quote.count)
            {
                ImGui::Separator();
                for (size_t i = 0; i < quote.count; ++i)
                {
                    const SmrQuoteLine& item = quote.items[i];
                    if (item.due) ImGui::Text("%s - %u Req", item.name, item.due);
                    else ImGui::TextDisabled("%s - Access ready", item.name);
                }
            }
            if (quote.balance_ready && quote.total > quote.balance)
                ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kWarning), "Not enough requisition");
        }
        const SmrPickerFilter filter = SmrGetPickerFilter();
        const bool available = filter != SMR_PICKER_FILTER_UNAVAILABLE;
        if (pickerButtonPressed) ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
        ShopButton(filter == SMR_PICKER_HIDE_PRICED ? "Show priced items" : "Hide priced items", available);
        if (pickerButtonPressed) ImGui::PopStyleColor();
        if (available && ImGui::IsItemVisible())
        {
            pickerButtonRect = ImRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
            pickerButtonRect.ClipWith(ImGui::GetCurrentWindow()->ClipRect);
            pickerButtonVisible = !pickerButtonRect.IsInverted();
        }
    }
    if (!pickerButtonVisible) pickerButtonPressed = false;
    TrackPanel(PositionPanel::LoadoutCost);
    ImGui::End();
}

void Modal(ImDrawList*, float width, float height, float)
{
    const ConfigReadGuard configRead;
    if (configWarningOpen)
    {
        const ShopTheme theme;
        ImGui::SetNextWindowPos(ImVec2(width * 0.5f, height * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowSize(ImVec2(std::min(UiPixels(640), width), std::min(UiPixels(420), height)), ImGuiCond_Always);
        if (ImGui::Begin("Spend My Resources: configuration needs attention", nullptr,
                ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoCollapse))
        {
            ImGui::TextWrapped("Your configuration requires attention. Close the game before reviewing files in "
                "userdata/environment/Local/SpendMyResources under your HellForge installation.");
            ImGui::BeginChild("Configuration issues", ImVec2(0, -UiPixels(50)));
            ImGui::PushTextWrapPos(0);
            ImGui::TextUnformatted(SmrConfigAttention());
            ImGui::PopTextWrapPos();
            ImGui::EndChild();
            if (ImGui::Button("Acknowledge"))
            {
                SmrAcknowledgeConfigAttention();
                SetConfigWarning(false);
            }
        }
        ImGui::End();
        return;
    }
    if (settingsScreen != SettingsScreen::Closed && ImGui::IsKeyPressed(ImGuiKey_Escape, false))
    {
        ToggleSettings();
        return;
    }
    if (settingsScreen == SettingsScreen::Config) ConfigFrame(width, height);
    else if (settingsScreen == SettingsScreen::Layout) LayoutFrame(width, height);
    else if (shopOpen) CheckoutFrame(width, height);
}
void SaveStatus(bool, const std::string&) {}
}

namespace
{
using namespace editorapp;
std::array<std::array<ImFont*, kMaxFontPixels - kMinFontPixels + 1>, IM_ARRAYSIZE(kUiFonts)> bakedFonts;

void AddFontSizes(ImFontAtlas& atlas, size_t family, std::string* data = nullptr)
{
    ImFontConfig config;
    config.OversampleH = config.OversampleV = 1;
    config.PixelSnapH = true;
    config.FontDataOwnedByAtlas = false;
    if (data) snprintf(config.Name, sizeof config.Name, "%s", kUiFonts[family].label);
    for (int pixels = kMinFontPixels; pixels <= kMaxFontPixels; ++pixels)
    {
        config.SizePixels = static_cast<float>(pixels);
        bakedFonts[family][pixels - kMinFontPixels] = data ?
            atlas.AddFontFromMemoryTTF(data->data(), static_cast<int>(data->size()), config.SizePixels, &config) :
            atlas.AddFontDefault(&config);
    }
}

void AddSystemFonts(ImFontAtlas& atlas)
{
    wchar_t folder[MAX_PATH];
    const UINT length = GetWindowsDirectoryW(folder, MAX_PATH);
    if (!length || length >= MAX_PATH)
    {
        if (api->log) api->log(mod, "Cannot locate Windows fonts for Spend My Resources.");
        return;
    }
    const std::wstring fonts = std::wstring(folder, length) + L"\\Fonts\\";
    for (size_t i = 1; i < IM_ARRAYSIZE(kUiFonts); ++i)
    {
        std::string data, why;
        if (!hfjson::ReadFile(fonts + kUiFonts[i].file, &data, &why))
        {
            if (why != "is missing" && api->log)
                api->log(mod, "Spend My Resources font %s %s.", kUiFonts[i].label, why.c_str());
            continue;
        }
        if (data.size() <= 100 || (data.compare(0, 4, "\0\1\0\0", 4) != 0 && data.compare(0, 4, "OTTO") != 0))
        {
            if (api->log) api->log(mod, "Spend My Resources font %s is not a TrueType or OpenType font.", kUiFonts[i].label);
            continue;
        }
        AddFontSizes(atlas, i, &data);
    }
}

bool BakeFonts(ImFontAtlas& atlas)
{
    // Keep every size in one texture so switching fonts or sizes doesn't rebuild the atlas.
    bakedFonts = {};
    AddFontSizes(atlas, 0);
    AddSystemFonts(atlas);
    if (!atlas.Build())
    {
        if (api->log) api->log(mod, "Could not bake Spend My Resources system fonts; using ProggyClean.");
        atlas.Clear();
        bakedFonts = {};
        AddFontSizes(atlas, 0);
        if (!atlas.Build())
        {
            atlas.Clear();
            bakedFonts = {};
            if (api->log) api->log(mod, "Could not bake Spend My Resources fonts; using the default font.");
            return false;
        }
    }
    return true;
}
}

bool editorapp::UiFontAvailable(size_t index)
{
    return index == 0 || bakedFonts[index].front() != nullptr;
}

namespace ui {
bool BuildFonts(float scale)
{
    using namespace editorapp;
    ImGuiIO& io = ImGui::GetIO();
    const bool build = io.Fonts->Fonts.empty();
    if (build && !BakeFonts(*io.Fonts)) return false;
    const size_t requested = UiFontIndex();
    const bool available = UiFontAvailable(requested);
    if (build && !available && api->log)
        api->log(mod, "Spend My Resources font %s is unavailable; using ProggyClean.", kUiFonts[requested].label);
    if (bakedFonts[0].front())
        io.FontDefault = bakedFonts[available ? requested : 0][UiFontPixels(scale) - kMinFontPixels];
    return build;
}
const std::string& FontNote() { static const std::string none; return none; }
}
// The shop does not use the editor's sounds or stats saving.
namespace localstats {
void SetSandboxSaveFolder(const std::wstring&) {}
bool Pending() { return false; }
bool Save(const std::string&, std::string*) { return false; }
}
namespace sounds {
bool Init(const HfApi*, HfMod*) { return false; }
bool Flush() { return false; }
bool Waiting() { return false; }
bool OnGameThread() { return false; }
}
