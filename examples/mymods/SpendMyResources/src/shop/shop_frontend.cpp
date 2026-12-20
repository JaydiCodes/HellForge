#include "frontend/frontend_internal.h"
#include "../text/checkout.h"
#include "../text/loadouts.h"
#include "../text/settings.h"
#include "json.h"
#include "canvas.h"
#include "local_stats.h"
#include "sounds.h"
#include <array>
#include <cmath>
#include <cstdio>

namespace editorapp
{
const HfApi* api;
HfMod* mod;
std::wstring modsFolder;
static void (*showModal)(bool);
bool shopOpen;
MenuScreen menuScreen;
static bool loadoutOpen;
static bool configWarningOpen;
static void (*closeWindow)();
enum class ConfigExit { None, Back, Close };
static ConfigExit configExit;

static bool HoldingInput()
{
    return shopOpen || menuScreen != MenuScreen::Closed || configWarningOpen;
}

// Other screens can cover checkout without releasing game input.
void SetScreens(bool shop, MenuScreen screen)
{
    const bool held = HoldingInput();
    shopOpen = shop;
    menuScreen = screen;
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

static void FinishMenu()
{
    configExit = ConfigExit::None;
    if (menuScreen == MenuScreen::Layout) CloseLayout();
    if (menuScreen == MenuScreen::Config) ResetConfigDrafts();
    if (menuScreen == MenuScreen::Upgrades) CloseUpgradeBrowser();
    SetScreens(shopOpen, MenuScreen::Closed);
}

void CloseMenu()
{
    if (((menuScreen == MenuScreen::Config || menuScreen == MenuScreen::Layout) && ConfigHasUnsavedChanges()) ||
        (menuScreen == MenuScreen::Upgrades && LoadoutHasUnsavedChanges()))
    {
        if (menuScreen == MenuScreen::Layout) CloseLayout();
        configExit = ConfigExit::Close;
        return;
    }
    closeWindow();
    FinishMenu();
}

void CloseCheckout(bool ready)
{
    SetScreens(false, menuScreen);
    SmrFinishCheckout(ready);
}

void BackMenu()
{
    if (menuScreen == MenuScreen::Layout)
        CloseLayout();
    else if (menuScreen == MenuScreen::Config)
    {
        if (ConfigHasUnsavedChanges())
        {
            configExit = ConfigExit::Back;
            return;
        }
        ResetConfigDrafts();
        SetScreens(shopOpen, MenuScreen::Home);
    }
    else if (menuScreen == MenuScreen::Exchange)
        SetScreens(shopOpen, MenuScreen::Home);
    else if (menuScreen == MenuScreen::Upgrades)
    {
        if (LoadoutHasUnsavedChanges())
        {
            configExit = ConfigExit::Back;
            return;
        }
        CloseUpgradeBrowser();
        SetScreens(shopOpen, MenuScreen::Home);
    }
    else if (menuScreen == MenuScreen::Home)
        CloseMenu();
}

bool ConfigExitPending() { return configExit != ConfigExit::None; }
void CancelConfigExit() { configExit = ConfigExit::None; }

void ConfirmConfigExit()
{
    const ConfigExit action = configExit;
    configExit = ConfigExit::None;
    if (menuScreen == MenuScreen::Upgrades)
    {
        if (action == ConfigExit::Back)
        {
            CloseUpgradeBrowser();
            SetScreens(shopOpen, MenuScreen::Home);
        }
        else if (action == ConfigExit::Close)
        {
            closeWindow();
            FinishMenu();
        }
        return;
    }
    ResetConfigDrafts();
    if (action == ConfigExit::Back) SetScreens(shopOpen, MenuScreen::Home);
    else if (action == ConfigExit::Close)
    {
        closeWindow();
        FinishMenu();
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
    InitUpgradeLoadouts();
    InitPanelPositions();
    LoadPanelPositions();
    modsFolder = IconCacheFolder(host);
    const std::wstring atlas = modsFolder.empty() ? L"" : modsFolder + L"\\hellforge-editor\\game-icons.bin";
    if (!icons::Load(atlas) && api->log)
        api->log(mod, "No local game icon cache available; using fallback icons and text on upgrade and stratagem tiles.");
    const std::wstring images = hfjson::Wide(host.modFolder) + L"\\images\\";
    for (const char* file : kCurrencyIcons)
        if ((host.modFolder.empty() || !icons::AddImage(icons::MOD, file, images + hfjson::Wide(file))) && api->log)
            api->log(mod, "Currency icon %s is missing or unreadable; using its fallback.", file);
}

void Opened()
{
    if (SmrConfigAttention()[0] || configWarningOpen)
    {
        closeWindow();
        return;
    }
    if (menuScreen != MenuScreen::Closed)
    {
        CloseMenu();
        return;
    }
    if (shopOpen)
    {
        unsigned gearCost, price[CURRENCY_COUNT];
        int pending;
        SmrCheckout(&gearCost, price, &pending);
        if (pending)
        {
            closeWindow();
            return;
        }
    }
    SetScreens(shopOpen, MenuScreen::Home);
}
// The host closes first on the hotkey; modal input keeps a discard prompt visible.
void Closed() { CloseMenu(); }

void Tick()
{
    if (SmrConfigAttention()[0])
    {
        const auto state = api->game_state(mod);
        if (state == HF_STATE_SHIP || state == HF_STATE_MISSION)
        {
            if (menuScreen != MenuScreen::Closed) CloseMenu();
            SetConfigWarning(true);
        }
        return;
    }
    FollowKills();
    FollowKillSummary();
    loadoutOpen = SmrLoadoutOpen(mod) != 0;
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
        SetScreens(true, menuScreen);
        LoadoutCheckoutOpened();
        if (menuScreen != MenuScreen::Closed) CloseMenu();
    }
    // Ready is pressed for the player only once the game has its input back.
    else if (shopOpen && menuScreen == MenuScreen::Closed && SmrCheckoutComplete())
        CloseCheckout(true);
}

float PixelScale(float, float) { return UiScale(); }
bool NoticeShown()
{
    return (loadoutOpen || KillCardShowing(killClock()) ||
        (api->game_state(mod) == HF_STATE_MISSION && SmrGetAutoStimView().visible)) &&
        !HoldingInput();
}

static void AutoStimOverlay(float width, float height)
{
    if (HoldingInput() || api->game_state(mod) != HF_STATE_MISSION) return;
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

void Overlay(ImDrawList*, float width, float height)
{
    AutoStimOverlay(width, height);
    if (!NoticeShown()) return;
    const ShopTheme theme;
    if (!loadoutOpen || KillSummaryShowing(killClock()))
    {
        KillRewardFrame(width, height);
        return;
    }
    SmrLoadoutQuote quote;
    bool valid = SmrQuoteLoadout(mod, &quote) != 0;
    PreparePanel(PositionPanel::LoadoutCost, width, height);
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
        ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoInputs;
    if (ImGui::Begin(SMR_TEXT_LOADOUT_COST, nullptr, flags))
    {
        if (!valid)
            ImGui::TextUnformatted(SMR_TEXT_LOADOUT_COST_UNAVAILABLE);
        else
        {
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kAccentText), SMR_TEXT_LOADOUT_COST_TOTAL, quote.total);
            if (quote.balance_ready) ImGui::TextDisabled(SMR_TEXT_LOADOUT_BALANCE, quote.balance);
            else ImGui::TextDisabled(SMR_TEXT_LOADOUT_BALANCE_UNAVAILABLE);
            if (quote.count)
            {
                ImGui::Separator();
                for (size_t i = 0; i < quote.count; ++i)
                {
                    const SmrQuoteLine& item = quote.items[i];
                    if (item.due) ImGui::Text(SMR_TEXT_LOADOUT_ITEM_COST, item.name, item.due);
                    else ImGui::TextDisabled(SMR_TEXT_ACCESS_READY_FORMAT, item.name);
                }
            }
            if (quote.balance_ready && quote.total > quote.balance)
                ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kWarning), SMR_TEXT_LOADOUT_INSUFFICIENT_FUNDS);
        }
    }
    TrackPanel(PositionPanel::LoadoutCost);
    ImGui::End();
}

