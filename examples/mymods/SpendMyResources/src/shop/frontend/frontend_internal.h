#pragma once
#include "../../text/common.h"
#include <windows.h>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <string>
#include "app.h"
#include "icons.h"
#include "../shop_frontend.h"

namespace editorapp
{
extern const HfApi* api;
extern HfMod* mod;
extern std::wstring modsFolder;
extern bool shopOpen;
enum class MenuScreen { Closed, Home, Exchange, Config, Layout, Upgrades };
extern MenuScreen menuScreen;

struct ConfigReadGuard
{
    ConfigReadGuard() { SmrLockConfigRead(); }
    ~ConfigReadGuard() { SmrUnlockConfigRead(); }
};

void SetScreens(bool shop, MenuScreen screen);
void CloseMenu();
void BackMenu();
void CloseCheckout(bool ready = false);
void ResetConfigDrafts();
bool ConfigHasUnsavedChanges();
void DiscardDeactivatedInput();
void DrawCurrentValue(const HfLiveValue* current);
bool ConfigExitPending();
void ConfirmConfigExit();
void CancelConfigExit();
void PrepareMenuWindow(float width, float height);
void ConfigFrame(float width, float height);
void ExchangeFrame(float width, float height);
void InitUpgradeLoadouts();
void OpenUpgradeBrowser();
void CloseUpgradeBrowser();
bool LoadoutHasUnsavedChanges();
void UpgradesFrame(float width, float height);
void LoadoutCheckoutOpened();
bool HasUpgradeLoadouts();
void LoadoutCheckoutPanel(bool pending);
void LoadoutCheckoutWarning();
bool BrowsingUpgrades();
SmrDestroyerStatus UpgradeDestroyer();
SmrHelldiverStatus UpgradeHelldiver();
void UpgradeStratagems(SmrStratagemStatus& status);
unsigned UpgradeEquipmentChoice(const SmrEquipmentGroup& group);
bool UpgradeDraftEditable();
bool ChooseDestroyer(SmrUpgrade upgrade, uint32_t extra, uint32_t stable);
bool ChooseHelldiver(SmrHelldiverTier tier, SmrHelldiverPerk perk);
bool ChooseEquipment(const SmrEquipmentGroup& group, unsigned choice);
bool ChooseStratagem(uint32_t type, SmrHelldiverTier tier, SmrStratagemEffect effect);
bool UpgradeExtraSelected(const SmrExtraChoice& choice);

enum class PositionPanel { Checkout, LoadoutCost, KillReward, AutoStim, Count };
constexpr size_t kPanelCount = static_cast<size_t>(PositionPanel::Count);
struct PanelPosition
{
    ImVec2 position;
    ImVec2 baseSize;
    bool hasPosition;
};
extern PanelPosition panelPositions[kPanelCount];
extern std::wstring panelPositionsPath;
extern bool panelPositionsLoaded;
bool SetShortcut(unsigned key);

inline size_t PositionIndex(PositionPanel panel) { return static_cast<size_t>(panel); }
void InitPanelPositions();
void LoadPanelPositions();
void HostConfigSharing();
void SavePanelPositions();
void PanelPlace(PositionPanel panel, float width, float height, ImVec2* position, ImVec2* pivot);
void PreparePanel(PositionPanel panel, float width, float height);
void TrackPanel(PositionPanel panel);
void OpenLayout();
void CloseLayout();
void LayoutFrame(float width, float height);
void LayoutShortcuts();
void LayoutSaveStatus();
void UiScaleControls();
void UiFontControls();
constexpr int kBaseScale = 100, kDefaultScale = 120, kMinScale = 80, kMaxScale = 150;
float UiScale();
inline float UiPixels(float size) { return size * UiScale(); }

struct UiFontOption { const char* label; const wchar_t* file; };
inline constexpr UiFontOption kUiFonts[] = {
    {"ProggyClean", nullptr}, {"Segoe UI", L"segoeui.ttf"}, {"Arial", L"arial.ttf"}, {"Verdana", L"verdana.ttf"}
};
constexpr size_t kVerdanaFontIndex = 3;
size_t UiFontIndex();
bool UiFontAvailable(size_t index);
constexpr int kMinFontPixels = 8, kMaxFontPixels = 30;
int UiFontPixels(float scale);
ImFont* UiMenuTitleFont();

constexpr ImU32 kText = IM_COL32(238, 240, 238, 255);
constexpr ImU32 kAccent = IM_COL32(250, 219, 67, 255);
constexpr ImU32 kAccentText = IM_COL32(255, 235, 147, 255);
constexpr ImU32 kWarning = IM_COL32(251, 161, 119, 255);
constexpr ImU32 kSurface = IM_COL32(32, 38, 46, 255);
constexpr ImU32 kSelectedSurface = IM_COL32(63, 57, 34, 255);
constexpr ImU32 kBorder = IM_COL32(82, 93, 104, 255);
constexpr float kCurrencyIconSize = 16.0f;
// The kill reward card's minimum width; it keeps the centered card from jittering as the digits change.
constexpr float kKillCardMinWidth = 220.0f;
constexpr float kAutoStimSquareSize = 44.0f;
constexpr float kAutoStimLayoutWidth = 220.0f;
constexpr float kAutoStimLayoutHeight = 60.0f;
inline constexpr size_t kUpgradeCurrencies[] = {
    REQUISITION_SLIPS, FORGE_CREDITS, COMMON_SAMPLES, RARE_SAMPLES, SUPER_SAMPLES
};
extern const char* const kCurrencyIcons[CURRENCY_COUNT];

struct ShopTheme
{
    ShopTheme();
    ~ShopTheme();

private:
    const ImGuiStyle originalStyle;
};
void HoverHighlight(const char* label, bool enabled = true);
bool ShopButton(const char* label, bool enabled, bool primary = false);
std::string WrapLabel(std::string text, float width);
bool CompactSettingsTabs(std::initializer_list<const char*> labels);
std::string SettingsTabLabel(const char* label, const char* compact, bool useCompact);
bool BeginLoadoutPicker(const char* button, const char* popup, const char* search, ImGuiTextFilter& filter, bool enabled);
struct TileIcon
{
    const icons::Icon* mask = nullptr;
    const icons::Icon* white = nullptr;
};
TileIcon FindGameStratagemIcon(const char* sprite);
void DrawGameIcon(TileIcon icon, ImU32 tint, ImVec2 center, float size);
bool UpgradeTile(const char* label, float side, bool selected, TileIcon icon = {});
bool UpgradeStatsToggle(bool& showStats);
std::string Amount(unsigned amount, const char* name);
void DrawIconLayer(const icons::Icon& icon, ImU32 color, ImVec2 center, float size);
void DrawAutoStimIndicator(ImDrawList* draw, ImVec2 min, float side, float cooldownProgress, float alpha);
void DrawCurrencyGraphic(size_t currency, ImVec2 min, float side);
void DrawCurrencyIcon(size_t currency, const char* detail = SMR_TEXT_WALLET_BALANCE_COST);
void DrawCurrencyAmount(size_t currency, uint64_t amount);
void UpgradeCostValues(const unsigned price[CURRENCY_COUNT], const unsigned balance[CURRENCY_COUNT], bool stacked = false);
void CheckoutCostValues(uint64_t requisition, bool requisitionReady,
    const unsigned price[CURRENCY_COUNT], const unsigned balance[CURRENCY_COUNT]);

enum class CheckoutPanel { Destroyer, Helldiver, Equipment, Stratagems, Loadouts, Purchase };
extern CheckoutPanel checkoutPanel;
extern float tabIndicator;
struct StratagemPreview
{
    uint32_t type;
    SmrHelldiverTier tier;
    SmrStratagemEffect effect;
};
struct UpgradeDetailViews
{
    bool destroyer, helldiver, equipment[SMR_MAX_EQUIPMENT_GROUPS], stratagemStats;
    unsigned equipmentPreview[SMR_MAX_EQUIPMENT_GROUPS];
    StratagemPreview stratagem;
};
extern UpgradeDetailViews upgradeDetailViews;
extern size_t destroyerSelection;
extern uint32_t destroyerExtra;
extern SmrHelldiverPerk helldiverSelection;
extern const char* const kHelldiverTiers[SMR_TIER_COUNT];
struct PerkIcon
{
    icons::Kind kind;
    const char* sprite;
    const char* abbreviation;
};
extern const PerkIcon kPerkIcons[SMR_PERK_COUNT];

const char* UpgradeName(SmrUpgrade upgrade);
float DestroyerTileSide(float width);
void DestroyerPanel(SmrDestroyerStatus upgrade, bool pending, float tileSide);
void DestroyerActions(bool pending);
const char* PerkName(SmrHelldiverPerk perk);
void HelldiverPanel(const SmrHelldiverStatus& status, bool pending, float tileSide);
void HelldiverActions(bool pending);
void EquipmentPanel(bool pending, float tileSide);
void EquipmentActions(bool pending);
const char* StratagemEffectName(SmrStratagemEffect effect);
void StratagemPanel(SmrStratagemStatus& status, bool pending, float tileSide);
void StratagemActions(const SmrStratagemStatus& status, bool pending);
ImVec2 CheckoutSize(float width, float height);
void CheckoutFrame(float width, float height);

extern ULONGLONG (WINAPI* killClock)();
constexpr ULONGLONG kKillCountMs = 700, kKillBlipIntervalMs = 100;
using PostKillAudio = uint32_t (*)(uint32_t, uint64_t, uint32_t, void*, void*, uint32_t, void*, uint32_t);
bool InitKillAudio(const HfApi* api, HfMod* mod, PostKillAudio post);
void QueueKillBlip();
bool KillCardShowing(ULONGLONG now);
bool KillSummaryShowing(ULONGLONG now);
float KillCardAlpha(ULONGLONG now);
double KillCardAmount(ULONGLONG now);
void FollowKills();
void FollowKillSummary();
void KillRewardFrame(float width, float height);
}