void PrepareMenuWindow(float width, float height)
{
    ImGui::SetNextWindowPos(ImVec2(width * 0.5f, height * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(std::min(UiPixels(1020), width), std::min(UiPixels(700), height)), ImGuiCond_Always);
}

static void HomeFrame(float width, float height)
{
    const ShopTheme theme;
    PrepareMenuWindow(width, height);
    if (ImGui::Begin(SMR_TEXT_MENU_WINDOW, nullptr, ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoTitleBar))
    {
        const ImVec2 available = ImGui::GetContentRegionAvail();
        const float left = ImGui::GetCursorPosX();
        ImGui::Dummy(ImVec2(0, std::max(0.0f, available.y * 0.20f)));
        const auto centerText = [left, available](const char* text) {
            ImGui::SetCursorPosX(left + std::max(0.0f, (available.x - ImGui::CalcTextSize(text).x) * 0.5f));
            ImGui::TextUnformatted(text);
        };
        ImGui::PushStyleColor(ImGuiCol_Text, kAccentText);
        ImGui::PushFont(UiMenuTitleFont());
        centerText(SMR_TEXT_MENU_TITLE);
        ImGui::PopFont();
        ImGui::PopStyleColor();
        ImGui::Dummy(ImVec2(0, UiPixels(12)));
        centerText(SMR_TEXT_MENU_HOME);
        ImGui::Dummy(ImVec2(0, UiPixels(32)));
        const float buttonWidth = std::min(UiPixels(420), available.x);
        const auto option = [left, available, buttonWidth](const char* label) {
            ImGui::SetCursorPosX(left + (available.x - buttonWidth) * 0.5f);
            const bool pressed = ImGui::Button(label, ImVec2(buttonWidth, UiPixels(54)));
            HoverHighlight(label);
            return pressed;
        };
        if (option(SMR_TEXT_MENU_EXCHANGE)) SetScreens(shopOpen, MenuScreen::Exchange);
        if (option(SMR_TEXT_MENU_UPGRADES)) OpenUpgradeBrowser();
        if (option(SMR_TEXT_MENU_SETTINGS)) SetScreens(shopOpen, MenuScreen::Config);
        ImGui::Dummy(ImVec2(0, UiPixels(20)));
        char closeHelp[80];
        snprintf(closeHelp, sizeof closeHelp, SMR_TEXT_MENU_CLOSE_HELP, hf_overlay_key_label);
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        centerText(closeHelp);
        ImGui::PopStyleColor();
    }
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
        if (ImGui::Begin(SMR_TEXT_RECOVERY_WINDOW, nullptr,
                ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoCollapse))
        {
            ImGui::TextWrapped(SMR_TEXT_RECOVERY_INSTRUCTIONS);
            ImGui::BeginChild("Configuration issues", ImVec2(0, -UiPixels(50)));
            ImGui::PushTextWrapPos(0);
            ImGui::TextUnformatted(SmrConfigAttention());
            ImGui::PopTextWrapPos();
            ImGui::EndChild();
            if (ImGui::Button(SMR_TEXT_RECOVERY_ACKNOWLEDGE))
            {
                SmrAcknowledgeConfigAttention();
                SetConfigWarning(false);
            }
        }
        ImGui::End();
        return;
    }
    if (menuScreen != MenuScreen::Closed && !ConfigExitPending() && ImGui::IsKeyPressed(ImGuiKey_Escape, false))
    {
        BackMenu();
        return;
    }
    if (menuScreen == MenuScreen::Home) HomeFrame(width, height);
    else if (menuScreen == MenuScreen::Exchange) ExchangeFrame(width, height);
    else if (menuScreen == MenuScreen::Upgrades) UpgradesFrame(width, height);
    else if (menuScreen == MenuScreen::Config) ConfigFrame(width, height);
    else if (menuScreen == MenuScreen::Layout) LayoutFrame(width, height);
    else if (shopOpen) CheckoutFrame(width, height);
}

void Frame(ImDrawList* list, float width, float height, float dt) { Modal(list, width, height, dt); }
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

ImFont* editorapp::UiMenuTitleFont()
{
    const size_t requested = UiFontIndex();
    const size_t family = UiFontAvailable(requested) ? requested : 0;
    const int pixels = std::min(kMaxFontPixels, UiFontPixels(UiScale()) + 6);
    return bakedFonts[family][pixels - kMinFontPixels];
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
