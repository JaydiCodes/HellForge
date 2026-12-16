#include "../src/shop/frontend/frontend_internal.h"
#include "../src/config/config_path.h"
#include "canvas.h"
#include "imgui_internal.h"
#include "imgui_impl_dx11.h"
#include "input_capture.h"
#include "json.h"
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstring>
#include "sounds.h"
#include <stdarg.h>
#include <stdlib.h>
#include <vector>

#define CHECK(test) do { if (!(test)) { printf("FAIL line %d: %s\n", __LINE__, #test); exit(1); } } while (0)

static bool requested, modalShown;
static int modalChanges;
static unsigned due = 2750;
static int transactionPending;
static bool automaticReady;
static HfApi fixtureApi;
static bool pickerOpen = true;
static uint32_t fixtureState = HF_STATE_SHIP;
static bool windowClosed;
static int exchangeCalls;
static size_t exchangeFrom, exchangeTo;
static unsigned exchangeBatches;
static unsigned exchangeAmounts[CURRENCY_COUNT] = {5000, 10, 10, 10, 10};
static unsigned exchangeCaps[CURRENCY_COUNT] = {50000, 500, 500, 500, 500};
static bool exchangeReady = true, exchangePending;
static bool checkoutComplete;
static int purchaseCalls, continueCalls;
static std::string fixtureLog;
struct HfMod { const HfApi* api; };
static HfMod fixtureMod = {&fixtureApi};
static SmrDestroyerStatus upgrade = {{5000, 40, 20, 3, 50}, 1, SMR_UPGRADE_NONE, SMR_UPGRADE_NONE, 0, {}};
static SmrUpgradeTuning tuning[SMR_UPGRADE_COUNT] = {
    {}, {{2000, 10, 5, 1, 10}, -66, 50, 0, 0, 0}, {{2000, 10, 5, 1, 10}, 0, 50, 20, 2, 30},
    {{2000, 10, 5, 1, 10}, -66, 50, 0, 0, 0}, {{2000, 2, 0, 1, 7}, -62.5, -25, 0, 0, 0},
    {{2000, 10, 5, 1, 50}, 0, 10, 0, 0, 0},
};
static constexpr uint32_t kCustomExtra = 150;
static constexpr char kCustomIcon[] = "fixture/icons/custom";
static constexpr char kHellbombIcon[] = "B-100 Portable Hellbomb";
static constexpr char kEquipmentIcon[] = "R-4 Hyena";
static constexpr char kStratagemIcon[] = "Eagle Airstrike";
static char customModFolder[MAX_PATH * 4];
static constexpr SmrExtraChoice extraChoices[] = {
    {HF_STRATAGEM_EAGLE_500KG_BOMB, "Eagle 500kg Bomb", HF_CATEGORY_OFFENSIVE, 0, 0, nullptr},
    {HF_STRATAGEM_EAGLE_AIRSTRIKE, "Eagle Airstrike", HF_CATEGORY_OFFENSIVE, 0, 0, nullptr},
    {HF_STRATAGEM_MS11_SOLO_SILO, "MS-11 Solo Silo", HF_CATEGORY_SUPPLY, 0, 0, nullptr},
    {HF_STRATAGEM_HELLBOMB_BACKPACK, "Hellbomb Backpack", HF_CATEGORY_SUPPLY, 0, 0, nullptr},
    {HF_STRATAGEM_AG16_GATLING_SENTRY, "A/G-16 Gatling Sentry", HF_CATEGORY_DEFENSIVE, 0, 0, nullptr},
    {kCustomExtra, "Custom Eagle", HF_CATEGORY_OFFENSIVE, 1, HF_STRATAGEM_EAGLE_AIRSTRIKE, kCustomIcon},
    {151, "Inherited Eagle", HF_CATEGORY_OFFENSIVE, 2, HF_STRATAGEM_EAGLE_AIRSTRIKE, nullptr},
};
static bool quoteValid = true;
static SmrLoadoutQuote loadoutQuote = {2000, 1000, 1, 2, {{"R-36 Eruptor", 0}, {"MS-11 Solo Silo", 2000}}};
const char* g_hellforgePixelShader = nullptr;
static uint32_t FixtureState(HfMod*) { return fixtureState; }
static void CaptureLog(HfMod*, const char* format, ...)
{
    char text[512];
    va_list args;
    va_start(args, format);
    vsnprintf(text, sizeof text, format, args);
    va_end(args);
    fixtureLog += text;
    fixtureLog += '\n';
}
static void Show(bool on)
{
    CHECK(modalShown != on);
    modalShown = on;
    ++modalChanges;
}
static void Close() { windowClosed = true; }

static int CustomStratagemContent(HfMod*, uint32_t index, HfContent* entry)
{
    CHECK(entry->size == sizeof *entry);
    if (index) return 0;
    entry->kind = HF_KIND_STRATAGEM;
    entry->id = kCustomExtra;
    entry->name = "fixture/custom-eagle";
    entry->folder = customModFolder;
    entry->icon = kCustomIcon;
    return 1;
}

static void RegisterCheckoutIcons(const std::wstring& folder)
{
    CHECK(WideCharToMultiByte(CP_UTF8, 0, folder.c_str(), -1, customModFolder, sizeof customModFolder, nullptr, nullptr));
    const auto spec = folder + L"\\hellforge-data.json", image = folder + L"\\fixture.bmp";
    CHECK(hfjson::WriteAtomically(spec, R"({"patches":[{"resources":[{"name":"fixture/icons/custom","icon":"fixture.bmp","prepare":"auto"}]}]})"));
    BYTE pixels[4 * 4 * 3];
    for (int i = 0; i < 16; ++i)
    {
        const bool white = i >= 8;
        pixels[3 * i] = white ? 238 : 85;
        pixels[3 * i + 1] = white ? 255 : 100;
        pixels[3 * i + 2] = white ? 255 : 220;
    }
    const BITMAPINFOHEADER header = {sizeof header, 4, 4, 1, 24, BI_RGB};
    const BITMAPFILEHEADER bmp = {0x4D42, sizeof bmp + sizeof header + sizeof pixels, 0, 0, sizeof bmp + sizeof header};
    std::string bytes(reinterpret_cast<const char*>(&bmp), sizeof bmp);
    bytes.append(reinterpret_cast<const char*>(&header), sizeof header);
    bytes.append(reinterpret_cast<const char*>(pixels), sizeof pixels);
    CHECK(hfjson::WriteAtomically(image, bytes));
    fixtureApi.content = CustomStratagemContent;
    editorapp::AddModContent();
    CHECK(icons::Find(icons::STRATAGEM, kCustomIcon) && icons::Find(icons::STRATAGEM_WHITE, kCustomIcon));
    CHECK(icons::AddStratagem(kHellbombIcon, image, true));
    CHECK(icons::AddImage(icons::WEAPON, kEquipmentIcon, image));
    CHECK(icons::AddStratagem(kStratagemIcon, image, true));
    CHECK(DeleteFileW(spec.c_str()) && DeleteFileW(image.c_str()));
}

extern "C" int SmrInit(const HfApi*, HfMod*) { return 0; }
static std::string appliedConfig;
extern "C" void SmrLockConfigRead(void) {}
extern "C" void SmrUnlockConfigRead(void) {}
extern "C" void SmrRequestConfigApply(HfMod*, const char* name) { appliedConfig = name; }
static constexpr SmrPriceChoice kPriceChoices[] = {
    {"SG-8F Punisher fire of liberty", "SG-8F Punisher fire of liberty", SMR_PRICE_PRIMARY},
    {"P-41 Ombudsman", "P-41 Ombudsman", SMR_PRICE_SECONDARY},
    {"G-11 Caltrops", "G-11 Caltrops", SMR_PRICE_THROWABLE},
    {"fixture:custom-strike", "Custom Strike", SMR_PRICE_STRATAGEM},
};
static std::vector<SmrPriceChoice> priceChoices;
extern "C" int SmrPriceChoiceAt(size_t i, SmrPriceChoice* out)
{
    if (i >= priceChoices.size()) return 0;
    *out = priceChoices[i];
    return 1;
}
static bool sharingEnabled;
extern "C" void SmrSetHostConfigSharing(int enabled) { sharingEnabled = enabled != 0; }
extern "C" int SmrUsingHostConfig(void) { return 0; }
extern "C" SmrConfigApplyState SmrConfigApplyStatus(const char*, char* result, size_t size)
{
    snprintf(result, size, "%s", appliedConfig.empty() ? "" : "Saved and applied on the ship.");
    return appliedConfig.empty() ? SMR_CONFIG_UNCHANGED : SMR_CONFIG_APPLIED;
}
extern "C" void SmrFinishCheckout(int ready)
{
    if (ready) CHECK(!modalShown);
    else { upgrade.selected = SMR_UPGRADE_NONE; upgrade.extra = 0; }
    checkoutComplete = false;
    automaticReady = ready != 0;
}
extern "C" int SmrTakeCheckoutRequest() { bool value = requested; requested = false; return value; }
extern "C" SmrDestroyerStatus SmrDestroyer(HfMod*)
{
    SmrDestroyerStatus status = upgrade;
    if (const char* name = SmrExtraName(status.extra))
        std::snprintf(status.extra_name, sizeof status.extra_name, "%s", name);
    return status;
}
static SmrEquipmentStatus equipment = {{}, 0, {}, 1};
extern "C" SmrEquipmentStatus SmrEquipment(void) { return equipment; }
extern "C" int SmrSelectEquipment(HfMod*, const SmrEquipmentGroup* group, unsigned choice)
{
    for (size_t i = 0; i < equipment.count; ++i)
        if (equipment.tiers[i].group == group) { equipment.tiers[i].selected = choice; return 1; }
    return 0;
}
static SmrHelldiverStatus helldiver = {{5000, 40, 20, 3, 50}, {1, 1, 1}};
static const SmrHelldiverTuning helldiverTuning[SMR_PERK_COUNT] = {
    {},
    {{0, 15}, -50, 50},
    {{0, 15}, 50, -50},
    {{0, 15}, 33, 33, -50, -10},
    {{0, 0, 10}, -10, -10, 0, 25},
    {{0, 0, 10}, 0, 0, 0, 0, 10, -25},
    {{0, 0, 10}, 0, 0, 0, 0, -10, 25},
    {{0, 0, 0, 5}, 0, 0, 0, -10, 0, 0, 0, 20, 30},
    {{0, 0, 0, 5}, 0, 0, 0, -10, 0, 0, -10, 0, 0, 2.5},
    {{0, 0, 0, 5}, 0, 0, 0, 33, -5, -5, -5, 0, 0, 0, 2, 1},
};
static bool helldiverConfigAvailable = true;
extern "C" SmrHelldiverStatus SmrHelldiver(HfMod*) { return helldiver; }
static SmrAutoStimView autoStimView;
extern "C" SmrAutoStimView SmrGetAutoStimView(void) { return autoStimView; }
extern "C" int SmrSelectHelldiver(HfMod*, SmrHelldiverTier tier, SmrHelldiverPerk perk)
{
    helldiver.selected[tier] = perk;
    return 1;
}
extern "C" const SmrHelldiverTuning* SmrGetHelldiverTuning(SmrHelldiverPerk perk)
{
    return helldiverConfigAvailable && perk > SMR_PERK_NONE && perk < SMR_PERK_COUNT ? &helldiverTuning[perk] : nullptr;
}
extern "C" const SmrUpgradeTuning* SmrGetUpgradeTuning(SmrUpgrade choice)
{
    return choice > SMR_UPGRADE_NONE && choice < SMR_UPGRADE_COUNT ? &tuning[choice] : nullptr;
}
extern "C" int SmrSelectUpgrade(HfMod*, SmrUpgrade selected, uint32_t extra)
{
    upgrade.selected = selected;
    upgrade.extra = extra;
    return 1;
}
extern "C" const char* SmrExtraName(uint32_t type)
{
    if (type == HF_STRATAGEM_ORBITAL_GATLING_BARRAGE) return "Orbital Gatling Barrage";
    if (type == HF_STRATAGEM_ORBITAL_RAILCANNON_STRIKE) return "Orbital Railcannon Strike";
    for (const auto& choice : extraChoices)
        if (choice.type == type) return choice.name;
    return nullptr;
}
static SmrStratagemStatus stratagems;
extern "C" SmrStratagemStatus SmrStratagems(void) { return stratagems; }
extern "C" int SmrSelectStratagem(HfMod*, uint32_t type, SmrHelldiverTier tier, SmrStratagemEffect effect)
{
    for (size_t i = 0; i < stratagems.count; ++i)
        if (stratagems.rows[i].type == type)
        {
            stratagems.rows[i].selected[tier] = effect;
            return 1;
        }
    return 0;
}
extern "C" size_t SmrExtraChoices(SmrExtraChoice* choices, size_t capacity)
{
    size_t count = capacity < IM_ARRAYSIZE(extraChoices) ? capacity : IM_ARRAYSIZE(extraChoices);
    memcpy(choices, extraChoices, count * sizeof choices[0]);
    return count;
}
extern "C" int SmrBalance(unsigned* balance) { *balance = upgrade.balance[REQUISITION_SLIPS]; return 1; }
extern "C" int SmrLoadoutOpen(HfMod*) { return pickerOpen && fixtureState == HF_STATE_SHIP; }
extern "C" int SmrQuoteLoadout(HfMod*, SmrLoadoutQuote* out) { *out = loadoutQuote; return quoteValid; }
static SmrKillNotice killNotice;
static SmrKillSummary killSummary;
static ULONGLONG fixtureNow = 1000;
static ULONGLONG WINAPI FixtureClock() { return fixtureNow; }
static void RecordKill(unsigned base, unsigned before, unsigned after)
{
    killNotice = {killNotice.sequence + 1, base, before, after, fixtureNow};
}
static std::vector<uint32_t> playedKillBlips;
static HfTickCallback audioTick;
static bool wwiseAccepts = true;
static constexpr uint64_t kFixtureMenuObject = 0x10000002A;
static uint64_t FixtureMenuObject(void* world)
{
    CHECK(world == reinterpret_cast<void*>(0x30000));
    return kFixtureMenuObject;
}
static uint32_t CaptureKillBlip(uint32_t event, uint64_t object, uint32_t flags, void* callback, void* cookie,
    uint32_t externalCount, void* external, uint32_t playing)
{
    CHECK(object == kFixtureMenuObject && fixtureState == HF_STATE_MISSION && !flags);
    CHECK(!callback && !cookie && !externalCount && !external && !playing);
    playedKillBlips.push_back(event);
    return wwiseAccepts ? static_cast<uint32_t>(playedKillBlips.size()) : 0;
}
static void InitAudioFixture()
{
    fixtureApi.size = sizeof fixtureApi;
    fixtureApi.build_id = []() { return "25480438"; };
    fixtureApi.module_base = [](const char* name, size_t* size) -> uintptr_t
    {
        CHECK(!strcmp(name, "game.dll"));
        *size = 0x4000000;
        return 0x10000000;
    };
    fixtureApi.code_matches = [](uintptr_t, const char*) -> int { return 1; };
    fixtureApi.read = [](uintptr_t address, void* out, size_t size) -> int
    {
        switch (address)
        {
            case 0x13326318: { const uintptr_t p = 0x10000; CHECK(size == sizeof p); memcpy(out, &p, size); break; }
            case 0x13326340: { const uintptr_t p = 0x20000; CHECK(size == sizeof p); memcpy(out, &p, size); break; }
            case 0x210F8: { const uintptr_t p = 0x30000; CHECK(size == sizeof p); memcpy(out, &p, size); break; }
            case 0x10288: { const auto p = FixtureMenuObject; CHECK(size == sizeof p); memcpy(out, &p, size); break; }
            default: CHECK(false);
        }
        return 0;
    };
    fixtureApi.on_game_thread = [](HfMod*, HfTickCallback callback, void*) -> int { audioTick = callback; return 1; };
    CHECK(editorapp::InitKillAudio(&fixtureApi, &fixtureMod, CaptureKillBlip) && audioTick);
}
extern "C" void SmrLastKill(SmrKillNotice* out) { *out = killNotice; }
extern "C" void SmrLastKillSummary(SmrKillSummary* out) { *out = killSummary; }
extern "C" SmrCheckoutAction SmrCheckout(unsigned* total, unsigned upgrade_price[CURRENCY_COUNT], int* pending)
{
    *total = due;
    memcpy(upgrade_price, tuning[upgrade.selected].price, sizeof tuning[0].price);
    *pending = transactionPending || checkoutComplete;
    if (*pending || SmrRequisitionDue(due, upgrade_price) > upgrade.balance[REQUISITION_SLIPS])
        return SMR_CHECKOUT_BLOCKED;
    for (size_t i = COMMON_SAMPLES; i < CURRENCY_COUNT; ++i)
        if (upgrade_price[i] > upgrade.balance[i]) return SMR_CHECKOUT_BLOCKED;
    return due || upgrade.selected ? SMR_CHECKOUT_PURCHASE : SMR_CHECKOUT_CONTINUE;
}
extern "C" int SmrCheckoutComplete() { return checkoutComplete; }
extern "C" int SmrConfirmCheckout(HfMod*, SmrCheckoutAction action)
{
    CHECK(modalShown && action != SMR_CHECKOUT_BLOCKED);
    unsigned total, price[CURRENCY_COUNT];
    int pending;
    CHECK(action == SmrCheckout(&total, price, &pending));
    if (action == SMR_CHECKOUT_CONTINUE)
    {
        ++continueCalls;
        checkoutComplete = true;
    }
    else
    {
        ++purchaseCalls;
        transactionPending = 1;
    }
    return 1;
}
extern "C" void SmrMessage(char* text, size_t size)
{
    snprintf(text, size, "Checkout fixture");
}
static size_t invoiceAccessRows;
extern "C" int SmrShopItem(size_t i, SmrItem* item)
{
    if (!due || i >= 2 + invoiceAccessRows) return 0;
    if (i >= 2)
        *item = {"A restricted item with a long custom name that wraps within the invoice description column",
            1250, 1, 0, 1};
    else
        *item = {i ? "MS-11 Solo Silo" : "R-36 Eruptor", i ? 2000u : 750u, 0, 0, 1};
    return 1;
}
extern "C" int SmrCurrencyItem(size_t i, SmrCurrency* item)
{
    const char* names[] = {"Requisition slips", "Common samples", "Rare samples", "Super samples", "Forge Credits"};
    const unsigned points[] = {1, 50, 100, 200, 750};
    if (i >= 5) return 0;
    *item = {names[i], points[i], exchangeAmounts[i], exchangeCaps[i], exchangeReady, exchangePending};
    return 1;
}
extern "C" int SmrExchangeQuote(size_t from, size_t to, unsigned batches, unsigned* debit, unsigned* credit)
{
    *debit = 0;
    *credit = 0;
    if (from == to || !batches || batches > UINT32_MAX / 50) return 0;
    *debit = 50 * batches;
    *credit = batches;
    return 1;
}
extern "C" int SmrExchange(HfMod*, size_t from, size_t to, unsigned batches)
{
    exchangeFrom = from;
    exchangeTo = to;
    exchangeBatches = batches;
    exchangeCalls++;
    return 1;
}

static void BeginFrontendFrame()
{
    ui::BuildFonts(editorapp::PixelScale(1280, 720));
    ImGui::NewFrame();
}

static void Draw(float dt = 1.0f / 60)
{
    ImGui::GetIO().DeltaTime = dt;
    BeginFrontendFrame();
    editorapp::Modal(nullptr, 1280, 720, dt);
    ImGui::Render();
}

static void CheckCostPanel(const char* total, bool breakdown, float width = 1280, float height = 720)
{
    CHECK(editorapp::NoticeShown());
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    ImGui::GetIO().DisplaySize = ImVec2(width, height);
    for (int i = 0; i < 2; ++i)
    {
        ImGui::NewFrame();
        ImGui::LogToBuffer();
        editorapp::Overlay(nullptr, width, height);
        const char* text = GImGui->LogBuffer.c_str();
        CHECK(strstr(text, total));
        CHECK((strstr(text, "R-36 Eruptor - Access ready") != nullptr) == breakdown);
        CHECK((strstr(text, "MS-11 Solo Silo - 2000 Req") != nullptr) == breakdown);
        CHECK((strstr(text, "Available: 1000 Req") != nullptr) == (quoteValid && loadoutQuote.balance_ready));
        CHECK((strstr(text, "Not enough requisition") != nullptr) == breakdown);
        CHECK((strstr(text, "Requisition balance unavailable") != nullptr) == (quoteValid && !loadoutQuote.balance_ready));
        CHECK(!strstr(text, "Hide priced items") && !strstr(text, "Show priced items"));
        ImGui::LogFinish();
        ImGui::Render();
    }
    ImGuiWindow* panel = ImGui::FindWindowByName("Loadout cost");
    CHECK(panel && (panel->Flags & ImGuiWindowFlags_NoInputs) == ImGuiWindowFlags_NoInputs &&
        ImGui::GetDrawData()->TotalVtxCount > 0);
    /* The default spot, independent of the display size. */
    CHECK(panel->Pos.x == 577 && panel->Pos.y == 88);
    CHECK(!modalShown && !transactionPending && !upgrade.selected && !automaticReady);
    ImGui::GetIO().DisplaySize = display;
}

static void CheckCustomCostPosition()
{
    ImGuiWindow* panel = ImGui::FindWindowByName("Loadout cost");
    CHECK(panel);
    auto& position = editorapp::panelPositions[editorapp::PositionIndex(editorapp::PositionPanel::LoadoutCost)];
    position.position = ImVec2(180, 90);
    position.hasPosition = true;
    editorapp::SavePanelPositions();
    position = {};
    editorapp::panelPositionsLoaded = false;
    for (int i = 0; i < 2; ++i)
    {
        ImGui::NewFrame();
        editorapp::Overlay(nullptr, 1280, 720);
        ImGui::Render();
        CHECK(panel->Pos.x == 180 && panel->Pos.y == 90 && (panel->Flags & ImGuiWindowFlags_NoInputs));
    }
}

static std::string DrawKillCard()
{
    ImGui::NewFrame();
    ImGui::LogToBuffer();
    editorapp::Overlay(nullptr, 1280, 720);
    std::string text = GImGui->LogBuffer.c_str();
    ImGui::LogFinish();
    ImGui::Render();
    return text;
}

static void CheckKillBlips()
{
    const auto event = hf_wwise_id("ui_generic_select");
    InitAudioFixture();
    editorapp::killClock = FixtureClock;
    fixtureState = HF_STATE_MISSION;
    RecordKill(10000, 10000, 11000);
    editorapp::Tick();
    fixtureNow += 2999;
    editorapp::Tick();
    DrawKillCard();
    audioTick(&fixtureMod, 0, nullptr);
    CHECK(playedKillBlips.empty());
    ++fixtureNow;
    editorapp::Tick();
    DrawKillCard();
    CHECK(playedKillBlips.empty());
    for (int i = 0; i < 80; ++i)
    {
        fixtureNow += 10;
        DrawKillCard();
        if (i == 0) CHECK(playedKillBlips.empty());
        audioTick(&fixtureMod, 0, nullptr);
        CHECK(playedKillBlips == std::vector<uint32_t>(std::min(7, 1 + i / 10), event));
    }

    RecordKill(10000, 11000, 11000);
    editorapp::Tick();
    fixtureNow += 7700;
    editorapp::Tick();
    CHECK(editorapp::KillCardShowing(fixtureNow));
    fixtureNow += 250;
    DrawKillCard();
    audioTick(&fixtureMod, 0, nullptr);
    CHECK(playedKillBlips.size() == 7);

    killSummary = {1, 1, 1, 1000, 1000, 1, 1000, 0, 1000, SMR_KILL_OUTCOME_NORMAL};
    fixtureState = HF_STATE_SHIP;
    editorapp::Tick();
    fixtureNow += 3250;
    editorapp::Tick();
    CHECK(editorapp::KillSummaryShowing(fixtureNow));
    DrawKillCard();
    audioTick(&fixtureMod, 0, nullptr);
    CHECK(playedKillBlips.size() == 7);

    fixtureState = HF_STATE_MISSION;
    RecordKill(10000, 10000, 11000);
    editorapp::Tick();
    fixtureNow += 3000;
    editorapp::Tick();
    fixtureNow += 10;
    wwiseAccepts = false;
    DrawKillCard();
    audioTick(&fixtureMod, 0, nullptr);
    CHECK(fixtureLog.find("ui_generic_select: Wwise returned no playing ID") != std::string::npos);
    wwiseAccepts = true;
    fixtureNow += 100;
    DrawKillCard();
    audioTick(&fixtureMod, 0, nullptr);
    CHECK(playedKillBlips == std::vector<uint32_t>(9, event));
}

static void CheckKillCard()
{
    editorapp::killClock = FixtureClock;
    fixtureState = HF_STATE_MISSION;
    editorapp::Tick();
    CHECK(!editorapp::NoticeShown());
    RecordKill(10000, 10000, 10300);
    editorapp::Tick();
    CHECK(!editorapp::NoticeShown() && DrawKillCard().find("Kill reward") == std::string::npos);
    fixtureNow += 2000;
    RecordKill(10000, 10300, 10500);
    fixtureNow += 700;
    editorapp::Tick();
    fixtureNow += 2299;
    editorapp::Tick();
    CHECK(!editorapp::NoticeShown());
    ++fixtureNow;
    editorapp::Tick();
    CHECK(editorapp::NoticeShown() && editorapp::KillCardAlpha(fixtureNow) == 0 &&
        editorapp::KillCardAmount(fixtureNow) == 0);
    std::string text = DrawKillCard();
    CHECK(text.find("Kill reward") != std::string::npos && text.find("0") != std::string::npos &&
        text.find("10000") == std::string::npos && text.find("Req") == std::string::npos);
    ImGuiWindow* card = ImGui::FindWindowByName("Kill reward");
    /* The default spot (1221, 27), moved left so the whole card fits the 1280-wide screen. */
    CHECK(card && (card->Flags & ImGuiWindowFlags_NoInputs) && card->Pos.x == 1060 && card->Pos.y == 27);
    fixtureNow += 350;
    const double halfway = editorapp::KillCardAmount(fixtureNow);
    CHECK(halfway > 0 && halfway < 500 && editorapp::KillCardAlpha(fixtureNow) == 1);
    DrawKillCard();
    float titleLeft = FLT_MAX, titleRight = -FLT_MAX;
    for (const ImDrawVert& vertex : card->DrawList->VtxBuffer)
        if (vertex.col == editorapp::kAccentText)
        {
            titleLeft = std::min(titleLeft, vertex.pos.x);
            titleRight = std::max(titleRight, vertex.pos.x);
        }
    CHECK(titleLeft < titleRight &&
        std::abs((titleLeft + titleRight) / 2 - (card->Pos.x + card->Size.x / 2)) <= 2);

    RecordKill(20000, 20500, 20800);
    editorapp::Tick();
    CHECK(editorapp::KillCardAmount(fixtureNow) == halfway && editorapp::KillCardAlpha(fixtureNow) == 1);
    fixtureNow += 350;
    text = DrawKillCard();
    CHECK(text.find("500") != std::string::npos && text.find("800") == std::string::npos &&
        text.find("20000") == std::string::npos && text.find("Req") == std::string::npos);
    fixtureNow += 4300;
    CHECK(editorapp::NoticeShown() && editorapp::KillCardAlpha(fixtureNow) == 1);
    fixtureNow += 250;
    RecordKill(21000, 21800, 21900);
    CHECK(editorapp::KillCardAlpha(fixtureNow) == 0.5f);
    fixtureNow += 250;
    CHECK(!editorapp::NoticeShown() && DrawKillCard().find("Kill reward") == std::string::npos);
    fixtureNow += 100;
    editorapp::Tick();
    fixtureNow += 2899;
    editorapp::Tick();
    CHECK(!editorapp::NoticeShown());
    ++fixtureNow;
    editorapp::Tick();
    CHECK(editorapp::NoticeShown() && editorapp::KillCardAmount(fixtureNow) == 500);
    fixtureNow += 700;
    CHECK(editorapp::KillCardAmount(fixtureNow) == 900 && DrawKillCard().find("900") != std::string::npos);
    fixtureNow += 4800;
    CHECK(!editorapp::NoticeShown());

    RecordKill(49900, 49950, 50000);
    editorapp::Tick();
    fixtureNow += 3000;
    editorapp::Tick();
    CHECK(editorapp::KillCardAmount(fixtureNow) == 50);
    fixtureNow += 700;
    CHECK(editorapp::KillCardAmount(fixtureNow) == 100 && DrawKillCard().find("100") != std::string::npos);
    fixtureNow += 4800;
    CHECK(!editorapp::NoticeShown());
    fixtureState = HF_STATE_SHIP;
}

static void CheckKillSummary()
{
    fixtureState = HF_STATE_MISSION;
    RecordKill(10000, 10000, 10327);
    editorapp::Tick();
    fixtureNow += 3000;
    editorapp::Tick();
    CHECK(editorapp::NoticeShown());
    RecordKill(10000, 10327, 10500);
    editorapp::Tick();
    killSummary = {1, 3, 2, 2, 601, 501, 301, 26, 327, SMR_KILL_OUTCOME_NORMAL};
    editorapp::Tick();
    fixtureState = HF_STATE_PREPARE_MISSION;
    editorapp::Tick();
    CHECK(!editorapp::NoticeShown());
    fixtureNow += 9000;
    editorapp::Tick();
    CHECK(!editorapp::NoticeShown());
    fixtureState = HF_STATE_SHIP;
    editorapp::Tick();
    CHECK(!editorapp::NoticeShown());
    fixtureNow += 2999;
    editorapp::Tick();
    CHECK(!editorapp::NoticeShown());
    ++fixtureNow;
    editorapp::Tick();
    const ULONGLONG shownAt = fixtureNow;
    CHECK(editorapp::KillSummaryShowing(fixtureNow) && editorapp::KillCardAlpha(fixtureNow) == 0);
    fixtureNow += 250;
    editorapp::Tick();
    CHECK(editorapp::KillCardAlpha(fixtureNow) == 1 && editorapp::KillCardAmount(fixtureNow) == 327);
    pickerOpen = true;
    editorapp::Tick();
    const std::string text = DrawKillCard();
    CHECK(text.find("Mission kill rewards") != std::string::npos &&
        text.find("327") != std::string::npos &&
        text.find("Team kills: 3 (601 Req)") != std::string::npos &&
        text.find("Your kills: 2 (501 Req)") != std::string::npos &&
        text.find("Your share (2 players): 301 Req") != std::string::npos &&
        text.find("Contribution bonus: 26 Req") != std::string::npos &&
        text.find("Earned reward before the wallet cap.") != std::string::npos &&
        text.find("abandoned") == std::string::npos &&
        text.find("Loadout cost") == std::string::npos);
    pickerOpen = false;
    editorapp::Tick();
    fixtureNow = shownAt + 10000;
    editorapp::Tick();
    CHECK(editorapp::NoticeShown() && editorapp::KillCardAlpha(fixtureNow) == 1);
    fixtureNow += 250;
    CHECK(editorapp::KillCardAlpha(fixtureNow) == 0.5f);
    fixtureNow += 250;
    editorapp::Tick();
    CHECK(!editorapp::NoticeShown());
    fixtureNow += 10000;
    editorapp::Tick();
    CHECK(!editorapp::NoticeShown());

    fixtureState = HF_STATE_MISSION;
    editorapp::Tick();
    CHECK(!editorapp::NoticeShown());
    killSummary = {2, 0, 0, 1, 0, 0, 0, 0};
    editorapp::Tick();
    fixtureState = HF_STATE_SHIP;
    editorapp::Tick();
    fixtureNow += 3000;
    editorapp::Tick();
    CHECK(editorapp::KillSummaryShowing(fixtureNow) && editorapp::KillCardAmount(fixtureNow) == 0);
    fixtureNow += 250;
    editorapp::Tick();
    CHECK(DrawKillCard().find("Your share (1 player): 0 Req") != std::string::npos);
    fixtureState = HF_STATE_PREPARE_MISSION;
    editorapp::Tick();
    CHECK(!editorapp::NoticeShown());
    fixtureState = HF_STATE_SHIP;
    editorapp::Tick();
    fixtureNow += 5000;
    editorapp::Tick();
    CHECK(!editorapp::NoticeShown());

    /* Settlement can arrive after the ship transition; its delay still starts on returning to the ship. */
    killSummary = {3, 1, 1, 1, 500, 500, 500, 0, 100, SMR_KILL_OUTCOME_ABANDONED};
    editorapp::Tick();
    CHECK(editorapp::KillSummaryShowing(fixtureNow) && editorapp::KillCardAmount(fixtureNow) == 100);
    fixtureNow += 250;
    CHECK(DrawKillCard().find("Mission abandoned: 20% paid") != std::string::npos);
    killSummary = {4, 1, 1, 1, 500, 500, 500, 0, 100, SMR_KILL_OUTCOME_FAILED};
    editorapp::Tick();
    fixtureNow += 250;
    CHECK(editorapp::KillCardAmount(fixtureNow) == 100 &&
        DrawKillCard().find("Mission failed: 20% paid") != std::string::npos);
    fixtureState = HF_STATE_MISSION;
    editorapp::Tick();
    killSummary = {5, 1, 1, 1, 100, 100, 100, 0, 100, SMR_KILL_OUTCOME_NORMAL};
    editorapp::Tick();
    fixtureState = HF_STATE_SHIP;
    editorapp::Tick();
    fixtureNow += 2999;
    editorapp::Tick();
    CHECK(!editorapp::NoticeShown());
    fixtureState = HF_STATE_MISSION;
    editorapp::Tick();
    fixtureState = HF_STATE_SHIP;
    editorapp::Tick();
    fixtureNow += 5000;
    editorapp::Tick();
    CHECK(!editorapp::NoticeShown());
}

static void DrawLayout()
{
    BeginFrontendFrame();
    const ImVec2 size = ImGui::GetIO().DisplaySize;
    editorapp::Modal(nullptr, size.x, size.y, 1.0f / 60);
    ImGui::Render();
}

static void ActivateSettingsId(ImGuiWindow* window, ImGuiID id)
{
    CHECK(window);
    BeginFrontendFrame();
    GImGui->NavWindow = window;
    GImGui->NavId = GImGui->NavActivateId = GImGui->NavActivateDownId = GImGui->NavActivatePressedId = id;
    GImGui->NavActivateFlags = ImGuiActivateFlags_PreferInput;
    GImGui->NavInputSource = ImGuiInputSource_Keyboard;
    const ImVec2 size = ImGui::GetIO().DisplaySize;
    editorapp::Modal(nullptr, size.x, size.y, 1.0f / 60);
    ImGui::Render();
}

static void ActivateLayoutItem(ImGuiWindow* window, const char* label)
{
    CHECK(window);
    ActivateSettingsId(window, window->GetID(label));
}

static void OpenMenuPage(const char* label)
{
    CHECK(editorapp::menuScreen == editorapp::MenuScreen::Closed);
    editorapp::Opened();
    CHECK(editorapp::menuScreen == editorapp::MenuScreen::Home);
    DrawLayout();
    ActivateLayoutItem(ImGui::FindWindowByName("Spend My Resources - Main Menu"), label);
}

static void ToggleSettingsFixture()
{
    using namespace editorapp;
    if (menuScreen == MenuScreen::Closed)
        OpenMenuPage("Settings");
    else if (menuScreen == MenuScreen::Layout)
        BackMenu();
    else
        Closed();
    Tick();
}

static ImGuiWindow* SettingsPane(ImGuiWindow* window, const char* name)
{
    CHECK(window);
    const ImGuiID childId = window->GetID(name);
    for (auto* candidate : GImGui->Windows)
        if (candidate->Active && candidate->ParentWindow == window && candidate->ChildId == childId)
            return candidate;
    CHECK(false && "Missing settings pane.");
    return nullptr;
}

static ImGuiWindow* SettingsContent(ImGuiWindow* window) { return SettingsPane(window, "Settings content"); }

static ImGuiID SettingsTabId(ImGuiWindow* window, const char* tab)
{
    return SettingsContent(window)->GetID(tab);
}

static void SelectSettingsSection(ImGuiWindow* window, const char* section)
{
    auto* navigation = SettingsPane(window, "Settings navigation");
    ActivateSettingsId(navigation, navigation->GetID((std::string("###") + section).c_str()));
}

static std::string DrawSettingsText();

static void CheckSettingsSectionNames()
{
    const struct { const char* file; const char* title; } expected[] = {
        {"display", "Display and layout"},
        {"ui-layout.json", "Shortcuts"},
        {"hosting", "Host sharing"},
        {"destroyer-upgrades.json", "Destroyer Upgrades"},
        {"equipment-upgrades.json", "Equipment Upgrades"},
        {"exchange-rates.json", "Exchange Rates"},
        {"helldiver-upgrades.json", "Helldiver Upgrades"},
        {"kill-rewards.json", "Kill Rewards"},
        {"modded-content.json", "Modded Content"},
        {"prices.json", "Prices"},
        {"stratagem-upgrades.json", "Stratagem Upgrades"},
    };
    const auto text = DrawSettingsText();
    for (const auto& entry : expected)
        CHECK(text.find(entry.title) != std::string::npos);
}

static ImGuiWindow* SettingsChild(ImGuiWindow* window, ImGuiID tab, const char* name)
{
    const ImGuiID childId = ImHashStr(name, 0, tab);
    for (auto* candidate : GImGui->Windows)
        if (candidate->Active && candidate->ParentWindow == SettingsContent(window) && candidate->ChildId == childId)
            return candidate;
    CHECK(false && "Missing settings child for this tab.");
    return nullptr;
}

static std::string DrawSettingsText()
{
    BeginFrontendFrame();
    ImGui::LogToBuffer(0);
    const ImVec2 size = ImGui::GetIO().DisplaySize;
    editorapp::Modal(nullptr, size.x, size.y, 1.0f / 60);
    const std::string text = GImGui->LogBuffer.c_str();
    ImGui::LogFinish();
    ImGui::Render();
    return text;
}

static void AdjustPanels()
{
    CHECK(editorapp::menuScreen == editorapp::MenuScreen::Config && modalShown);
    DrawLayout();
    auto* window = ImGui::FindWindowByName("Spend My Resources - Settings");
    SelectSettingsSection(window, "display");
    ActivateLayoutItem(SettingsContent(window), "Adjust panel positions");
    CHECK(editorapp::menuScreen == editorapp::MenuScreen::Layout && modalShown);
}

static void PressEscape()
{
    auto& io = ImGui::GetIO();
    const bool routed = editorinput::RouteMessage(WM_KEYDOWN, VK_ESCAPE, 0, modalShown).toOverlay;
    if (routed)
        io.AddKeyEvent(ImGuiKey_Escape, true);
    DrawLayout();
    const auto release = editorinput::RouteMessage(WM_KEYUP, VK_ESCAPE, 0, modalShown);
    CHECK(release.blockGame == modalShown);
    if (routed) io.AddKeyEvent(ImGuiKey_Escape, false);
    DrawLayout();
}

static void PressSettingsEscape()
{
    const auto previous = editorapp::menuScreen;
    PressEscape();
    if (previous == editorapp::MenuScreen::Config)
    {
        if (editorapp::ConfigExitPending())
        {
            DrawLayout();
            ActivateLayoutItem(ImGui::FindWindowByName("Discard unsaved changes?"), "Discard changes");
        }
        CHECK(editorapp::menuScreen == editorapp::MenuScreen::Home);
        PressEscape();
    }
}

static void ClickField(ImVec2 point, ImGuiID field, void (*draw)())
{
    ImGui::ClearActiveID();
    auto& io = ImGui::GetIO();
    io.AddMousePosEvent(point.x, point.y);
    draw();
    io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
    draw();
    CHECK(ImGui::GetActiveID() == field);
    io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    draw();
    draw();
    CHECK(ImGui::GetActiveID() == field);
}

static void ActivateScrolledInput(ImGuiWindow* window, ImGuiID id)
{
    const float step = std::max(1.0f, window->InnerRect.GetHeight() * 0.5f);
    for (float scroll = 0;; scroll += step)
    {
        const float target = std::min(scroll, window->ScrollMax.y);
        ImGui::SetScrollY(window, target);
        DrawLayout();
        ActivateSettingsId(window, id);
        if (ImGui::GetActiveID() == id) return;
        if (target >= window->ScrollMax.y) break;
    }
    CHECK(false && "Could not reach settings input.");
}

static void CheckDefaultUiSettings()
{
    using namespace editorapp;
    CHECK(hf_overlay_hotkey == VK_F2);
    CHECK(UiScale() == 1.2f && strcmp(kUiFonts[UiFontIndex()].label, "Verdana") == 0);
    const ImFont* font = ImGui::GetIO().FontDefault;
    CHECK(font && font->FontSize == 23.0f);
    if (UiFontAvailable(UiFontIndex())) CHECK(strcmp(font->GetDebugName(), "Verdana") == 0);

    const ImVec2 expected[] = {{479, 189}, {577, 88}, {1221, 27}, {936, 933}};
    static_assert(IM_ARRAYSIZE(expected) == kPanelCount);
    for (size_t i = 0; i < kPanelCount; ++i)
    {
        ImVec2 position, pivot;
        PanelPlace(static_cast<PositionPanel>(i), 1920, 1080, &position, &pivot);
        CHECK(position.x == expected[i].x && position.y == expected[i].y);
    }
}

static void CheckShortcuts()
{
    using namespace editorapp;
    CHECK(hf_overlay_hotkey == VK_F2);
    CHECK(SetShortcut(VK_F4) && hf_overlay_hotkey == VK_F4);
    CHECK(!SetShortcut(VK_F10));
    panelPositionsLoaded = false;
    hf_overlay_hotkey = VK_F2;
    LoadPanelPositions();
    CHECK(hf_overlay_hotkey == VK_F4 && strcmp(hf_overlay_key_label, "F4") == 0);
    ToggleSettingsFixture();
    CHECK(menuScreen == MenuScreen::Config);
    DrawLayout();
    ImGuiWindow* settings = ImGui::FindWindowByName("Spend My Resources - Settings");
    CheckSettingsSectionNames();
    const ImGuiID layoutTab = SettingsTabId(settings, "ui-layout.json");
    SelectSettingsSection(settings, "ui-layout.json");
    ActivateSettingsId(SettingsContent(settings), ImHashStr("Menu key", 0, layoutTab));
    ActivateLayoutItem(ImGui::FindWindowByName("##Combo_00"), "F6");
    CHECK(hf_overlay_hotkey == VK_F6);
    ToggleSettingsFixture();
    CHECK(menuScreen == MenuScreen::Closed);
    hf_overlay_hotkey = VK_F2;
    panelPositionsLoaded = false;
    LoadPanelPositions();
    CHECK(hf_overlay_hotkey == VK_F6);

    const std::wstring path = panelPositionsPath;
    panelPositionsPath.clear();
    CHECK(!SetShortcut(VK_F4) && hf_overlay_hotkey == VK_F6);
    panelPositionsPath = path;
    CHECK(hfjson::WriteAtomically(path, "{\"version\":1,\"exchange_key\":\"F4\",\"layout_key\":\"F4\"}"));
    panelPositionsLoaded = false;
    LoadPanelPositions();
    CHECK(hf_overlay_hotkey == VK_F4);
    CHECK(hfjson::WriteAtomically(path, "{\"version\":1,\"exchange_key\":\"F10\",\"layout_key\":42}"));
    panelPositionsLoaded = false;
    LoadPanelPositions();
    CHECK(hf_overlay_hotkey == VK_F2);
    CHECK(hfjson::WriteAtomically(path, "{\"version\":1,\"checkout\":{\"x\":20,\"y\":30}}"));
    panelPositionsLoaded = false;
    LoadPanelPositions();
    CHECK(hf_overlay_hotkey == VK_F2);
    CHECK(panelPositions[PositionIndex(PositionPanel::Checkout)].position.x == 20);
    panelPositions[PositionIndex(PositionPanel::Checkout)] = {};
    CHECK(DeleteFileW(path.c_str()));
    panelPositionsLoaded = false;
}

static void CheckConfigSearch()
{
    ToggleSettingsFixture();
    DrawLayout();
    DrawLayout();
    auto* window = ImGui::FindWindowByName("Spend My Resources - Settings");
    const ImGuiID destroyer = SettingsTabId(window, "destroyer-upgrades.json");
    SelectSettingsSection(window, "destroyer-upgrades.json");
    DrawLayout();
    auto* fields = SettingsChild(window, destroyer, "Settings fields");
    const ImGuiID eagle = ImHashStr("section", 0, fields->GetID("eagle"));
    const ImGuiID search = ImHashStr("##settings-search", 0, destroyer);
    const ImGuiID clear = ImHashStr("Clear##settings-search", 0, destroyer);
    const auto typeSearch = [&](const char* query) {
        ActivateSettingsId(SettingsContent(window), search);
        CHECK(ImGui::GetActiveID() == search);
        ImGui::GetIO().AddInputCharactersUTF8(query);
        return DrawSettingsText();
    };
    auto text = typeSearch(" ReARM SeConds ");
    CHECK(text.find("Rearm seconds") != std::string::npos && text.find("Cooldown seconds") == std::string::npos);
    CHECK(text.find("Unsaved changes") == std::string::npos);

    SelectSettingsSection(window, "exchange-rates.json");
    CHECK(DrawSettingsText().find("Forge credits") != std::string::npos);
    SelectSettingsSection(window, "destroyer-upgrades.json");
    CHECK(DrawSettingsText().find("Rearm seconds") != std::string::npos);

    ActivateSettingsId(SettingsContent(window), clear);
    text = DrawSettingsText();
    CHECK(text.find("Orbital") != std::string::npos && text.find("Rearm seconds") == std::string::npos);
    CHECK(fields->StateStorage.GetInt(eagle, 0) == 0);
    text = typeSearch("EAGLE");
    CHECK(text.find("Rearm seconds") != std::string::npos && text.find("Cooldown seconds") != std::string::npos);
    CHECK(text.find("Orbital") == std::string::npos);
    ImGui::GetIO().AddInputCharactersUTF8("zz");
    CHECK(DrawSettingsText().find("No settings match your search.") != std::string::npos);
    PressSettingsEscape();
    CHECK(!modalShown);
}

static void CheckConfigEditing()
{
    using namespace editorapp;
    constexpr const char* name = "destroyer-upgrades.json";
    hfjson::Value config;
    std::string error;
    CHECK(ReadEditableConfig(name, config, error));
    config.At("orbital").At("other_cooldown_percent") = hfjson::Value::MakeNumber(49, true);
    CHECK(SaveEditableConfig(name, config, error));
    ToggleSettingsFixture();
    DrawLayout();
    PressSettingsEscape();
    CHECK(menuScreen == MenuScreen::Closed && !modalShown);
    ToggleSettingsFixture();
    DrawLayout();
    DrawLayout();
    ImGuiWindow* window = ImGui::FindWindowByName("Spend My Resources - Settings");
    const ImGuiID tab = SettingsTabId(window, name);
    SelectSettingsSection(window, name);
    DrawLayout();
    ImGuiWindow* fields = SettingsChild(window, tab, "Settings fields");
    ImGuiWindow* toolbar = SettingsChild(window, tab, "Settings toolbar");
    const ImGuiID section = ImHashStr("section", 0, fields->GetID("orbital"));
    ActivateSettingsId(fields, section);
    const ImGuiID fieldRow = ImHashStr("cooldown_percent", 0, section);
    const ImGuiID field = ImHashStr("##value", 0, fieldRow);
    const ImGuiID reset = ImHashStr("###reset-setting", 0, fieldRow);
    const ImGuiID resetFile = toolbar->GetID("Reset file to defaults");
    const ImGuiID save = toolbar->GetID("Save this file");
    std::string text = DrawSettingsText();
    CHECK(text.find("Other cooldown percent (modified)") != std::string::npos);
    CHECK(text.find("Unsaved changes") == std::string::npos);
    const ImVec2 fieldPos = fields->Pos, fieldSize = fields->Size, toolbarPos = toolbar->Pos;
    CHECK(toolbar->Pos.y + toolbar->Size.y <= fieldPos.y);
    auto* navigation = SettingsPane(window, "Settings navigation");
    const ImVec2 navigationSize = navigation->Size;
    const auto checkLayout = [&] {
        CHECK(fields->Pos.x == fieldPos.x && fields->Pos.y == fieldPos.y &&
            fields->Size.x == fieldSize.x && fields->Size.y == fieldSize.y);
        CHECK(toolbar->Pos.x == toolbarPos.x && toolbar->Pos.y == toolbarPos.y);
        CHECK(navigation->Size.x == navigationSize.x && navigation->Size.y == navigationSize.y);
    };

    ActivateSettingsId(fields, field);
    CHECK(ImGui::GetActiveID() == field);
    const ImVec2 min = fields->NavRectRel[ImGuiNavLayer_Main].Min;
    ClickField(ImVec2(fields->Pos.x + min.x + 30, fields->Pos.y + min.y + 8), field, DrawLayout);
    const auto& io = ImGui::GetIO();
    const double afterRepeat = ImGui::GetTime() + io.KeyRepeatDelay + 2 * io.KeyRepeatRate;
    while (ImGui::GetTime() < afterRepeat) DrawLayout();
    CHECK(ImGui::GetActiveID() == field);
    ImGui::GetIO().AddInputCharactersUTF8("-125.5");
    DrawLayout();
    CHECK(DrawSettingsText().find("Unsaved changes") != std::string::npos);
    checkLayout();
    ActivateSettingsId(toolbar, save);
    CHECK(fixtureLog.find("orbital.cooldown_percent must be a number") != std::string::npos);
    CHECK(DrawSettingsText().find("orbital.cooldown_percent must be a number") != std::string::npos);
    checkLayout();
    SmrUpgradeTuning values[SMR_UPGRADE_COUNT];
    char detail[256];
    CHECK(SmrLoadUpgradeConfig(values, detail, sizeof detail) && values[SMR_UPGRADE_ORBITAL].cooldown_percent == -66);
    ActivateSettingsId(fields, reset);
    text = DrawSettingsText();
    CHECK(text.find("Unsaved changes") == std::string::npos);

    ActivateSettingsId(fields, field);
    ImGui::GetIO().AddInputCharactersUTF8("-62.5");
    DrawLayout();
    AdjustPanels();
    ToggleSettingsFixture();
    DrawLayout();
    SelectSettingsSection(window, name);
    ActivateSettingsId(toolbar, save);
    CHECK(SmrLoadUpgradeConfig(values, detail, sizeof detail) && values[SMR_UPGRADE_ORBITAL].cooldown_percent == -62.5);
    CHECK(values[SMR_UPGRADE_EAGLE].rearm_seconds == 30);
    CHECK(DrawSettingsText().find("Saved and applied on the ship.") != std::string::npos);
    checkLayout();

    PressSettingsEscape();
    CHECK(menuScreen == MenuScreen::Closed && !modalShown);
    ToggleSettingsFixture();
    DrawLayout();
    SelectSettingsSection(window, name);
    text = DrawSettingsText();
    CHECK(text.find("Cooldown percent (modified)") != std::string::npos);
    CHECK(text.find("Unsaved changes") == std::string::npos);
    ActivateSettingsId(fields, reset);
    text = DrawSettingsText();
    CHECK(text.find("Unsaved changes") != std::string::npos);
    CHECK(text.find("Cooldown percent (modified)") == std::string::npos);
    CHECK(SmrLoadUpgradeConfig(values, detail, sizeof detail) && values[SMR_UPGRADE_ORBITAL].cooldown_percent == -62.5);
    ActivateSettingsId(toolbar, save);
    CHECK(SmrLoadUpgradeConfig(values, detail, sizeof detail) && values[SMR_UPGRADE_ORBITAL].cooldown_percent == -66 &&
        values[SMR_UPGRADE_ORBITAL].other_cooldown_percent == 49);

    ActivateSettingsId(toolbar, resetFile);
    text = DrawSettingsText();
    CHECK(text.find("Other cooldown percent (modified)") == std::string::npos);
    CHECK(text.find("Unsaved changes") != std::string::npos);
    PressSettingsEscape();
    CHECK(menuScreen == MenuScreen::Closed && !modalShown);
    CHECK(SmrLoadUpgradeConfig(values, detail, sizeof detail) && values[SMR_UPGRADE_ORBITAL].other_cooldown_percent == 49);

    ToggleSettingsFixture();
    DrawLayout();
    SelectSettingsSection(window, name);
    ActivateSettingsId(toolbar, resetFile);
    appliedConfig.clear();
    ActivateSettingsId(toolbar, save);
    CHECK(appliedConfig == name && SmrLoadUpgradeConfig(values, detail, sizeof detail) &&
        values[SMR_UPGRADE_ORBITAL].other_cooldown_percent == 50);
    PressSettingsEscape();
    CHECK(menuScreen == MenuScreen::Closed && !modalShown);
}

static void CheckSettingsDiscard()
{
    using namespace editorapp;
    constexpr const char* ratesName = "exchange-rates.json";
    constexpr const char* upgradesName = "destroyer-upgrades.json";
    hfjson::Value rates, upgrades, saved;
    std::string error;
    CHECK(ReadEditableConfig(ratesName, rates, error) && ReadEditableConfig(upgradesName, upgrades, error));

    ToggleSettingsFixture();
    DrawLayout();
    auto* window = ImGui::FindWindowByName("Spend My Resources - Settings");
    const ImGuiID ratesPage = SettingsTabId(window, ratesName);
    SelectSettingsSection(window, ratesName);
    DrawLayout();
    auto* ratesFields = SettingsChild(window, ratesPage, "Settings fields");
    const ImGuiID rate = ImHashStr("##value", 0, ratesFields->GetID("common_samples"));
    ActivateSettingsId(ratesFields, rate);
    ImGui::GetIO().AddInputCharactersUTF8("125");
    DrawLayout();

    const ImGuiID upgradesPage = SettingsTabId(window, upgradesName);
    SelectSettingsSection(window, upgradesName);
    DrawLayout();
    auto* upgradeFields = SettingsChild(window, upgradesPage, "Settings fields");
    const ImGuiID orbital = ImHashStr("section", 0, upgradeFields->GetID("orbital"));
    if (!upgradeFields->StateStorage.GetInt(orbital, 0)) ActivateSettingsId(upgradeFields, orbital);
    const ImGuiID cooldown = ImHashStr("##value", 0, ImHashStr("cooldown_percent", 0, orbital));
    ActivateSettingsId(upgradeFields, cooldown);
    CHECK(ImGui::GetActiveID() == cooldown);
    ImGui::GetIO().AddInputCharactersUTF8("-42");
    DrawLayout();
    CHECK(ConfigHasUnsavedChanges());

    ActivateLayoutItem(window, "Back");
    CHECK(menuScreen == MenuScreen::Config && ConfigExitPending() && modalShown);
    const auto prompt = DrawSettingsText();
    const auto list = prompt.find("Unsaved changes in:");
    CHECK(list != std::string::npos && prompt.find("Destroyer Upgrades", list) != std::string::npos &&
        prompt.find("Exchange Rates", list) != std::string::npos);
    ActivateLayoutItem(ImGui::FindWindowByName("Discard unsaved changes?"), "Keep editing");
    CHECK(menuScreen == MenuScreen::Config && !ConfigExitPending() && ConfigHasUnsavedChanges());

    SelectSettingsSection(window, ratesName);
    DrawLayout();
    auto* toolbar = SettingsChild(window, ratesPage, "Settings toolbar");
    ActivateLayoutItem(toolbar, "Save this file");
    CHECK(ReadEditableConfig(ratesName, saved, error) && saved.GetNumber("common_samples") == 125);
    CHECK(ConfigHasUnsavedChanges());

    Closed();
    CHECK(menuScreen == MenuScreen::Config && ConfigExitPending() && modalShown);
    DrawLayout();
    PressEscape();
    CHECK(menuScreen == MenuScreen::Config && !ConfigExitPending() && ConfigHasUnsavedChanges() && modalShown);
    Opened();
    CHECK(ConfigExitPending() && menuScreen == MenuScreen::Config);
    DrawLayout();
    ActivateLayoutItem(ImGui::FindWindowByName("Discard unsaved changes?"), "Discard changes");
    CHECK(menuScreen == MenuScreen::Closed && !modalShown && !ConfigHasUnsavedChanges());
    CHECK(ReadEditableConfig(upgradesName, saved, error) && hfjson::Write(saved) == hfjson::Write(upgrades));
    CHECK(ReadEditableConfig(ratesName, saved, error) && saved.GetNumber("common_samples") == 125);
    CHECK(SaveEditableConfig(ratesName, rates, error));

    ToggleSettingsFixture();
    DrawLayout();
    SelectSettingsSection(window, upgradesName);
    DrawLayout();
    upgradeFields = SettingsChild(window, upgradesPage, "Settings fields");
    if (!upgradeFields->StateStorage.GetInt(orbital, 0)) ActivateSettingsId(upgradeFields, orbital);
    ActivateSettingsId(upgradeFields, cooldown);
    CHECK(ImGui::GetActiveID() == cooldown);
    ImGui::GetIO().AddInputCharactersUTF8("-42");
    DrawLayout();
    CHECK(ConfigHasUnsavedChanges());
    AdjustPanels();
    Closed();
    CHECK(menuScreen == MenuScreen::Config && ConfigExitPending() && modalShown);
    DrawLayout();
    ActivateLayoutItem(ImGui::FindWindowByName("Discard unsaved changes?"), "Keep editing");
    CHECK(menuScreen == MenuScreen::Config && !ConfigExitPending() && ConfigHasUnsavedChanges());
    PressEscape();
    CHECK(ConfigExitPending());
    DrawLayout();
    ActivateLayoutItem(ImGui::FindWindowByName("Discard unsaved changes?"), "Discard changes");
    CHECK(menuScreen == MenuScreen::Home && modalShown);
    PressEscape();
    CHECK(menuScreen == MenuScreen::Closed && !modalShown);
    CHECK(ReadEditableConfig(upgradesName, saved, error) && hfjson::Write(saved) == hfjson::Write(upgrades));
}

static void CheckPricePicker()
{
    constexpr const char* name = "prices.json";
    hfjson::Value defaults, saved;
    std::string error;
    CHECK(ReadDefaultConfig(name, defaults, error) && SaveEditableConfig(name, defaults, error));
    CHECK(defaults.members.size() == SMR_BUILTIN_PRICE_COUNT);
    const auto previousApi = fixtureApi;
    fixtureApi.mods = [](HfMod*, uint32_t i, HfModInfo* info) {
        if (i) return 0;
        *info = {sizeof *info, HF_MOD_CODE, "fixture", nullptr, "", 1};
        return 1;
    };
    fixtureApi.content = [](HfMod*, uint32_t i, HfContent* entry) {
        if (i) return 0;
        entry->kind = HF_KIND_STRATAGEM;
        entry->id = kCustomExtra;
        entry->mod = "fixture";
        entry->name = kPriceChoices[3].key;
        entry->title = kPriceChoices[3].name;
        return 1;
    };
    fixtureApi.find = [](uint32_t kind, const char* key) -> uint64_t {
        return kind == HF_KIND_STRATAGEM && !strcmp(key, kPriceChoices[3].key) ? kCustomExtra : 0;
    };
    AccessItem items[SMR_MAX_RESTRICTED_ITEMS] = {};
    const char* keys[SMR_MAX_RESTRICTED_ITEMS] = {};
    unsigned declared[SMR_MAX_RESTRICTED_ITEMS] = {};
    size_t count = SMR_BUILTIN_PRICE_COUNT, enemyCount = 0;
    char detail[256];
    for (size_t i = 0; i < count; ++i) keys[i] = defaults.members[i].first.c_str();
    const auto loadCatalogue = [&] {
        count = SMR_BUILTIN_PRICE_COUNT;
        CHECK(SmrLoadModdedContent(&fixtureMod, items, keys, &count, declared, nullptr, &enemyCount, nullptr,
            nullptr, 0, detail, sizeof detail));
    };
    loadCatalogue();
    for (size_t i = SMR_BUILTIN_PRICE_COUNT; i < count; ++i)
        priceChoices.push_back({keys[i], items[i].name, items[i].category});
    appliedConfig.clear();
    ToggleSettingsFixture();
    DrawLayout();
    auto* window = ImGui::FindWindowByName("Spend My Resources - Settings");
    const ImGuiID tab = SettingsTabId(window, name);
    SelectSettingsSection(window, name);
    DrawLayout();
    auto* toolbar = SettingsChild(window, tab, "Settings toolbar");
    const auto find = [&](const char* text) {
        ActivateSettingsId(SettingsContent(window), ImHashStr("Add item", 0, tab));
        CHECK(!GImGui->OpenPopupStack.empty());
        auto* picker = GImGui->OpenPopupStack.back().Window;
        const auto search = picker->GetID("Find item");
        ActivateSettingsId(picker, search);
        CHECK(ImGui::GetActiveID() == search);
        ImGui::GetIO().AddInputCharactersUTF8(text);
        return picker;
    };
    const char* groups[] = {"Primaries", "Secondaries", "Throwables", "Stratagems"};
    for (size_t i = 0; i < std::size(kPriceChoices); ++i)
    {
        const auto& choice = kPriceChoices[i];
        auto* picker = find(choice.name);
        CHECK(DrawSettingsText().find(groups[i]) != std::string::npos);
        const auto label = std::string(choice.name) + "###" + choice.key;
        ActivateSettingsId(picker, picker->GetID(label.c_str()));
        CHECK(GImGui->OpenPopupStack.empty());
    }
    find(kPriceChoices[0].name);
    CHECK(DrawSettingsText().find("No unlisted items match.") != std::string::npos);
    ImGui::ClosePopupToLevel(0, true);
    CHECK(ReadEditableConfig(name, saved, error) && !saved.Find(kPriceChoices[0].key) && appliedConfig.empty());
    ActivateSettingsId(toolbar, toolbar->GetID("Save this file"));
    CHECK(appliedConfig == name && ReadEditableConfig(name, saved, error));
    CHECK(saved.members.size() == defaults.members.size() + std::size(kPriceChoices));
    for (const auto& choice : kPriceChoices)
    {
        const auto* price = saved.Find(choice.key);
        CHECK(price && price->kind == hfjson::Value::Number && price->text == "0");
    }
    CHECK(saved.GetNumber("R-36 Eruptor") == defaults.GetNumber("R-36 Eruptor"));
    PressSettingsEscape();
    saved.At(kPriceChoices[1].key) = hfjson::Value::MakeNumber(225, true);
    saved.At(kPriceChoices[3].key) = hfjson::Value::MakeNumber(350, true);
    CHECK(SaveEditableConfig(name, saved, error));
    SmrEnsureConfigFiles(&fixtureMod);
    CHECK(ReadEditableConfig(name, saved, error) && saved.GetNumber(kPriceChoices[1].key) == 225 &&
        saved.GetNumber(kPriceChoices[3].key) == 350);
    unsigned prices[SMR_MAX_RESTRICTED_ITEMS] = {};
    CHECK(SmrLoadLiveValues(1, keys, prices, count, SMR_BUILTIN_PRICE_COUNT, nullptr, detail, sizeof detail, nullptr));
    loadCatalogue();
    for (size_t i = SMR_BUILTIN_PRICE_COUNT; i < count; ++i)
        CHECK(items[i].requisition == prices[i] && prices[i] == saved.GetNumber(keys[i]));
    CHECK(SaveEditableConfig(name, defaults, error));
    CHECK(SmrLoadLiveValues(1, keys, declared, count, SMR_BUILTIN_PRICE_COUNT, nullptr, detail, sizeof detail, nullptr));
    for (size_t i = SMR_BUILTIN_PRICE_COUNT; i < count; ++i) CHECK(declared[i] == 0);
    priceChoices.clear();
    fixtureApi = previousApi;
}

static constexpr uint32_t kEquipmentCopy = 0xF0000101u, kEquipmentCopyRound = 800u, kEquipmentCopyDamage = 900u;
static constexpr HfRef kEquipmentCopyEntity = 0xFEDCBA9876543210ull;

static int EquipmentCopyContent(HfMod*, uint32_t index, HfContent* entry)
{
    if (index == 0)
    {
        entry->kind = HF_KIND_ITEM;
        entry->id = kEquipmentCopy;
        entry->base = HF_ITEM_R36_ERUPTOR;
        entry->entity = kEquipmentCopyEntity;
        entry->base_entity = HF_ENTITY_R36_ERUPTOR;
        entry->name = "Custom Eruptor";
    }
    else if (index == 1)
    {
        entry->kind = HF_KIND_DAMAGE;
        entry->id = kEquipmentCopyDamage;
        entry->base = HF_DAMAGE_R36_ERUPTOR;
    }
    else return 0;
    return 1;
}

static int EquipmentSettingsLive(HfMod*, HfRef id, const HfField* field, HfLiveValue* value)
{
    if (id == HF_DAMAGE_P2_PEACEMAKER && !strcmp(field->component, "DamageInfo"))
    {
        if (field->offset == offsetof(HfDamageInfo, standard_damage)) value->now = HF_I32(277);
        else if (field->offset == offsetof(HfDamageInfo, durable_damage)) value->now = HF_I32(0);
        else return 0;
        value->base = HF_I32(17);
    }
    else if (id == kEquipmentCopyEntity && !strcmp(field->component, "ProjectileWeaponComponentData") &&
        field->offset == offsetof(HfProjectileWeapon, projectile))
        value->base = HF_U32(kEquipmentCopyRound);
    else if (id == kEquipmentCopyRound && !strcmp(field->component, "ProjectileSettings") &&
        field->offset == offsetof(HfProjectileSettings, damage))
        value->base = HF_U32(kEquipmentCopyDamage);
    else if (id == kEquipmentCopyRound && !strcmp(field->component, "ProjectileSettings") &&
        field->offset == offsetof(HfProjectileSettings, impact_explosion))
        value->base = HF_U32(HF_EXPLOSION_R36_ERUPTOR_IMPACT);
    else return 0;
    return 1;
}

static void CheckEquipmentConfigEditing()
{
    using namespace editorapp;
    constexpr const char* name = "equipment-upgrades.json";
    hfjson::Value fixture, defaults;
    std::string error;
    CHECK(ReadDefaultConfig(name, defaults, error));
    CHECK(hfjson::Parse(R"({
        "tier_prices":{"plus":{"common_samples":5},"elite":{"rare_samples":5},"super":{"super_samples":5}},
        "weapons":[{"primary":2246547985,"name":"Slugger","targets":{"entity":"0x4F749E2EE26F532D"},
            "tiers":[{"id":"super","options":[{"id":"bolt","name":"Bolt","description":"",
                "edits":[{"field":"rounds.primary_projectile","operation":"set","value":202}]}]}]}]
    })", &fixture, &error) && SaveEditableConfig(name, fixture, error));
    const auto previousContent = fixtureApi.content;
    const auto previousLive = fixtureApi.get_live;
    fixtureApi.content = EquipmentCopyContent;
    fixtureApi.get_live = EquipmentSettingsLive;
    ToggleSettingsFixture();
    DrawLayout();
    ImGuiWindow* window = ImGui::FindWindowByName("Spend My Resources - Settings");
    const ImGuiID tab = SettingsTabId(window, name);
    SelectSettingsSection(window, name);
    DrawLayout();
    auto* fields = SettingsChild(window, tab, "Settings fields");
    auto* toolbar = SettingsChild(window, tab, "Settings toolbar");
    const ImGuiID tiers = fields->GetID("Tiers");
    const ImGuiID weapons = fields->GetID("Weapon upgrades");
    const auto rowId = [](ImGuiID parent, int index = 0) {
        return ImHashStr("row", 0, ImHashData(&index, sizeof index, parent));
    };
    fields->StateStorage.SetInt(tiers, 1);
    const ImGuiID plus = ImHashStr("plus", 0, tiers);
    fields->StateStorage.SetInt(plus, 1);
    DrawLayout();
    const ImGuiID price = ImHashStr("###Common samples", 0, plus);
    ActivateSettingsId(fields, price);
    CHECK(ImGui::GetActiveID() == price);
    ImGui::GetIO().AddInputCharactersUTF8("7");
    DrawLayout();
    const auto plusText = DrawSettingsText();
    CHECK(plusText.find("Add tier") == std::string::npos && plusText.find("Field mappings") == std::string::npos &&
        plusText.find("Common samples") != std::string::npos && plusText.find("Rare samples") == std::string::npos &&
        plusText.find("Super samples") == std::string::npos && plusText.find("Requisition") == std::string::npos &&
        plusText.find("Forge Credits") == std::string::npos);
    fields->StateStorage.SetInt(tiers, 0);
    const ImGuiID weapon = rowId(weapons), tier = ImHashStr("super", 0, weapon), option = rowId(tier);
    fields->StateStorage.SetInt(weapons, 1);
    const struct { const char* name; uint32_t id; } picks[] = {
        {"R-36 Eruptor", HF_ITEM_R36_ERUPTOR},
        {"P-2 Peacemaker", HF_ITEM_P2_PEACEMAKER},
        {"Custom Eruptor", kEquipmentCopy}
    };
    for (const auto& pick : picks)
    {
        ActivateSettingsId(fields, ImHashStr("Add weapon", 0, weapons));
        CHECK(!GImGui->OpenPopupStack.empty());
        auto* picker = GImGui->OpenPopupStack.back().Window;
        CHECK(picker);
        const ImGuiID find = picker->GetID("Find weapon");
        ActivateSettingsId(picker, find);
        CHECK(ImGui::GetActiveID() == find);
        ImGui::GetIO().AddInputCharactersUTF8(pick.name);
        DrawLayout();
        const auto label = std::string(pick.name) + "###" + std::to_string(pick.id);
        ActivateSettingsId(picker, picker->GetID(label.c_str()));
        CHECK(GImGui->OpenPopupStack.empty());
    }
    ActivateSettingsId(fields, ImHashStr("Add weapon", 0, weapons));
    CHECK(!GImGui->OpenPopupStack.empty());
    auto* picker = GImGui->OpenPopupStack.back().Window;
    CHECK(picker);
    ActivateSettingsId(picker, picker->GetID("Find weapon"));
    ImGui::GetIO().AddInputCharactersUTF8("TED-63 Dynamite");
    const auto pickerText = DrawSettingsText();
    CHECK(pickerText.find("Enter weapon manually") != std::string::npos);
    const auto throwable = "TED-63 Dynamite###" + std::to_string(HF_ITEM_TED63);
    ActivateSettingsId(picker, picker->GetID(throwable.c_str()));
    CHECK(!GImGui->OpenPopupStack.empty());
    ImGui::ClosePopupToLevel(0, true);
    fields->StateStorage.SetInt(weapon, 1);
    fields->StateStorage.SetInt(tier, 1);
    const ImGuiID overridePrice = ImHashStr("Price", 0, tier);
    fields->StateStorage.SetInt(overridePrice, 1);
    const auto superText = DrawSettingsText();
    CHECK(superText.find("Super samples") != std::string::npos && superText.find("Common samples") == std::string::npos &&
        superText.find("Rare samples") == std::string::npos && superText.find("Requisition") == std::string::npos &&
        superText.find("Forge Credits") == std::string::npos);
    fields->StateStorage.SetInt(overridePrice, 0);
    fields->StateStorage.SetInt(option, 1);
    DrawLayout();
    const ImGuiID description = ImHashStr("##description", 0, option);
    ActivateScrolledInput(fields, description);
    CHECK(ImGui::GetActiveID() == description);
    ImGui::GetIO().AddInputCharactersUTF8("Editable upgrade description.");
    DrawLayout();

    fields->StateStorage.SetInt(weapon, 0);
    const ImGuiID pistol = rowId(weapons, 2), pistolTier = ImHashStr("plus", 0, pistol);
    fields->StateStorage.SetInt(pistol, 1);
    fields->StateStorage.SetInt(pistolTier, 1);
    ActivateSettingsId(fields, ImHashStr("Add option", 0, pistolTier));
    const ImGuiID pistolOption = rowId(pistolTier), addField = ImHashStr("Add field", 0, pistolOption);
    fields->StateStorage.SetInt(pistolOption, 1);
    const ImGuiID targets = ImHashStr("Target record IDs", 0, pistol);
    fields->StateStorage.SetInt(targets, 1);
    const auto targetText = DrawSettingsText();
    CHECK(targetText.find("damage: " + std::to_string(HF_DAMAGE_P2_PEACEMAKER)) != std::string::npos);
    CHECK(targetText.find("entity: " + std::to_string(HF_ENTITY_P2_PEACEMAKER)) != std::string::npos);
    for (const char* key : {"damage", "entity"})
    {
        const auto id = ImHashStr(key, 0, targets);
        ActivateSettingsId(fields, id);
        CHECK(ImGui::GetActiveID() != id);
    }
    ActivateSettingsId(fields, addField);
    fields->StateStorage.SetInt(targets, 0);
    const ImGuiID pistolEdit = rowId(pistolOption);
    fields->StateStorage.SetInt(pistolEdit, 1);
    CHECK(DrawSettingsText().find("Current: 277") != std::string::npos);
    DrawLayout();
    ImGui::SetScrollY(fields, fields->ScrollMax.y);
    const auto selectField = [&](const char* path) {
        ActivateSettingsId(fields, ImHashStr("###Field path", 0, pistolEdit));
        CHECK(!GImGui->OpenPopupStack.empty());
        ActivateLayoutItem(GImGui->OpenPopupStack.back().Window, path);
        CHECK(GImGui->OpenPopupStack.empty());
    };
    selectField("damage.durable_damage");
    CHECK(DrawSettingsText().find("Current: 0") != std::string::npos);
    selectField("damage.armor_penetration.0");
    CHECK(DrawSettingsText().find("Current: unavailable") != std::string::npos);

    ActivateSettingsId(toolbar, toolbar->GetID("Save this file"));
    CHECK(ReadEditableConfig(name, fixture, error) &&
        fixture.At("tier_prices").At("plus").GetNumber("common_samples") != 5);
    const auto& configured = fixture.At("weapons").items;
    CHECK(configured.size() == 1 + std::size(picks));
    for (size_t i = 0; i < std::size(picks); ++i)
        CHECK(configured[i + 1].GetString("name") == picks[i].name && configured[i + 1].GetNumber("primary") == picks[i].id);
    CHECK(configured[0].Find("targets")->GetString("damage") == std::to_string(HF_DAMAGE_SG8S_SLUGGER) &&
        configured[0].Find("targets")->GetString("entity") == "0x4F749E2EE26F532D");
    const auto& eruptorTargets = *configured[1].Find("targets");
    CHECK(eruptorTargets.GetString("damage") == std::to_string(HF_DAMAGE_R36_ERUPTOR) &&
        eruptorTargets.GetString("impact") == std::to_string(HF_DAMAGE_R36_ERUPTOR_IMPACT) &&
        eruptorTargets.GetString("explosion") == std::to_string(HF_EXPLOSION_R36_ERUPTOR_IMPACT) &&
        eruptorTargets.GetString("entity") == std::to_string(HF_ENTITY_R36_ERUPTOR));
    const auto& customTargets = *configured[3].Find("targets");
    CHECK(customTargets.GetString("damage") == std::to_string(kEquipmentCopyDamage) &&
        customTargets.GetString("entity") == std::to_string(kEquipmentCopyEntity) &&
        !customTargets.Find("impact") && !customTargets.Find("explosion"));
    CHECK(fixture.At("weapons").items[0].At("tiers").items[0].At("options").items[0].GetString("description") ==
        "Editable upgrade description.");
    const auto& pistolEdits = fixture.At("weapons").items[2].At("tiers").items[0].At("options").items[0].At("edits").items;
    CHECK(pistolEdits.size() == 1 && pistolEdits[0].GetString("field") == "damage.armor_penetration.0" &&
        pistolEdits[0].GetNumber("value", -1) == 0);
    PressSettingsEscape();
    fixtureApi.content = previousContent;
    fixtureApi.get_live = previousLive;
    CHECK(!modalShown && SaveEditableConfig(name, defaults, error));
}

static void CheckInheritedEffectEditing()
{
    constexpr const char* name = "stratagem-upgrades.json";
    hfjson::Value config;
    std::string error;
    CHECK(ReadEditableConfig(name, config, error));
    const auto followUp = [&]() -> hfjson::Value& {
        return config.At("super").At("effects").At("Eagle 110mm Rocket Pods").At("follow_up_run");
    };
    followUp().At("delay_ms") = hfjson::Value{};
    CHECK(SaveEditableConfig(name, config, error));
    ToggleSettingsFixture();
    DrawLayout();
    ImGuiWindow* window = ImGui::FindWindowByName("Spend My Resources - Settings");
    const ImGuiID tab = SettingsTabId(window, name);
    SelectSettingsSection(window, name);
    DrawLayout();
    ImGuiWindow* fields = SettingsChild(window, tab, "Settings fields");
    ImGuiWindow* toolbar = SettingsChild(window, tab, "Settings toolbar");
    ImGuiID section = fields->ID;
    for (const char* key : {"super", "effects", "Eagle 110mm Rocket Pods", "follow_up_run"})
    {
        section = ImHashStr("section", 0, ImHashStr(key, 0, section));
        ActivateSettingsId(fields, section);
    }
    const ImGuiID row = ImHashStr("delay_ms", 0, section);
    const ImGuiID field = ImHashStr("##value", 0, row);
    ActivateSettingsId(fields, field);
    CHECK(ImGui::GetActiveID() == field);
    ImGui::GetIO().AddInputCharactersUTF8("3250");
    DrawLayout();
    const ImGuiID save = toolbar->GetID("Save this file");
    ActivateSettingsId(toolbar, save);
    CHECK(ReadEditableConfig(name, config, error));
    CHECK(followUp().GetNumber("delay_ms") == 3250);
    ActivateSettingsId(fields, ImHashStr("###reset-setting", 0, row));
    ActivateSettingsId(toolbar, save);
    CHECK(ReadEditableConfig(name, config, error) && followUp().GetNumber("delay_ms") == 2000);
    PressSettingsEscape();
    CHECK(!modalShown);
}

static void CheckCustomConfigReset()
{
    constexpr const char* name = "modded-content.json";
    hfjson::Value config;
    std::string error;
    CHECK(hfjson::Parse(R"({"test-mod":{"weapons":{"rifle":12,"pistol":30}}})", &config, &error));
    CHECK(SaveEditableConfig(name, config, error));
    ToggleSettingsFixture();
    DrawLayout();
    ImGuiWindow* window = ImGui::FindWindowByName("Spend My Resources - Settings");
    const ImGuiID tab = SettingsTabId(window, name);
    SelectSettingsSection(window, name);
    DrawLayout();
    ImGuiWindow* fields = SettingsChild(window, tab, "Settings fields");
    ImGuiWindow* toolbar = SettingsChild(window, tab, "Settings toolbar");
    const ImGuiID mod = ImHashStr("section", 0, fields->GetID("test-mod"));
    const ImGuiID weapons = ImHashStr("section", 0, ImHashStr("weapons", 0, mod));
    ActivateSettingsId(fields, mod);
    ActivateSettingsId(fields, weapons);
    CHECK(DrawSettingsText().find("Rifle (custom)") != std::string::npos);
    ActivateSettingsId(fields, ImHashStr("###reset-setting", 0, ImHashStr("rifle", 0, weapons)));
    const ImGuiID save = toolbar->GetID("Save this file");
    ActivateSettingsId(toolbar, save);
    CHECK(ReadEditableConfig(name, config, error));
    const auto* group = config.Find("test-mod");
    const auto* items = group ? group->Find("weapons") : nullptr;
    CHECK(items && !items->Find("rifle") && items->GetNumber("pistol") == 30);
    ActivateLayoutItem(toolbar, "Reset file to defaults");
    ActivateSettingsId(toolbar, save);
    CHECK(ReadEditableConfig(name, config, error) && config.members.empty());
    PressSettingsEscape();
    CHECK(editorapp::menuScreen == editorapp::MenuScreen::Closed && !modalShown);
}

static unsigned DrawOverlayVertices(ImU32* firstColor = nullptr)
{
    ImGui::NewFrame();
    editorapp::Overlay(nullptr, 1280, 720);
    const unsigned vertices = ImGui::GetForegroundDrawList()->VtxBuffer.Size;
    if (firstColor && vertices) *firstColor = ImGui::GetForegroundDrawList()->VtxBuffer[0].col;
    ImGui::Render();
    return vertices;
}

static void CheckAutoStimOverlay()
{
    fixtureState = HF_STATE_MISSION;
    pickerOpen = false;
    fixtureNow += 20000;
    editorapp::Tick();
    autoStimView = {};
    const unsigned hiddenVertices = DrawOverlayVertices();
    CHECK(!editorapp::NoticeShown());
    autoStimView = {1, 0.5, 0};
    CHECK(!editorapp::KillCardShowing(fixtureNow) && editorapp::NoticeShown());
    ImU32 cooldownColor = 0, killColor = 0;
    const unsigned cooldownVertices = DrawOverlayVertices(&cooldownColor);
    CHECK(hiddenVertices == 0 && cooldownVertices > hiddenVertices);
    RecordKill(100, 100, 200);
    editorapp::Tick();
    fixtureNow += 3000;
    editorapp::Tick();
    CHECK(editorapp::KillCardShowing(fixtureNow) && editorapp::NoticeShown());
    CHECK(DrawOverlayVertices(&killColor) == cooldownVertices && killColor == cooldownColor);
    autoStimView = {};
    CHECK(editorapp::NoticeShown());
    autoStimView = {1, 0.5, 0};
    fixtureNow += 5250;
    CHECK(editorapp::KillCardAlpha(fixtureNow) == 0.5f);
    CHECK(DrawOverlayVertices(&killColor) == cooldownVertices && killColor == cooldownColor);
    fixtureNow += 250;
    CHECK(!editorapp::KillCardShowing(fixtureNow) && editorapp::NoticeShown());
    CHECK(DrawOverlayVertices(&killColor) == cooldownVertices && killColor == cooldownColor);
    autoStimView = {1, 1, 0.5};
    CHECK(editorapp::NoticeShown() && DrawOverlayVertices() > hiddenVertices);
    editorapp::shopOpen = true;
    CHECK(!editorapp::NoticeShown());
    editorapp::shopOpen = false;
    editorapp::menuScreen = editorapp::MenuScreen::Exchange;
    CHECK(!editorapp::NoticeShown());
    editorapp::menuScreen = editorapp::MenuScreen::Config;
    CHECK(!editorapp::NoticeShown());
    editorapp::menuScreen = editorapp::MenuScreen::Closed;
    fixtureState = HF_STATE_SHIP;
    editorapp::Tick();
    CHECK(!editorapp::NoticeShown() && DrawOverlayVertices() == hiddenVertices);
    fixtureState = HF_STATE_MISSION;
    editorapp::Tick();
    autoStimView = {};
    CHECK(!editorapp::NoticeShown() && DrawOverlayVertices() == hiddenVertices);
    fixtureState = HF_STATE_SHIP;
    editorapp::Tick();
}

static void CheckLayoutScreen()
{
    using editorapp::PositionIndex;
    using editorapp::PositionPanel;
    using editorapp::MenuScreen;
    using editorapp::menuScreen;
    auto& positions = editorapp::panelPositions;
    /* Checkout stays hidden while either settings screen holds input. */
    pickerOpen = requested = true;
    editorapp::Tick();
    CHECK(editorapp::shopOpen && modalShown);
    const int heldSince = modalChanges;
    ToggleSettingsFixture();
    CHECK(menuScreen == MenuScreen::Config && editorapp::shopOpen && modalShown);
    AdjustPanels();
    DrawLayout();
    CHECK(ImGui::FindWindowByName("###layout-checkout")->Active &&
        !ImGui::FindWindowByName("Spend My Resources")->Active);
    checkoutComplete = true; /* a purchase finishing under the screen readies only after it closes */
    editorapp::Tick();
    CHECK(editorapp::shopOpen && !automaticReady);
    ToggleSettingsFixture();
    CHECK(menuScreen == MenuScreen::Config && editorapp::shopOpen && !automaticReady && modalChanges == heldSince);
    ToggleSettingsFixture();
    CHECK(menuScreen == MenuScreen::Closed && !editorapp::shopOpen && !modalShown && automaticReady);
    requested = true;
    editorapp::Tick();
    ToggleSettingsFixture();
    AdjustPanels();
    DrawLayout();
    PressSettingsEscape();
    CHECK(menuScreen == MenuScreen::Config && editorapp::shopOpen && modalShown);
    PressSettingsEscape();
    CHECK(menuScreen == MenuScreen::Closed && modalShown);
    CHECK(editorapp::shopOpen && ImGui::FindWindowByName("Spend My Resources")->Active);
    pickerOpen = false;
    editorapp::Tick();
    CHECK(!editorapp::shopOpen && !modalShown);
    const ImVec2 cost = positions[PositionIndex(PositionPanel::LoadoutCost)].position;
    CHECK(!positions[PositionIndex(PositionPanel::Checkout)].hasPosition &&
        !positions[PositionIndex(PositionPanel::KillReward)].hasPosition && cost.x == 180 && cost.y == 90);

    ToggleSettingsFixture();
    CHECK(menuScreen == MenuScreen::Config && modalShown && !editorapp::NoticeShown());
    AdjustPanels();
    DrawLayout();
    DrawLayout();
    const char* previews[] = {
        "###layout-checkout", "###layout-loadout-cost", "###layout-kill-reward", "###layout-auto-stim"
    };
    for (const char* name : previews)
    {
        const ImGuiWindow* preview = ImGui::FindWindowByName(name);
        CHECK(preview && preview->Active &&
            !(preview->Flags & (ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoMouseInputs)));
    }
    const ImGuiWindow* killPreview = ImGui::FindWindowByName("###layout-kill-reward");
    CHECK(killPreview->Pos.x == 1060 && killPreview->Pos.y == 27); /* its default, kept fully on screen */
    ImGuiWindow* stimPreview = ImGui::FindWindowByName("###layout-auto-stim");
    CHECK(stimPreview->Pos.x == 936 && stimPreview->Pos.y == 660);

    /* The Auto-Stim preview remains independently movable from its default spot. */
    const ImVec2 stimFrom = stimPreview->Pos;
    const ImVec2 stimGrab(stimFrom.x + 24, stimFrom.y + 24);
    auto& io = ImGui::GetIO();
    io.AddMousePosEvent(stimGrab.x, stimGrab.y);
    DrawLayout();
    io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
    DrawLayout();
    io.AddMousePosEvent(stimGrab.x - 100, stimGrab.y - 60);
    DrawLayout();
    io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    DrawLayout();
    CHECK(stimPreview->Pos.x == stimFrom.x - 100 && stimPreview->Pos.y == stimFrom.y - 60);

    editorapp::Closed();
    CHECK(menuScreen == MenuScreen::Closed && !modalShown);
    for (auto& position : positions) position = {};
    editorapp::panelPositionsLoaded = false;
    editorapp::LoadPanelPositions();
    const auto& stimSaved = positions[PositionIndex(PositionPanel::AutoStim)];
    CHECK(stimSaved.hasPosition && stimSaved.position.x == stimFrom.x - 100 &&
        stimSaved.position.y == stimFrom.y - 60);
    /* Panels left at their default spot keep it. */
    CHECK(!positions[PositionIndex(PositionPanel::Checkout)].hasPosition &&
        !positions[PositionIndex(PositionPanel::KillReward)].hasPosition &&
        positions[PositionIndex(PositionPanel::LoadoutCost)].position.x == 180);

    /* Reopening after layout editing returns to the menu home. */
    editorapp::Opened();
    CHECK(menuScreen == MenuScreen::Home && modalShown);
    editorapp::Closed();
    CHECK(menuScreen == MenuScreen::Closed && !modalShown);
}

static void STDMETHODCALLTYPE ExecuteTestLists(ID3D12CommandQueue* queue, UINT count, ID3D12CommandList* const* lists)
{
    queue->ExecuteCommandLists(count, lists);
}

static int CheckCurrencyImages(const char* root, bool d3d12)
{
    fixtureApi.log = CaptureLog;
    editorapp::Host host = {};
    host.api = &fixtureApi;
    host.modFolder = std::string(root) + "\\valid";
    editorapp::Init(host);
    for (const char* file : editorapp::kCurrencyIcons)
        CHECK(icons::Find(icons::MOD, file));
    CHECK(fixtureLog.find("Currency icon") == std::string::npos);

    fixtureLog.clear();
    host.modFolder = std::string(root) + "\\partial";
    editorapp::Init(host);
    CHECK(!icons::Find(icons::MOD, editorapp::kCurrencyIcons[COMMON_SAMPLES]));
    CHECK(!icons::Find(icons::MOD, editorapp::kCurrencyIcons[RARE_SAMPLES]));
    CHECK(icons::Find(icons::MOD, editorapp::kCurrencyIcons[REQUISITION_SLIPS]));
    CHECK(icons::Find(icons::MOD, editorapp::kCurrencyIcons[SUPER_SAMPLES]));
    CHECK(icons::Find(icons::MOD, editorapp::kCurrencyIcons[FORGE_CREDITS]));
    CHECK(fixtureLog.find("Currency icon Common_Sample_Icon.png is missing or unreadable") != std::string::npos);
    CHECK(fixtureLog.find("Currency icon Rare_Sample_Icon.png is missing or unreadable") != std::string::npos);

    ImGui::CreateContext();
    auto& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = ImVec2(640, 480);
    io.DeltaTime = 1.0f / 60;
    unsigned char* fontPixels;
    int fontWidth, fontHeight;
    io.Fonts->GetTexDataAsRGBA32(&fontPixels, &fontWidth, &fontHeight);
    ID3D11Device* device = nullptr;
    ID3D11DeviceContext* context = nullptr;
    ID3D12Device* device12 = nullptr;
    ID3D12CommandQueue* queue12 = nullptr;
    ID3D12DescriptorHeap* heap12 = nullptr;
    if (d3d12)
    {
        CHECK(SUCCEEDED(D3D12CreateDevice(nullptr, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device12))));
        D3D12_COMMAND_QUEUE_DESC queueDesc = {};
        queueDesc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
        CHECK(SUCCEEDED(device12->CreateCommandQueue(&queueDesc, IID_PPV_ARGS(&queue12))));
        D3D12_DESCRIPTOR_HEAP_DESC heapDesc = {};
        heapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        heapDesc.NumDescriptors = 1;
        heapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        CHECK(SUCCEEDED(device12->CreateDescriptorHeap(&heapDesc, IID_PPV_ARGS(&heap12))));
        CHECK(icons::Upload(device12, queue12, ExecuteTestLists,
            heap12->GetCPUDescriptorHandleForHeapStart(), heap12->GetGPUDescriptorHandleForHeapStart()));
    }
    else
    {
        CHECK(SUCCEEDED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0,
            D3D11_SDK_VERSION, &device, nullptr, &context)));
        CHECK(icons::Upload11(device));
        auto* view = reinterpret_cast<ID3D11ShaderResourceView*>(static_cast<intptr_t>(icons::Texture()));
        ID3D11Resource* resource = nullptr;
        view->GetResource(&resource);
        ID3D11Texture2D* atlas = nullptr;
        CHECK(SUCCEEDED(resource->QueryInterface(IID_PPV_ARGS(&atlas))));
        resource->Release();
        D3D11_TEXTURE2D_DESC desc = {};
        atlas->GetDesc(&desc);
        desc.MipLevels = 1;
        desc.Usage = D3D11_USAGE_STAGING;
        desc.BindFlags = 0;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        ID3D11Texture2D* readback = nullptr;
        CHECK(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &readback)));
        context->CopySubresourceRegion(readback, 0, 0, 0, 0, atlas, 0, nullptr);
        D3D11_MAPPED_SUBRESOURCE mapped = {};
        CHECK(SUCCEEDED(context->Map(readback, 0, D3D11_MAP_READ, 0, &mapped)));
        const icons::Icon* icon = icons::Find(icons::MOD, editorapp::kCurrencyIcons[REQUISITION_SLIPS]);
        CHECK(icon && icon->width == 128 && icon->height == 128);
        const unsigned left = static_cast<unsigned>(icon->uv0.x * desc.Width + 0.5f);
        const unsigned top = static_cast<unsigned>(icon->uv0.y * desc.Height + 0.5f);
        const auto pixel = [&](unsigned x, unsigned y) {
            return static_cast<const uint8_t*>(mapped.pData) + (top + y) * mapped.RowPitch + (left + x) * 4;
        };
        const uint8_t transparent[] = {0, 0, 0, 0}, red[] = {255, 0, 0, 255}, blue[] = {0, 0, 255, 255};
        CHECK(!memcmp(pixel(8, 8), transparent, 4));
        CHECK(!memcmp(pixel(32, 32), red, 4));
        CHECK(!memcmp(pixel(56, 56), blue, 4));
        CHECK(!memcmp(pixel(72, 32), transparent, 4));
        CHECK(!memcmp(pixel(100, 100), transparent, 4));
        context->Unmap(readback, 0);
        readback->Release();
        atlas->Release();
    }

    ImGui::NewFrame();
    ImGui::SetNextWindowPos(ImVec2(10, 10));
    ImGui::SetNextWindowSize(ImVec2(300, 300));
    ImGui::Begin("Currency icon fixture");
    ImDrawList* draw = ImGui::GetWindowDrawList();
    for (size_t i = 0; i < CURRENCY_COUNT; ++i)
    {
        const icons::Icon* expected = icons::Find(icons::MOD, editorapp::kCurrencyIcons[i]);
        const int first = draw->VtxBuffer.Size;
        editorapp::DrawCurrencyIcon(i);
        if (expected)
        {
            CHECK(draw->VtxBuffer.Size == first + 4);
            CHECK(draw->VtxBuffer[first].uv.x == expected->uv0.x && draw->VtxBuffer[first].uv.y == expected->uv0.y);
            CHECK(draw->VtxBuffer[first + 2].uv.x == expected->uv1.x && draw->VtxBuffer[first + 2].uv.y == expected->uv1.y);
        }
        else CHECK(draw->VtxBuffer.Size > first + 4);
        ImGui::NewLine();
    }
    ImGui::End();
    ImGui::Render();
    ImGui::DestroyContext();
    if (context) context->Release();
    if (device) device->Release();
    if (heap12) heap12->Release();
    if (queue12) queue12->Release();
    if (device12) device12->Release();
    printf("Currency SVG and icon fixtures passed: D3D%d.\n", d3d12 ? 12 : 11);
    return 0;
}

static int CurrencyIndexForUv(const ImVec2& uv)
{
    for (size_t i = 0; i < CURRENCY_COUNT; ++i)
    {
        const icons::Icon* icon = icons::Find(icons::MOD, editorapp::kCurrencyIcons[i]);
        if (icon && uv.x >= icon->uv0.x && uv.x <= icon->uv1.x && uv.y >= icon->uv0.y && uv.y <= icon->uv1.y)
            return static_cast<int>(i);
    }
    return -1;
}

static ImGuiWindow* PanelWindow();

static void SaveFrontendScreenshot(const char* path, bool expectGameIcons, bool exchange = false,
    bool settings = false, bool completeExchangeIcons = true)
{
    const UINT width = static_cast<UINT>(ImGui::GetIO().DisplaySize.x);
    const UINT height = static_cast<UINT>(ImGui::GetIO().DisplaySize.y);
    static struct ScreenshotDevice {
        ID3D11Device* device = nullptr;
        ID3D11DeviceContext* context = nullptr;
        ScreenshotDevice()
        {
            CHECK(SUCCEEDED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0,
                D3D11_SDK_VERSION, &device, nullptr, &context)));
        }
        ~ScreenshotDevice() { context->Release(); device->Release(); }
    } renderer;
    ID3D11Device* device = renderer.device;
    ID3D11DeviceContext* context = renderer.context;
    CHECK(ImGui_ImplDX11_Init(device, context));
    CHECK(icons::Upload11(device));

    D3D11_TEXTURE2D_DESC desc = {};
    desc.Width = width;
    desc.Height = height;
    desc.MipLevels = desc.ArraySize = desc.SampleDesc.Count = 1;
    desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    desc.BindFlags = D3D11_BIND_RENDER_TARGET;
    ID3D11Texture2D* target = nullptr;
    ID3D11RenderTargetView* view = nullptr;
    CHECK(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &target)));
    CHECK(SUCCEEDED(device->CreateRenderTargetView(target, nullptr, &view)));

    const float background[] = {0.10f, 0.12f, 0.15f, 1.0f};
    context->OMSetRenderTargets(1, &view, nullptr);
    context->ClearRenderTargetView(view, background);
    ImGui_ImplDX11_NewFrame();
    if (exchange || settings)
    {
        ImGui::NewFrame();
        editorapp::Frame(nullptr, static_cast<float>(width), static_cast<float>(height), 1.0f / 60);
        ImGui::Render();
    }
    else Draw();
    CHECK(ImGui::GetDrawData()->TotalVtxCount > 0);
    const bool purchase = !exchange && !settings && editorapp::checkoutPanel == editorapp::CheckoutPanel::Purchase;
    const ImGuiTable* invoice = purchase ? ImGui::TableFindByID(PanelWindow()->GetID("Invoice")) : nullptr;
    CHECK(!purchase || invoice);
    const icons::Icon* requisitionIcon = icons::Find(icons::MOD, editorapp::kCurrencyIcons[REQUISITION_SLIPS]);
    unsigned invoiceRequisitionIndices = 0;
    float invoiceIconMinX = FLT_MAX, invoiceIconMaxX = -FLT_MAX;
    unsigned atlasIndices = 0, currencyIndices = 0, currencyByType[CURRENCY_COUNT] = {};
    const icons::Icon* checkedSprites[] = {
        icons::Find(icons::STRATAGEM, kCustomIcon), icons::Find(icons::STRATAGEM_WHITE, kCustomIcon),
        icons::Find(icons::STRATAGEM, kHellbombIcon), icons::Find(icons::STRATAGEM_WHITE, kHellbombIcon),
        icons::Find(icons::STRATAGEM, kStratagemIcon), icons::Find(icons::STRATAGEM_WHITE, kStratagemIcon),
        icons::Find(icons::WEAPON, kEquipmentIcon),
    };
    unsigned spriteIndices[IM_ARRAYSIZE(checkedSprites)] = {};
    const ImDrawData& data = *ImGui::GetDrawData();
    for (const ImDrawList* list : data.CmdLists)
        for (const ImDrawCmd& command : list->CmdBuffer)
            if (command.GetTexID() == icons::Texture())
            {
                atlasIndices += command.ElemCount;
                for (unsigned i = 0; i < command.ElemCount; ++i)
                {
                    unsigned vertex = list->IdxBuffer[command.IdxOffset + i] + command.VtxOffset;
                    CHECK(vertex < static_cast<unsigned>(list->VtxBuffer.Size));
                    const ImDrawVert& point = list->VtxBuffer[vertex];
                    const ImVec2 uv = point.uv;
                    const int currency = CurrencyIndexForUv(uv);
                    if (currency >= 0) { ++currencyIndices; ++currencyByType[currency]; }
                    if (invoice && requisitionIcon && currency == REQUISITION_SLIPS &&
                        invoice->OuterRect.Contains(point.pos))
                    {
                        ++invoiceRequisitionIndices;
                        if (uv.x == requisitionIcon->uv0.x)
                        {
                            invoiceIconMinX = std::min(invoiceIconMinX, point.pos.x);
                            invoiceIconMaxX = std::max(invoiceIconMaxX, point.pos.x);
                        }
                    }
                    for (size_t sprite = 0; sprite < IM_ARRAYSIZE(checkedSprites); ++sprite)
                        if (const auto* icon = checkedSprites[sprite]; icon &&
                            uv.x >= icon->uv0.x && uv.x <= icon->uv1.x && uv.y >= icon->uv0.y && uv.y <= icon->uv1.y)
                            ++spriteIndices[sprite];
                }
            }
    if (purchase && requisitionIcon)
        CHECK(invoiceRequisitionIndices == 18 && std::abs(invoiceIconMaxX - invoiceIconMinX) < 0.5f);
    if (settings)
        CHECK(atlasIndices == 0);
    else if (exchange)
    {
        /* Each currency draws in the wallet row and the give and receive tiles: 3 quads of 6 indices. */
        for (size_t i = 0; i < CURRENCY_COUNT; ++i)
            if (completeExchangeIcons && icons::Find(icons::MOD, editorapp::kCurrencyIcons[i]))
                CHECK(currencyByType[i] >= 18);
    }
    else
    {
        using editorapp::CheckoutPanel;
        const auto panel = editorapp::checkoutPanel;
        const bool destroyer = panel == CheckoutPanel::Destroyer;
        const bool stratagemsTab = panel == CheckoutPanel::Stratagems;
        const bool equipmentTab = panel == CheckoutPanel::Equipment;
        unsigned expectedIcons = 0;
        if (destroyer) expectedIcons = expectGameIcons ? (4 + 4 + 1) * 2 + 4 : 10;
        if (panel == CheckoutPanel::Helldiver)
            for (const auto& perk : editorapp::kPerkIcons)
                if (perk.sprite && icons::Find(perk.kind, perk.sprite)) ++expectedIcons;
        if (stratagemsTab) expectedIcons = expectGameIcons ? 12 : 4;
        if (equipmentTab) expectedIcons = 2;
        const unsigned expectedGameIndices = expectedIcons * 6;
        CHECK(spriteIndices[0] == (destroyer ? 6u : 0) && spriteIndices[1] == spriteIndices[0]);
        CHECK(spriteIndices[2] == (destroyer ? 6u : 0) && spriteIndices[3] == spriteIndices[2]);
        CHECK(spriteIndices[4] == (destroyer ? 18u : stratagemsTab ? 12u : 0) && spriteIndices[5] == spriteIndices[4]);
        CHECK(spriteIndices[6] == (equipmentTab ? 12u : 0));
        if (atlasIndices - currencyIndices != expectedGameIndices)
            printf("Game icon atlas indices: %u (expected %u)\n", atlasIndices - currencyIndices, expectedGameIndices);
        CHECK(atlasIndices - currencyIndices == expectedGameIndices);
        if (destroyer)
            for (size_t i : editorapp::kUpgradeCurrencies)
                if (icons::Find(icons::MOD, editorapp::kCurrencyIcons[i])) CHECK(currencyByType[i] >= 6);
        if (panel == CheckoutPanel::Helldiver &&
            icons::Find(icons::MOD, editorapp::kCurrencyIcons[SUPER_SAMPLES]))
            CHECK(currencyByType[SUPER_SAMPLES] >= 6);
    }
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());

    ID3D11Texture2D* readback = nullptr;
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    CHECK(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &readback)));
    context->CopyResource(readback, target);
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    CHECK(SUCCEEDED(context->Map(readback, 0, D3D11_MAP_READ, 0, &mapped)));
    const auto* pixels = static_cast<const BYTE*>(mapped.pData);
    unsigned drawn = 0;
    for (UINT y = 0; y < height; ++y)
        for (UINT x = 0; x < width; ++x)
            drawn += memcmp(pixels + y * mapped.RowPitch + x * 4, pixels, 3) != 0;
    CHECK(drawn > 10000);

    BITMAPINFOHEADER header = {sizeof header, static_cast<LONG>(width), -static_cast<LONG>(height), 1, 32, BI_RGB};
    constexpr DWORD offset = sizeof(BITMAPFILEHEADER) + sizeof header;
    const DWORD row = width * 4;
    BITMAPFILEHEADER file = {0x4D42, offset + row * height, 0, 0, offset};
    printf("Saving frontend screenshot: %s\n", path);
    FILE* out = fopen(path, "wb");
    CHECK(out);
    CHECK(fwrite(&file, sizeof file, 1, out) == 1 && fwrite(&header, sizeof header, 1, out) == 1);
    for (UINT y = 0; y < height; ++y)
        CHECK(fwrite(pixels + y * mapped.RowPitch, row, 1, out) == 1);
    CHECK(fclose(out) == 0);

    context->Unmap(readback, 0);
    readback->Release();
    view->Release();
    target->Release();
    ImGui_ImplDX11_Shutdown();
}

static void CheckSettingsLayout(const char* screenshot)
{
    using namespace editorapp;
    const std::wstring path = panelPositionsPath;
    std::string oldSettings, error;
    CHECK(hfjson::ReadFile(path, &oldSettings, &error));
    CHECK(hfjson::WriteAtomically(path, "{\"version\":1,\"scale_percent\":150,\"font\":\"Verdana\",\"font_size_px\":30}"));
    panelPositionsLoaded = false;
    LoadPanelPositions();
    auto& io = ImGui::GetIO();
    const ImVec2 original = io.DisplaySize;
    const ImVec2 sizes[] = {{1280, 720}, {800, 600}, {1920, 1080}};
    for (const ImVec2 size : sizes)
    {
        io.DisplaySize = size;
        ToggleSettingsFixture();
        DrawLayout();
        DrawLayout();
        DrawLayout();
        auto* window = ImGui::FindWindowByName("Spend My Resources - Settings");
        auto* navigation = SettingsPane(window, "Settings navigation");
        auto* content = SettingsContent(window);
        CHECK(window->Pos.x >= 0 && window->Pos.y >= 0 &&
            window->Pos.x + window->Size.x <= size.x && window->Pos.y + window->Size.y <= size.y);
        CHECK(navigation->Pos.x + navigation->Size.x <= content->Pos.x && content->Size.x > 0 && content->Size.y > 0);
        CHECK(navigation->ContentSize.x <= navigation->InnerRect.GetWidth() + 1);
        if (content->ContentSize.x > content->InnerRect.GetWidth() + 1)
            printf("Display overflow at %.0fx%.0f: content %.1f, inner %.1f, layout button text %.1f\n",
                size.x, size.y, content->ContentSize.x, content->InnerRect.GetWidth(),
                ImGui::CalcTextSize("Adjust panel positions").x);
        CHECK(content->ContentSize.x <= content->InnerRect.GetWidth() + 1);
        if (screenshot && size.x == 1280)
        {
            const auto file = std::string(screenshot) + ".settings-display.bmp";
            SaveFrontendScreenshot(file.c_str(), false, false, true);
        }

        for (const char* section : {"ui-layout.json", "hosting"})
        {
            SelectSettingsSection(window, section);
            DrawLayout();
            DrawLayout();
            if (content->ContentSize.x > content->InnerRect.GetWidth() + 1)
                printf("%s overflow at %.0fx%.0f: content %.1f, inner %.1f\n",
                    section, size.x, size.y, content->ContentSize.x, content->InnerRect.GetWidth());
            CHECK(content->ContentSize.x <= content->InnerRect.GetWidth() + 1);
        }
        constexpr const char* name = "destroyer-upgrades.json";
        const ImGuiID page = SettingsTabId(window, name);
        SelectSettingsSection(window, name);
        CHECK(navigation->NavRectRel[ImGuiNavLayer_Main].GetHeight() >= 24);
        DrawLayout();
        auto* fields = SettingsChild(window, page, "Settings fields");
        const ImGuiID orbital = ImHashStr("section", 0, fields->GetID("orbital"));
        if (!fields->StateStorage.GetInt(orbital, 0)) ActivateSettingsId(fields, orbital);
        DrawLayout();
        auto* toolbar = SettingsChild(window, page, "Settings toolbar");
        CHECK(toolbar->ContentSize.x <= toolbar->InnerRect.GetWidth() + 1);
        CHECK(fields->ContentSize.x <= fields->InnerRect.GetWidth() + 1);
        if (screenshot && size.x == 1280)
        {
            const auto file = std::string(screenshot) + ".settings-config.bmp";
            SaveFrontendScreenshot(file.c_str(), false, false, true);
        }
        const float navigationHeight = navigation->ContentSize.y;
        const ImGuiID cooldown = ImHashStr("##value", 0, ImHashStr("cooldown_percent", 0, orbital));
        ActivateScrolledInput(fields, cooldown);
        ImGui::GetIO().AddInputCharactersUTF8("-42");
        DrawLayout();
        DrawLayout();
        CHECK(ConfigHasUnsavedChanges() && navigation->ContentSize.y == navigationHeight);
        if (size.x == 800)
        {
            const auto dirtyText = DrawSettingsText();
            const auto start = dirtyText.find("Destroyer");
            const auto marker = dirtyText.find('*', start);
            const auto next = dirtyText.find("Equipment", start);
            CHECK(start != std::string::npos && marker != std::string::npos && next != std::string::npos && marker < next);
            const auto last = dirtyText.find_last_not_of(" \t", marker - 1);
            CHECK(last != std::string::npos && dirtyText[last] != '\r' && dirtyText[last] != '\n');
        }

        for (const char* section : {"equipment-upgrades.json", "exchange-rates.json", "helldiver-upgrades.json",
                 "kill-rewards.json", "modded-content.json", "prices.json", "stratagem-upgrades.json"})
        {
            const ImGuiID sectionPage = SettingsTabId(window, section);
            SelectSettingsSection(window, section);
            DrawLayout();
            CHECK(content->Scroll.y == 0);
            DrawLayout();
            auto* sectionFields = SettingsChild(window, sectionPage, "Settings fields");
            auto* sectionToolbar = SettingsChild(window, sectionPage, "Settings toolbar");
            ImGuiID equipmentDescription = 0;
            if (!strcmp(section, "equipment-upgrades.json"))
            {
                const auto row = [](ImGuiID parent) {
                    constexpr int index = 0;
                    return ImHashStr("row", 0, ImHashData(&index, sizeof index, parent));
                };
                const ImGuiID weapons = sectionFields->GetID("Weapon upgrades");
                const ImGuiID weapon = row(weapons);
                const ImGuiID tier = ImHashStr("super", 0, weapon);
                const ImGuiID option = row(tier);
                equipmentDescription = ImHashStr("##description", 0, option);
                for (const ImGuiID id : {weapons, weapon, tier, option, row(option)})
                    sectionFields->StateStorage.SetInt(id, 1);
                DrawLayout();
                DrawLayout();
            }
            if (!strcmp(section, "stratagem-upgrades.json"))
            {
                ImGuiID node = sectionFields->ID;
                for (const char* key : {"elite", "effects", "EXO-49 Emancipator Exosuit", "up_armored"})
                {
                    node = ImHashStr("section", 0, ImHashStr(key, 0, node));
                    sectionFields->StateStorage.SetInt(node, 1);
                }
                DrawLayout();
                DrawLayout();
            }
            ImGui::SetScrollY(content, content->ScrollMax.y);
            DrawLayout();
            DrawLayout();
            CHECK(!sectionFields->SkipItems && sectionFields->Size.y >= UiPixels(140) - 1);
            if (equipmentDescription && size.x == 800)
            {
                ActivateScrolledInput(sectionFields, equipmentDescription);
                if (screenshot)
                {
                    const auto file = std::string(screenshot) + ".settings-equipment.bmp";
                    SaveFrontendScreenshot(file.c_str(), false, false, true);
                }
            }
            if (content->ContentSize.x > content->InnerRect.GetWidth() + 1 ||
                sectionFields->ContentSize.x > sectionFields->InnerRect.GetWidth() + 1)
                printf("%s overflow at %.0fx%.0f: content %.1f/%.1f, fields %.1f/%.1f\n",
                    section, size.x, size.y, content->ContentSize.x, content->InnerRect.GetWidth(),
                    sectionFields->ContentSize.x, sectionFields->InnerRect.GetWidth());
            CHECK(content->ContentSize.x <= content->InnerRect.GetWidth() + 1);
            CHECK(sectionToolbar->ContentSize.x <= sectionToolbar->InnerRect.GetWidth() + 1);
            CHECK(sectionFields->ContentSize.x <= sectionFields->InnerRect.GetWidth() + 1);
        }
        PressSettingsEscape();
        CHECK(menuScreen == MenuScreen::Closed && !modalShown);
    }
    io.DisplaySize = original;
    CHECK(hfjson::WriteAtomically(path, oldSettings));
    panelPositionsLoaded = false;
    LoadPanelPositions();
}

static void SaveCheckoutTabScreenshot(const char* base, const char* suffix, bool expectGameIcons)
{
    if (!base) return;
    const std::string path = std::string(base) + suffix;
    SaveFrontendScreenshot(path.c_str(), expectGameIcons);
}

static ImGuiWindow* CheckoutWindow()
{
    ImGuiWindow* window = ImGui::FindWindowByName("Spend My Resources");
    CHECK(window);
    return window;
}

static ImGuiWindow* PanelWindow()
{
    ImGuiWindow* window = CheckoutWindow();
    CHECK(window->DC.ChildWindows.Size == 1);
    return window->DC.ChildWindows[0];
}

static ImRect PressModalButton(ImGuiWindow* window, const char* label, int tier = -1, int type = -1)
{
    ImGui::GetIO().DeltaTime = 1.0f / 60;
    ImGui::NewFrame();
    GImGui->NavWindow = window;
    const ImGuiID tierId = type < 0 ? window->GetID(tier) : ImHashData(&tier, sizeof tier, window->GetID(type));
    GImGui->NavId = GImGui->NavActivateId = GImGui->NavActivateDownId =
        tier < 0 ? window->GetID(label) : ImHashStr(label, 0, tierId);
    GImGui->NavInputSource = ImGuiInputSource_Keyboard;
    editorapp::Modal(nullptr, 1280, 720, 1.0f / 60);
    ImGui::Render();
    return window->NavRectRel[ImGuiNavLayer_Main];
}

static ImRect PressModalButton(const char* label, bool inPanel = false, int tier = -1)
{
    return PressModalButton(inPanel ? PanelWindow() : CheckoutWindow(), label, tier);
}

static void ToggleUpgradeStats(int equipmentTier = -1)
{
    ImGuiWindow* panel = PanelWindow();
    CHECK(equipmentTier >= 0 || panel->DC.ChildWindows.Size == 1);
    PressModalButton(equipmentTier >= 0 ? panel : panel->DC.ChildWindows[0], "###UpgradeStats", equipmentTier);
}

static ImRect PressExchangeButton(const char* label, const char* scope = nullptr)
{
    ImGuiWindow* root = ImGui::FindWindowByName("Spend My Resources - Currency Exchange");
    ImGuiWindow* window = SettingsPane(root, "Exchange trade");
    BeginFrontendFrame();
    const ImGuiID id = scope ? ImHashStr(label, 0, window->GetID(scope)) : window->GetID(label);
    GImGui->NavWindow = window;
    GImGui->NavId = GImGui->NavActivateId = GImGui->NavActivateDownId = id;
    GImGui->NavInputSource = ImGuiInputSource_Keyboard;
    const ImVec2 size = ImGui::GetIO().DisplaySize;
    editorapp::Frame(nullptr, size.x, size.y, 1.0f / 60);
    ImGui::Render();
    return window->NavRectRel[ImGuiNavLayer_Main];
}

static std::string ExchangeText()
{
    BeginFrontendFrame();
    ImGui::LogToBuffer();
    const ImVec2 size = ImGui::GetIO().DisplaySize;
    editorapp::Frame(nullptr, size.x, size.y, 1.0f / 60);
    const std::string text = GImGui->LogBuffer.c_str();
    ImGui::LogFinish();
    ImGui::Render();
    return text;
}

static void CheckExchangeText(const char* first, const char* second = nullptr, const char* third = nullptr)
{
    const std::string text = ExchangeText();
    for (const char* expected : {first, second, third})
    {
        if (!expected) continue;
        if (text.find(expected) == std::string::npos)
            printf("Missing exchange text: %s\nDisplayed:\n%s\n", expected, text.c_str());
        CHECK(text.find(expected) != std::string::npos);
    }
}

static void DrawExchange()
{
    BeginFrontendFrame();
    const ImVec2 size = ImGui::GetIO().DisplaySize;
    editorapp::Frame(nullptr, size.x, size.y, 1.0f / 60);
    ImGui::Render();
}

static void ReplaceExchangeBatches(const char* value)
{
    auto* root = ImGui::FindWindowByName("Spend My Resources - Currency Exchange");
    auto* trade = SettingsPane(root, "Exchange trade");
    const ImGuiID input = ImHashStr("", 0, trade->GetID("###exchange-batches"));
    ActivateSettingsId(trade, input);
    CHECK(ImGui::GetActiveID() == input);
    auto& io = ImGui::GetIO();
    io.AddKeyEvent(ImGuiMod_Ctrl, true);
    io.AddKeyEvent(ImGuiKey_A, true);
    DrawExchange();
    io.AddKeyEvent(ImGuiKey_A, false);
    io.AddKeyEvent(ImGuiMod_Ctrl, false);
    DrawExchange();
    io.AddInputCharactersUTF8(value);
    DrawExchange();
}

static void CheckMenuNavigation()
{
    using namespace editorapp;
    CHECK(menuScreen == MenuScreen::Closed && !modalShown);
    Opened();
    CHECK(menuScreen == MenuScreen::Home && modalShown && !NoticeShown());
    DrawLayout();
    ImGuiWindow* home = ImGui::FindWindowByName("Spend My Resources - Main Menu");
    CHECK(home && home->Active);
    const ImVec2 menuSize = home->Size, menuPos = home->Pos;
    ActivateLayoutItem(home, "Currency Exchange");
    const ImRect exchangeOption = home->NavRectRel[ImGuiNavLayer_Main];
    CHECK(menuScreen == MenuScreen::Exchange && modalShown);
    DrawExchange();
    ImGuiWindow* exchange = ImGui::FindWindowByName("Spend My Resources - Currency Exchange");
    CHECK(exchange && exchange->Active && exchange->Size.x == menuSize.x && exchange->Size.y == menuSize.y &&
        exchange->Pos.x == menuPos.x && exchange->Pos.y == menuPos.y);
    PressEscape();
    CHECK(menuScreen == MenuScreen::Home && modalShown);
    DrawLayout();
    ActivateLayoutItem(home, "Settings");
    const ImRect settingsOption = home->NavRectRel[ImGuiNavLayer_Main];
    CHECK(settingsOption.Min.y > exchangeOption.Max.y && menuScreen == MenuScreen::Config);
    DrawLayout();
    ImGuiWindow* settings = ImGui::FindWindowByName("Spend My Resources - Settings");
    CHECK(settings && settings->Active && settings->Size.x == menuSize.x && settings->Size.y == menuSize.y);
    ActivateLayoutItem(settings, "Back");
    CHECK(menuScreen == MenuScreen::Home && modalShown);
    DrawLayout();
    ActivateLayoutItem(home, "Settings");
    PressEscape();
    CHECK(menuScreen == MenuScreen::Home && modalShown);
    PressEscape();
    CHECK(menuScreen == MenuScreen::Closed && !modalShown);

    fixtureState = HF_STATE_MISSION;
    CHECK(CanOpenOverlay(&fixtureApi, nullptr));
    OpenMenuPage("Currency Exchange");
    DrawExchange();
    const int trades = exchangeCalls;
    PressExchangeButton("Exchange");
    CHECK(exchangeCalls == trades);
    PressEscape();
    CHECK(menuScreen == MenuScreen::Home && modalShown);
    PressEscape();
    CHECK(menuScreen == MenuScreen::Closed && !modalShown);
    fixtureState = HF_STATE_SHIP;
}

static void CheckHostSharing()
{
    using namespace editorapp;
    ToggleSettingsFixture();
    DrawLayout();
    ImGuiWindow* settings = ImGui::FindWindowByName("Spend My Resources - Settings");
    CHECK(settings && settings->Active && !sharingEnabled);
    SelectSettingsSection(settings, "hosting");
    ActivateLayoutItem(SettingsContent(settings), "###host-sharing");
    CHECK(sharingEnabled);
    panelPositionsLoaded = false;
    LoadPanelPositions();
    CHECK(sharingEnabled);
    ActivateLayoutItem(SettingsContent(settings), "###host-sharing");
    CHECK(!sharingEnabled);
    panelPositionsLoaded = false;
    LoadPanelPositions();
    CHECK(!sharingEnabled);
    PressSettingsEscape();
}

static void CheckUiScale()
{
    using namespace editorapp;
    ToggleSettingsFixture();
    DrawLayout();
    ImGuiWindow* settings = ImGui::FindWindowByName("Spend My Resources - Settings");
    CHECK(settings && settings->Active);
    const ImFont* baseFont = ImGui::GetIO().FontDefault;
    CHECK(baseFont && settings->FontRefSize == 14.0f);
    const float baseSpacing = ImGui::GetStyle().ItemSpacing.x;
    auto* content = SettingsContent(settings);
    CHECK(std::any_of(content->DrawList->VtxBuffer.begin(), content->DrawList->VtxBuffer.end(),
        [](const ImDrawVert& vertex) { return vertex.col == kAccentText; }));

    ActivateLayoutItem(content, "+5%##UiSize");
    DrawLayout();
    CHECK(ImGui::GetIO().FontDefault == baseFont && settings->FontRefSize == 14.0f);
    AdjustPanels();
    DrawLayout();
    ImGuiWindow* layout = ImGui::FindWindowByName("UI panel layout");
    const ImGuiWindow* preview = ImGui::FindWindowByName("###layout-checkout");
    CHECK(preview && std::abs(preview->Size.x - 588) <= 1 &&
        std::abs(preview->Size.y - CheckoutSize(1280, 720).y) <= 1);
    ActivateLayoutItem(layout, "+5%##UiSize");
    DrawLayout();
    CHECK(ImGui::GetIO().FontDefault->FontSize == 15.0f && std::abs(preview->Size.x - 616) <= 1);
    for (float pixels : {15, 16, 17, 17, 18, 19, 19, 20})
    {
        ActivateLayoutItem(layout, "+5%##UiSize");
        DrawLayout();
        CHECK(preview->FontRefSize == pixels && ImGui::GetIO().FontDefault->FontSize == pixels);
    }
    CHECK(std::abs(preview->Size.x - 840) <= 1 && preview->Pos.y + preview->Size.y <= 720);
    CHECK(ImGui::GetIO().FontGlobalScale == 1 && ImGui::GetStyle().ItemSpacing.x == baseSpacing);
    PressSettingsEscape();
    PressSettingsEscape();

    const std::wstring path = panelPositionsPath;
    std::string text, why;
    hfjson::Value saved;
    CHECK(hfjson::ReadFile(path, &text, &why) && hfjson::Parse(text, &saved, &why));
    CHECK(saved.GetNumber("scale_percent", 0) == 150 && !saved.Find("exchange") && saved.Find("auto_stim"));
    panelPositionsLoaded = false;
    LoadPanelPositions();
    OpenMenuPage("Currency Exchange");
    for (int i = 0; i < 3; ++i) DrawExchange();
    const ImGuiWindow* exchange = ImGui::FindWindowByName("Spend My Resources - Currency Exchange");
    CHECK(exchange && exchange->Active && exchange->FontRefSize == 20.0f);
    CHECK(exchange->Pos.x + exchange->Size.x <= 1280 && exchange->Pos.y + exchange->Size.y <= 720);
    Closed();

    ToggleSettingsFixture();
    DrawLayout();
    ActivateLayoutItem(SettingsContent(settings), "Reset##UiSize");
    DrawLayout();
    CHECK(UiScale() == 1.2f && settings->FontRefSize == 16.0f);
    ActivateLayoutItem(SettingsContent(settings), "-5%##UiSize");
    DrawLayout();
    CHECK(UiScale() == 1.15f && settings->FontRefSize == 15.0f);
    for (int i = 0; i < 7; ++i) ActivateLayoutItem(SettingsContent(settings), "-5%##UiSize");
    DrawLayout();
    CHECK(UiScale() == 0.8f && settings->FontRefSize == 11.0f);

    panelPositionsPath.clear();
    fixtureLog.clear();
    ActivateLayoutItem(SettingsContent(settings), "+5%##UiSize");
    DrawLayout();
    CHECK(UiScale() == 0.8f && settings->FontRefSize == 11.0f &&
        fixtureLog.find("LOCALAPPDATA is unavailable") != std::string::npos);
    panelPositionsPath = path;
    ToggleSettingsFixture();

    saved.At("scale_percent") = hfjson::Value::MakeNumber(103, true);
    CHECK(hfjson::WriteAtomically(path, hfjson::Write(saved)));
    panelPositionsLoaded = false;
    LoadPanelPositions();
    CHECK(UiScale() == 1.2f && fixtureLog.find("UI size is invalid") != std::string::npos);
}

static void EnterFontSize(ImGuiWindow* settings, const char* text)
{
    auto* content = SettingsContent(settings);
    ActivateLayoutItem(content, "Font size (px)");
    CHECK(ImGui::GetActiveID() == content->GetID("Font size (px)"));
    ImGuiIO& io = ImGui::GetIO();
    const ImFont* before = io.FontDefault;
    io.AddInputCharactersUTF8(text);
    DrawLayout();
    CHECK(io.FontDefault == before);
    io.AddKeyEvent(ImGuiKey_Enter, true);
    DrawLayout();
    io.AddKeyEvent(ImGuiKey_Enter, false);
    DrawLayout();
}

static void CheckUiFontSize(ImGuiWindow* settings)
{
    using namespace editorapp;
    ActivateLayoutItem(SettingsContent(settings), "Match UI size");
    const ImVec2 windowSize = settings->Size;
    const float scale = UiScale();
    EnterFontSize(settings, "8");
    CHECK(settings->FontRefSize == 8.0f && ImGui::GetIO().FontDefault->FontSize == 8.0f);
    EnterFontSize(settings, "7");
    CHECK(settings->FontRefSize == 8.0f && DrawSettingsText().find("Enter a whole number: 8-30 px.") != std::string::npos);
    EnterFontSize(settings, "30");
    CHECK(settings->FontRefSize == 30.0f && ImGui::GetIO().FontDefault->FontSize == 30.0f);
    EnterFontSize(settings, "31");
    CHECK(settings->FontRefSize == 30.0f);
    CHECK(UiScale() == scale && settings->Size.x == windowSize.x && settings->Size.y == windowSize.y);

    const std::wstring path = panelPositionsPath;
    panelPositionsPath.clear();
    EnterFontSize(settings, "20");
    CHECK(settings->FontRefSize == 30.0f && DrawSettingsText().find("Could not save font size.") != std::string::npos);
    panelPositionsPath = path;
}

static void CheckUiFont()
{
    using namespace editorapp;
    ToggleSettingsFixture();
    DrawLayout();
    ImGuiWindow* settings = ImGui::FindWindowByName("Spend My Resources - Settings");
    CHECK(settings->FontRefSize == 16.0f);
    CheckUiFontSize(settings);

    wchar_t windows[MAX_PATH];
    const UINT length = GetWindowsDirectoryW(windows, MAX_PATH);
    CHECK(length > 0 && length < MAX_PATH);
    const std::wstring fonts = std::wstring(windows, length) + L"\\Fonts\\";
    const char* chosen = "ProggyClean";
    for (size_t i = 1; i < IM_ARRAYSIZE(kUiFonts); ++i)
    {
        const auto& option = kUiFonts[i];
        if (GetFileAttributesW((fonts + option.file).c_str()) == INVALID_FILE_ATTRIBUTES) continue;
        ActivateLayoutItem(SettingsContent(settings), "Font");
        ActivateLayoutItem(ImGui::FindWindowByName("##Combo_00"), option.label);
        DrawLayout();
        const ImFont* font = ImGui::GetIO().FontDefault;
        CHECK(font && font->FontSize == 30.0f && strcmp(font->GetDebugName(), option.label) == 0);
        chosen = option.label;
    }

    ActivateLayoutItem(SettingsContent(settings), "+5%##UiSize");
    DrawLayout();
    CHECK(UiScale() == 1.25f && settings->FontRefSize == 30.0f);
    const std::wstring path = panelPositionsPath;
    std::string text, why;
    hfjson::Value saved;
    CHECK(hfjson::ReadFile(path, &text, &why) && hfjson::Parse(text, &saved, &why));
    CHECK(saved.GetString("font", "") == chosen && saved.GetNumber("scale_percent", 0) == 125 &&
        saved.GetNumber("font_size_px", 0) == 30 && saved.Find("exchange_key") && !saved.Find("exchange"));

    panelPositionsLoaded = false;
    LoadPanelPositions();
    DrawLayout();
    CHECK(settings->FontRefSize == 30.0f);
    if (strcmp(chosen, "ProggyClean") != 0)
        CHECK(strcmp(ImGui::GetIO().FontDefault->GetDebugName(), chosen) == 0);

    ActivateLayoutItem(SettingsContent(settings), "Match UI size");
    DrawLayout();
    CHECK(UiScale() == 1.25f && settings->FontRefSize == 17.0f);
    CHECK(hfjson::ReadFile(path, &text, &why) && hfjson::Parse(text, &saved, &why));
    CHECK(!saved.Find("font_size_px"));

    saved.At("font") = hfjson::Value::MakeString("Not a supported font");
    saved.At("font_size_px") = hfjson::Value::MakeNumber(14.5, false);
    CHECK(hfjson::WriteAtomically(path, hfjson::Write(saved)));
    panelPositionsLoaded = false;
    fixtureLog.clear();
    LoadPanelPositions();
    DrawLayout();
    CHECK(strcmp(kUiFonts[UiFontIndex()].label, "Verdana") == 0 && UiScale() == 1.25f &&
        fixtureLog.find("UI font is invalid") != std::string::npos);
    CHECK(settings->FontRefSize == 23.0f && fixtureLog.find("font size is invalid") != std::string::npos);
    ToggleSettingsFixture();
}

static void CheckExchangeControls(const char* screenshot)
{
    ImGuiWindow* root = ImGui::FindWindowByName("Spend My Resources - Currency Exchange");
    ImGuiWindow* window = SettingsPane(root, "Exchange trade");
    CheckExchangeText("Give: Requisition slips", "Receive: Common samples", "Rate per batch:");
    CheckExchangeText("Rate per batch: 50 Requisition slips = 1 Common sample", "You receive: 1 Common sample");
    CheckExchangeText("Wallet balances:", "Requisition slips", "Forge Credits");
    const ImGuiID batches = ImHashStr("", 0, window->GetID("###exchange-batches"));
    ActivateSettingsId(window, batches);
    CHECK(ImGui::GetActiveID() == batches);
    auto& io = ImGui::GetIO();
    for (ImGuiKey key : {ImGuiKey_End, ImGuiKey_Backspace})
    {
        io.AddKeyEvent(key, true);
        DrawExchange();
        io.AddKeyEvent(key, false);
        DrawExchange();
    }
    io.AddInputCharacter('2');
    DrawExchange();
    CheckExchangeText("You give: 100 Requisition slips", "You receive: 2 Common samples");
    io.AddKeyEvent(ImGuiKey_Backspace, true);
    DrawExchange();
    io.AddKeyEvent(ImGuiKey_Backspace, false);
    io.AddInputCharacter('1');
    DrawExchange();
    io.AddKeyEvent(ImGuiKey_Enter, true);
    DrawExchange();
    io.AddKeyEvent(ImGuiKey_Enter, false);
    DrawExchange();
    if (screenshot)
    {
        GImGui->NavId = 0;
        const std::string path = std::string(screenshot) + ".exchange.bmp";
        SaveFrontendScreenshot(path.c_str(), false, true);
    }
    PressExchangeButton("Exchange");
    CHECK(exchangeCalls == 1 && exchangeFrom == REQUISITION_SLIPS &&
        exchangeTo == COMMON_SAMPLES && exchangeBatches == 1);

    ImRect give[CURRENCY_COUNT], receive[CURRENCY_COUNT];
    for (int i = 0; i < static_cast<int>(CURRENCY_COUNT); ++i)
    {
        char label[32];
        snprintf(label, sizeof label, "##exchange-give-%d", i);
        give[i] = PressExchangeButton(label);
    }
    for (int i = 0; i < static_cast<int>(CURRENCY_COUNT); ++i)
    {
        char label[32];
        snprintf(label, sizeof label, "##exchange-receive-%d", i);
        receive[i] = PressExchangeButton(label);
        CHECK(receive[i].Min.x == give[i].Min.x && receive[i].Min.y > give[i].Max.y);
        if (i)
        {
            CHECK(give[i].Min.y == give[0].Min.y && give[i - 1].Max.x < give[i].Min.x);
            CHECK(receive[i].Min.y == receive[0].Min.y && receive[i - 1].Max.x < receive[i].Min.x);
        }
    }
    const float arrowX = (give[0].Min.x + give[CURRENCY_COUNT - 1].Max.x) / 2 + window->Pos.x;
    const float arrowTop = give[0].Max.y + window->Pos.y, arrowBottom = receive[0].Min.y + window->Pos.y;
    bool arrowDrawn = false;
    for (const ImDrawVert& vertex : window->DrawList->VtxBuffer)
        if (vertex.col == editorapp::kAccent && std::abs(vertex.pos.x - arrowX) <= 7 &&
            vertex.pos.y > arrowTop && vertex.pos.y < arrowBottom)
            arrowDrawn = true;
    CHECK(arrowDrawn);
    CheckExchangeText("Give: Forge Credits", "Receive: Forge Credits", "Choose different currencies.");
    PressExchangeButton("Exchange");
    CHECK(exchangeCalls == 1);

    exchangeAmounts[COMMON_SAMPLES] = 100;
    PressExchangeButton("##exchange-give-1");
    CheckExchangeText("Give: Common samples", "Receive: Forge Credits", "Rate per batch:");
    PressExchangeButton("+", "###exchange-batches");
    CheckExchangeText("You give: 100 Common samples", "You receive: 2 Forge Credits");
    PressExchangeButton("Exchange");
    CHECK(exchangeCalls == 2 && exchangeFrom == COMMON_SAMPLES && exchangeTo == FORGE_CREDITS && exchangeBatches == 2);

    exchangePending = true;
    PressExchangeButton("##exchange-give-0");
    PressExchangeButton("##exchange-receive-3");
    CheckExchangeText("An exchange is being processed.");
    PressExchangeButton("Processing...");
    CHECK(exchangeCalls == 2);
    exchangePending = false;
    CheckExchangeText("Give: Common samples", "Receive: Forge Credits");
    PressExchangeButton("Exchange");
    CHECK(exchangeCalls == 3 && exchangeFrom == COMMON_SAMPLES && exchangeTo == FORGE_CREDITS && exchangeBatches == 2);

    exchangeAmounts[COMMON_SAMPLES] = 49;
    CheckExchangeText("Not enough currency.");
    PressExchangeButton("Exchange");
    CHECK(exchangeCalls == 3);
    exchangeAmounts[COMMON_SAMPLES] = 100;
    exchangeAmounts[FORGE_CREDITS] = exchangeCaps[FORGE_CREDITS];
    CheckExchangeText("This exceeds the destination cap.");
    PressExchangeButton("Exchange");
    CHECK(exchangeCalls == 3);
    exchangeAmounts[FORGE_CREDITS] = 10;
    exchangeReady = false;
    CheckExchangeText("Currency balances are unavailable.");
    PressExchangeButton("Exchange");
    CHECK(exchangeCalls == 3);
    exchangeReady = true;
    PressExchangeButton("-", "###exchange-batches");
    PressExchangeButton("-", "###exchange-batches");
    CheckExchangeText("Enter a positive number of batches.");
    PressExchangeButton("Exchange");
    CHECK(exchangeCalls == 3);
    PressExchangeButton("+", "###exchange-batches");
    ReplaceExchangeBatches("2147483647");
    CheckExchangeText("Too many batches.");
    PressExchangeButton("Exchange");
    CHECK(exchangeCalls == 3);
    ReplaceExchangeBatches("1");
    CheckExchangeText("You give: 50 Common samples");
    editorapp::Closed();
    OpenMenuPage("Currency Exchange");
    CheckExchangeText("Give: Common samples", "Receive: Forge Credits");
}

static ImRect ExchangeItemRect(ImGuiWindow* trade, ImGuiID id)
{
    BeginFrontendFrame();
    GImGui->NavWindow = trade;
    GImGui->NavId = id;
    GImGui->NavActivateId = GImGui->NavActivateDownId = GImGui->NavActivatePressedId = 0;
    const ImVec2 size = ImGui::GetIO().DisplaySize;
    editorapp::Frame(nullptr, size.x, size.y, 1.0f / 60);
    CHECK(GImGui->NavIdIsAlive);
    const ImRect local = trade->NavRectRel[ImGuiNavLayer_Main];
    ImGui::Render();
    const ImVec2 origin = trade->DC.CursorStartPos;
    return ImRect(ImVec2(local.Min.x + origin.x, local.Min.y + origin.y),
        ImVec2(local.Max.x + origin.x, local.Max.y + origin.y));
}

static ImRect ScrollExchangeItemIntoView(ImGuiWindow* trade, ImGuiID id)
{
    ImRect item = ExchangeItemRect(trade, id);
    const ImRect clip = trade->InnerClipRect;
    if (item.Min.y < clip.Min.y || item.Max.y > clip.Max.y)
    {
        const float delta = item.Min.y < clip.Min.y ? item.Min.y - clip.Min.y - 2 :
            item.Max.y - clip.Max.y + 2;
        ImGui::SetScrollY(trade, trade->Scroll.y + delta);
        item = ExchangeItemRect(trade, id);
    }
    if (item.Min.x < clip.Min.x || item.Max.x > clip.Max.x ||
        item.Min.y < clip.Min.y || item.Max.y > clip.Max.y)
        printf("Exchange item %08X: (%.1f, %.1f)-(%.1f, %.1f), clip (%.1f, %.1f)-(%.1f, %.1f), scroll %.1f/%.1f\n",
            id, item.Min.x, item.Min.y, item.Max.x, item.Max.y, clip.Min.x, clip.Min.y, clip.Max.x, clip.Max.y,
            trade->Scroll.y, trade->ScrollMax.y);
    CHECK(item.Min.x >= clip.Min.x && item.Max.x <= clip.Max.x &&
        item.Min.y >= clip.Min.y && item.Max.y <= clip.Max.y);
    return item;
}

static void ClickExchangeButton(const char* label, const char* scope = nullptr)
{
    auto* root = ImGui::FindWindowByName("Spend My Resources - Currency Exchange");
    auto* trade = SettingsPane(root, "Exchange trade");
    const ImGuiID id = scope ? ImHashStr(label, 0, trade->GetID(scope)) : trade->GetID(label);
    const ImRect item = ScrollExchangeItemIntoView(trade, id);
    ImGui::ClearActiveID();
    auto& io = ImGui::GetIO();
    io.AddMousePosEvent(item.GetCenter().x, item.GetCenter().y);
    DrawExchange();
    io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
    DrawExchange();
    io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    DrawExchange();
    io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
    DrawExchange();
}

static void CheckExchangeScrollWheel(ImGuiWindow* child)
{
    CHECK(child->ScrollMax.y > 0);
    ImGui::SetScrollY(child, 0);
    DrawExchange();
    const ImVec2 point = child->InnerClipRect.GetCenter();
    auto& io = ImGui::GetIO();
    io.AddMousePosEvent(point.x, point.y);
    DrawExchange();
    io.AddMouseWheelEvent(0, -1);
    DrawExchange();
    DrawExchange();
    CHECK(child->Scroll.y > 0);
    io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
    DrawExchange();
}

static void CheckExchangeResponsiveLayout(const char* screenshot)
{
    using namespace editorapp;
    const std::wstring path = panelPositionsPath;
    std::string savedSettings, error;
    CHECK(hfjson::ReadFile(path, &savedSettings, &error));
    CHECK(hfjson::WriteAtomically(path, "{\"version\":1,\"scale_percent\":150,\"font\":\"Verdana\",\"font_size_px\":30}"));
    panelPositionsLoaded = false;
    LoadPanelPositions();
    auto& io = ImGui::GetIO();
    const ImVec2 savedDisplaySize = io.DisplaySize;
    unsigned savedAmounts[CURRENCY_COUNT], savedCaps[CURRENCY_COUNT];
    std::copy_n(exchangeAmounts, CURRENCY_COUNT, savedAmounts);
    std::copy_n(exchangeCaps, CURRENCY_COUNT, savedCaps);
    exchangeAmounts[REQUISITION_SLIPS] = UINT32_MAX;
    exchangeCaps[REQUISITION_SLIPS] = UINT32_MAX;
    exchangeAmounts[SUPER_SAMPLES] = UINT32_MAX - 1;
    exchangeCaps[SUPER_SAMPLES] = UINT32_MAX;

    const ImVec2 sizes[] = {{480, 600}, {640, 480}, {800, 600}, {1280, 720}, {1920, 1080}};
    for (const ImVec2 size : sizes)
    {
        io.DisplaySize = size;
        DrawExchange();
        auto* root = ImGui::FindWindowByName("Spend My Resources - Currency Exchange");
        auto* trade = SettingsPane(root, "Exchange trade");
        ImGui::SetScrollY(trade, 0);
        DrawExchange();
        DrawExchange();
        ImGuiWindow* wallet = nullptr;
        const ImGuiID walletId = root->GetID("Exchange wallet");
        for (auto* candidate : GImGui->Windows)
            if (candidate->Active && candidate->ParentWindow == root && candidate->ChildId == walletId)
                wallet = candidate;
        CHECK(root->Pos.x >= 0 && root->Pos.y >= 0 &&
            root->Pos.x + root->Size.x <= size.x && root->Pos.y + root->Size.y <= size.y);
        CHECK(root->ContentSize.x <= root->InnerRect.GetWidth() + 1);
        CHECK(trade->ContentSize.x <= trade->InnerRect.GetWidth() + 1 && trade->ScrollMax.x == 0);
        if (wallet)
        {
            CHECK(wallet->Pos.x + wallet->Size.x <= trade->Pos.x);
            CHECK(wallet->ContentSize.x <= wallet->InnerRect.GetWidth() + 1 && wallet->ScrollMax.x == 0);
        }
        if (size.x <= 800)
        {
            CHECK(!wallet && trade->ScrollMax.y > 0);
            CheckExchangeScrollWheel(trade);
            ImGui::SetScrollY(trade, 0);
            DrawExchange();
        }
        if (size.x == 1920) CHECK(wallet);
        if (size.x == 480)
        {
            const ImRect first = ExchangeItemRect(trade, trade->GetID("##exchange-give-0"));
            const ImRect last = ExchangeItemRect(trade, trade->GetID("##exchange-give-4"));
            CHECK(last.Min.y > first.Max.y);
        }
        if (screenshot)
        {
            char suffix[64];
            snprintf(suffix, sizeof suffix, ".exchange-%.0f-large-top.bmp", size.x);
            const std::string file = std::string(screenshot) + suffix;
            SaveFrontendScreenshot(file.c_str(), false, true, false, false);
        }

        ClickExchangeButton("##exchange-give-0");
        CheckExchangeText("Give: Requisition slips", "Available: 4294967295");
        ClickExchangeButton("##exchange-receive-4");
        ClickExchangeButton("##exchange-receive-2");
        CheckExchangeText("Receive: Rare samples", "Current balance: 10 / 500");
        ClickExchangeButton("+", "###exchange-batches");

        const int before = exchangeCalls;
        ScrollExchangeItemIntoView(trade, trade->GetID("Exchange"));
        if (size.x <= 800) CHECK(trade->Scroll.y > 0);
        if (screenshot && size.x <= 800)
        {
            char suffix[64];
            snprintf(suffix, sizeof suffix, ".exchange-%.0f-large-review.bmp", size.x);
            const std::string file = std::string(screenshot) + suffix;
            SaveFrontendScreenshot(file.c_str(), false, true, false, false);
        }
        ClickExchangeButton("Exchange");
        CHECK(exchangeCalls == before + 1 && exchangeFrom == REQUISITION_SLIPS &&
            exchangeTo == RARE_SAMPLES && exchangeBatches == 2);
        CheckExchangeText("You give: 100 Requisition slips", "You receive: 2 Rare samples");
        ClickExchangeButton("-", "###exchange-batches");
        if (wallet && wallet->ScrollMax.y > 0)
            CheckExchangeScrollWheel(wallet);
        else if (!wallet)
        {
            ImGui::SetScrollY(trade, trade->ScrollMax.y);
            DrawExchange();
            CHECK(trade->Scroll.y > 0);
            if (screenshot && size.x == 800)
            {
                const std::string file = std::string(screenshot) + ".exchange-800-large-wallet.bmp";
                SaveFrontendScreenshot(file.c_str(), false, true, false, false);
            }
        }
    }

    std::copy_n(savedAmounts, CURRENCY_COUNT, exchangeAmounts);
    std::copy_n(savedCaps, CURRENCY_COUNT, exchangeCaps);
    io.DisplaySize = savedDisplaySize;
    CHECK(hfjson::WriteAtomically(path, savedSettings));
    panelPositionsLoaded = false;
    LoadPanelPositions();
    DrawExchange();
    ClickExchangeButton("##exchange-give-1");
    ClickExchangeButton("##exchange-receive-4");
    CheckExchangeText("Give: Common samples", "Receive: Forge Credits");
}

static ImVec2 DrawnUnderlineStart(const ImGuiWindow& window)
{
    ImVec2 start(FLT_MAX, 0);
    for (const ImDrawVert& vertex : window.DrawList->VtxBuffer)
        if (vertex.col == editorapp::kAccent && vertex.pos.x < start.x)
            start = vertex.pos;
    CHECK(start.x != FLT_MAX);
    return start;
}

static unsigned DrawnHoverAlpha(const ImGuiWindow& window)
{
    unsigned strongest = 0;
    for (const ImDrawVert& vertex : window.DrawList->VtxBuffer)
        if (vertex.col != editorapp::kAccent &&
            (vertex.col & ~IM_COL32_A_MASK) == (editorapp::kAccent & ~IM_COL32_A_MASK))
        {
            const unsigned alpha = vertex.col >> IM_COL32_A_SHIFT;
            if (alpha > strongest) strongest = alpha;
        }
    return strongest;
}

static void CheckAnimatedTabs()
{
    const ImGuiWindow& window = *CheckoutWindow();
    const ImVec2 destroyer = DrawnUnderlineStart(window);
    auto& io = ImGui::GetIO();
    io.AddMousePosEvent(destroyer.x + 40, destroyer.y - 7);
    Draw(0.02f);
    const unsigned earlyHover = DrawnHoverAlpha(window);
    Draw(0.05f);
    const unsigned laterHover = DrawnHoverAlpha(window);
    CHECK(earlyHover > 0 && laterHover > earlyHover);
    io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
    Draw(0.02f);
    CHECK(DrawnHoverAlpha(window) > 0 && DrawnHoverAlpha(window) < laterHover);
    Draw(0.20f);
    CHECK(DrawnHoverAlpha(window) == 0);

    PressModalButton("Purchase##tab");
    CHECK(editorapp::checkoutPanel == editorapp::CheckoutPanel::Purchase);
    const ImVec2 moving = DrawnUnderlineStart(window);
    Draw(0.20f);
    const ImVec2 purchase = DrawnUnderlineStart(window);
    CHECK(destroyer.x < moving.x && moving.x < purchase.x);
    CHECK(destroyer.y == moving.y && moving.y == purchase.y);
    CHECK(!purchaseCalls && !continueCalls && modalShown);
    PressModalButton("Destroyer");
    Draw(0.20f);
    CHECK(DrawnUnderlineStart(window).x == destroyer.x);
    Draw();
}


static ImRect PressExtraTile(uint32_t type)
{
    ImGuiWindow* panel = PanelWindow();
    CHECK(panel->DC.ChildWindows.Size == 1);
    ImGuiWindow* description = panel->DC.ChildWindows[0];
    CHECK(description->DC.ChildWindows.Size == 1);
    ImGuiWindow* grid = description->DC.ChildWindows[0];
    const ImGuiID id = ImHashStr("##Stratagem", 0, grid->GetID(static_cast<int>(type)));
    ImGui::NewFrame();
    GImGui->NavWindow = grid;
    GImGui->NavId = GImGui->NavActivateId = GImGui->NavActivateDownId = id;
    GImGui->NavInputSource = ImGuiInputSource_Keyboard;
    editorapp::Modal(nullptr, 1280, 720, 1.0f / 60);
    ImGui::Render();
    CHECK(editorapp::destroyerExtra == type);
    return grid->NavRectRel[ImGuiNavLayer_Main];
}

static ImRect PressHelldiverPerk(SmrHelldiverTier tier, SmrHelldiverPerk perk)
{
    ImGuiWindow* panel = PanelWindow();
    const ImGuiID tierId = ImHashData(&tier, sizeof(int), panel->GetID("Helldiver tiers"));
    const int perkIndex = perk;
    const ImGuiID id = perk == SMR_PERK_NONE ? ImHashStr(" X ##Clear helldiver", 0, tierId) :
        ImHashStr("##Perk", 0, ImHashData(&perkIndex, sizeof perkIndex, tierId));
    ImGui::NewFrame();
    GImGui->NavWindow = panel;
    GImGui->NavId = GImGui->NavActivateId = GImGui->NavActivateDownId = id;
    GImGui->NavInputSource = ImGuiInputSource_Keyboard;
    editorapp::Modal(nullptr, 1280, 720, 1.0f / 60);
    ImGui::Render();
    ImRect rect = panel->NavRectRel[ImGuiNavLayer_Main];
    rect.Translate(panel->Pos);
    return rect;
}

static void CheckModalText(const char* text, const char* second = nullptr, const char* third = nullptr,
    const char* absent = nullptr);

static void CheckUpgradeTileSize(const ImRect& tile, float destroyerSide)
{
    CHECK(std::abs(tile.GetWidth() - destroyerSide) < 0.01f && std::abs(tile.GetHeight() - destroyerSide) < 0.01f);
}

static void CheckHelldiverTab(const char* screenshot, bool expectGameIcons, float destroyerSide)
{
    CHECK(strcmp(editorapp::kPerkIcons[SMR_PERK_PRIMARY_TRADEOFF].sprite, "P-2 Peacemaker") == 0 &&
        strcmp(editorapp::kPerkIcons[SMR_PERK_SECONDARY_TRADEOFF].sprite, "AR-23 Liberator") == 0);
    PressModalButton("Helldiver");
    CHECK(editorapp::checkoutPanel == editorapp::CheckoutPanel::Helldiver);
    Draw(0.20f);
    CheckModalText("Primary Ammo Trade-off", "Show Stats", "Cost:", "Primary ammo: -50%");
    ToggleUpgradeStats();
    CheckModalText("Primary ammo: -50%", "Secondary ammo: +50%", "Hide Stats");
    const ImRect primary = PressHelldiverPerk(SMR_TIER_PLUS, SMR_PERK_PRIMARY_TRADEOFF);
    CheckUpgradeTileSize(primary, destroyerSide);
    const ImRect secondary = PressHelldiverPerk(SMR_TIER_PLUS, SMR_PERK_SECONDARY_TRADEOFF);
    const ImRect grenade = PressHelldiverPerk(SMR_TIER_PLUS, SMR_PERK_GRENADE_KIT);
    CHECK(primary.Min.y == secondary.Min.y && secondary.Min.y == grenade.Min.y &&
        primary.Max.y == secondary.Max.y && secondary.Max.y == grenade.Max.y);
    const ImRect armored = PressHelldiverPerk(SMR_TIER_ELITE, SMR_PERK_ARMORED);
    PressHelldiverPerk(SMR_TIER_SUPER, SMR_PERK_AUTO_STIM);
    CheckModalText("Super: Auto-Stim", "Auto-heal at");
    CHECK(PanelWindow()->ScrollMax.y == 0);
    const ImRect medic = PressHelldiverPerk(SMR_TIER_SUPER, SMR_PERK_FIELD_MEDIC);
    CHECK(helldiver.selected[SMR_TIER_PLUS] == SMR_PERK_GRENADE_KIT && helldiver.selected[SMR_TIER_SUPER] == SMR_PERK_FIELD_MEDIC &&
        helldiver.selected[SMR_TIER_ELITE] == SMR_PERK_ARMORED);
    CHECK(grenade.Min.x == armored.Min.x + 2 * (grenade.GetWidth() + ImGui::GetStyle().ItemSpacing.x));
    CHECK(armored.Min.x == medic.Min.x - grenade.GetWidth() - ImGui::GetStyle().ItemSpacing.x);
    CHECK(grenade.Max.y < armored.Min.y && armored.Max.y < medic.Min.y);
    ImGuiWindow* panel = PanelWindow();
    CHECK(panel->DC.ChildWindows.Size == 1);
    ImGuiWindow* description = panel->DC.ChildWindows[0];
    Draw();
    CHECK(description->Pos.y > medic.Max.y && panel->ScrollMax.y == 0);
    CheckModalText("Super: Field Medic", "Regenerate 2.5 HP every second.", "Armor rating: -10%");
    PressHelldiverPerk(SMR_TIER_SUPER, SMR_PERK_HELLNAUT);
    CHECK(helldiver.selected[SMR_TIER_SUPER] == SMR_PERK_HELLNAUT);
    CheckModalText("Super: Hellnaut", "Armor level: 2");
    PressHelldiverPerk(SMR_TIER_SUPER, SMR_PERK_FIELD_MEDIC);
    CHECK(helldiver.selected[SMR_TIER_SUPER] == SMR_PERK_FIELD_MEDIC);
    auto& io = ImGui::GetIO();
    io.AddMousePosEvent(grenade.GetCenter().x, grenade.GetCenter().y);
    CheckModalText("Plus: Grenade Kit", "Throwables: -50%", "Cost:");
    CHECK(helldiver.selected[SMR_TIER_SUPER] == SMR_PERK_FIELD_MEDIC &&
        editorapp::helldiverSelection == SMR_PERK_FIELD_MEDIC);
    io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
    CheckModalText("Super: Field Medic", "Movement speed: -10%");
    ToggleUpgradeStats();
    CheckModalText("Super: Field Medic", "Show Stats", "Cost:", "Movement speed: -10%");
    if (screenshot)
    {
        GImGui->NavId = 0;
        SaveCheckoutTabScreenshot(screenshot, ".helldiver.bmp", expectGameIcons);
    }
    PressModalButton("Review purchase");
    CHECK(editorapp::checkoutPanel == editorapp::CheckoutPanel::Purchase && !purchaseCalls);
    CheckModalText("Plus: Grenade Kit", "Elite: Armored", "Super: Field Medic");
    PressModalButton("Helldiver");
    CheckModalText("Super: Field Medic");
    PressHelldiverPerk(SMR_TIER_ELITE, SMR_PERK_NONE);
    CHECK(!helldiver.selected[SMR_TIER_ELITE] && helldiver.selected[SMR_TIER_PLUS] == SMR_PERK_GRENADE_KIT &&
        helldiver.selected[SMR_TIER_SUPER] == SMR_PERK_FIELD_MEDIC);
    PressHelldiverPerk(SMR_TIER_PLUS, SMR_PERK_PRIMARY_TRADEOFF);
    CHECK(helldiver.selected[SMR_TIER_PLUS] == SMR_PERK_PRIMARY_TRADEOFF);
    PressHelldiverPerk(SMR_TIER_PLUS, SMR_PERK_PRIMARY_TRADEOFF);
    CHECK(!helldiver.selected[SMR_TIER_PLUS]);
    transactionPending = 1;
    PressHelldiverPerk(SMR_TIER_SUPER, SMR_PERK_AUTO_STIM);
    PressHelldiverPerk(SMR_TIER_SUPER, SMR_PERK_NONE);
    CHECK(helldiver.selected[SMR_TIER_SUPER] == SMR_PERK_FIELD_MEDIC);
    transactionPending = 0;
    helldiver.available[SMR_TIER_PLUS] = 0;
    PressHelldiverPerk(SMR_TIER_PLUS, SMR_PERK_GRENADE_KIT);
    CHECK(!helldiver.selected[SMR_TIER_PLUS]);
    io.AddMousePosEvent(grenade.GetCenter().x, grenade.GetCenter().y);
    CheckModalText("Plus: Grenade Kit", "Upgrade selection unavailable.");
    io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
    helldiver.available[SMR_TIER_PLUS] = 1;
    helldiver.purchased[SMR_TIER_SUPER] = SMR_PERK_FIELD_MEDIC;
    PressHelldiverPerk(SMR_TIER_SUPER, SMR_PERK_AUTO_STIM);
    PressHelldiverPerk(SMR_TIER_SUPER, SMR_PERK_NONE);
    CHECK(helldiver.selected[SMR_TIER_SUPER] == SMR_PERK_FIELD_MEDIC &&
        helldiver.purchased[SMR_TIER_SUPER] == SMR_PERK_FIELD_MEDIC);
    io.AddMousePosEvent(medic.GetCenter().x, medic.GetCenter().y);
    CheckModalText("Field Medic already purchased for your next mission.");
    io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
    helldiver.purchased[SMR_TIER_SUPER] = SMR_PERK_NONE;
    helldiverConfigAvailable = false;
    PressHelldiverPerk(SMR_TIER_PLUS, SMR_PERK_PRIMARY_TRADEOFF);
    CHECK(!helldiver.selected[SMR_TIER_PLUS]);
    CheckModalText("Helldiver upgrades disabled: check helldiver-upgrades.json and the mod log.");
    helldiverConfigAvailable = true;
    PressHelldiverPerk(SMR_TIER_SUPER, SMR_PERK_NONE);
    CHECK(!helldiver.selected[SMR_TIER_SUPER] && editorapp::checkoutPanel == editorapp::CheckoutPanel::Helldiver);
    PressModalButton("Destroyer");
    Draw(0.20f);
    CheckModalText("Orbital Upgrade", "Show Stats", "Cost:", "Equipped orbital cooldowns:");
    ToggleUpgradeStats();
    CheckModalText("Equipped orbital cooldowns:", "Hide Stats", "Cost:");
    ImRect eagle = PressModalButton("##Eagle Upgrade", true);
    eagle.Translate(PanelWindow()->Pos);
    PressModalButton("##Support Upgrade", true);
    io.AddMousePosEvent(eagle.GetCenter().x, eagle.GetCenter().y);
    CheckModalText("Eagle rearm: 30 s. Call-in time: +2 s. Cooldown: 20 s.");
    CHECK(upgrade.selected == SMR_UPGRADE_SUPPORT && editorapp::destroyerSelection == 3);
    io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
    CheckModalText("Equipped support stratagems: -62.5% to cooldowns and unlimited uses.");
    ToggleUpgradeStats();
    CheckModalText("Support Upgrade", "Show Stats", "Cost:", "Equipped support stratagems:");
    PressModalButton(" X ##Clear destroyer", true);
}

static void CheckModalText(const char* text, const char* second, const char* third, const char* absent)
{
    Draw();
    ImGui::NewFrame();
    ImGui::LogToBuffer();
    editorapp::Modal(nullptr, 1280, 720, 1.0f / 60);
    for (const char* expected : {text, second, third})
    {
        if (!expected) continue;
        if (!strstr(GImGui->LogBuffer.c_str(), expected))
            printf("Missing text: %s\nDisplayed:\n%s\n", expected, GImGui->LogBuffer.c_str());
        CHECK(strstr(GImGui->LogBuffer.c_str(), expected));
    }
    if (absent) CHECK(!strstr(GImGui->LogBuffer.c_str(), absent));
    ImGui::LogFinish();
    ImGui::Render();
}

static void CheckPurchaseInvoice(const char* screenshot, bool expectGameIcons)
{
    CheckModalText("Purchase invoice", "| R-36 Eruptor | 750 |", "| MS-11 Solo Silo | 2000 |");
    CheckModalText("Restricted item access", "Mission upgrades", "Extra stratagem: Eagle Airstrike | 2000");
    SaveCheckoutTabScreenshot(screenshot, ".invoice.bmp", expectGameIcons);

    invoiceAccessRows = 12;
    Draw();
    CheckModalText("wraps within the invoice description column | Access ready |", nullptr, nullptr, "1250");
    ImGuiWindow* panel = PanelWindow();
    ImGuiWindow* window = CheckoutWindow();
    CHECK(panel->ScrollMax.y > 0 && panel->Scroll.y == 0);
    const auto purchaseRect = [window]()
    {
        BeginFrontendFrame();
        GImGui->NavWindow = window;
        GImGui->NavId = window->GetID("Purchase");
        editorapp::Modal(nullptr, 1280, 720, 1.0f / 60);
        CHECK(GImGui->NavIdIsAlive);
        ImGui::Render();
        return window->NavRectRel[ImGuiNavLayer_Main];
    };
    const ImRect before = purchaseRect();
    CHECK(before.Min.y + window->Pos.y >= panel->Pos.y + panel->Size.y);
    CHECK(before.Max.y + window->Pos.y <= window->InnerClipRect.Max.y && before.GetHeight() > 0);
    ImGui::SetScrollY(panel, panel->ScrollMax.y);
    const ImRect after = purchaseRect();
    CHECK(panel->Scroll.y == panel->ScrollMax.y);
    CHECK(after.Min.x == before.Min.x && after.Min.y == before.Min.y && !purchaseCalls);
    ImGui::SetScrollY(panel, 0);
    invoiceAccessRows = 0;
    Draw();
}

static void CheckEquipmentTab(const char* screenshot, bool expectGameIcons, float destroyerSide)
{
    PressModalButton("Equipment");
    CheckModalText("No upgrades available for your equipped weapons.");
    static EquipmentEdit fdi[] = {{HF_DAMAGE_R4_HYENA, HF_FIELD(DamageInfo, durable_damage),
        "damage.durable_damage", 654}};
    static EquipmentEdit api[] = {{HF_DAMAGE_R4_HYENA, HF_FIELD_AT(DamageInfo, armor_penetration, 0),
        "damage.armor_penetration.0", 5}};
    static SmrEquipmentChoice choices[] = {
        {"fdi", "FDI", "FDI fixture description.", fdi, 1, {0, 0, 0, 5}},
        {"api", "API", "API fixture description.", api, 1, {0, 0, 0, 9}}
    };
    static const SmrEquipmentGroup group = {HF_ITEM_R4_HYENA, "R-4 Hyena", "Super", choices, 2};
    equipment.count = 1;
    auto& row = equipment.tiers[0];
    row = {&group, 0, 0, 1};
    CheckModalText("R-4 Hyena", "FDI", "API");
    CheckModalText("FDI fixture description.", "Show Stats", "Cost:", "damage.durable_damage: 654");
    ToggleUpgradeStats(0);
    CheckModalText("damage.durable_damage: 654", "Hide Stats", "Cost:", "FDI fixture description.");
    CheckUpgradeTileSize(PressModalButton("FDI###fdi", true, 0), destroyerSide);
    PressModalButton("API###api", true, 0);
    CheckModalText("Selected for purchase: API", "damage.armor_penetration.0: 5", "9 / 0", "5 / 0");
    SaveCheckoutTabScreenshot(screenshot, ".equipment.bmp", expectGameIcons);
    PressModalButton("Review purchase");
    CheckModalText("R-4 Hyena - Super: API");
    PressModalButton("Equipment");
    PressModalButton("API###api", true, 0);
    CHECK(!row.selected);
    ToggleUpgradeStats(0);
    static EquipmentEdit aphe[] = {{HF_DAMAGE_R36_ERUPTOR, HF_FIELD(DamageInfo, standard_damage),
        "damage.standard_damage", 225}};
    static SmrEquipmentChoice eruptorChoices[] = {{"aphe", "APHE", "APHE fixture description.", aphe, 1, {0, 0, 0, 5}}};
    static const SmrEquipmentGroup eruptor = {
        HF_ITEM_R36_ERUPTOR, "R-36 Eruptor", "Super", eruptorChoices, 1
    };
    row = {&eruptor, 0, 0, 1};
    CheckModalText("R-36 Eruptor", "APHE fixture description.", "Show Stats", "damage.standard_damage: 225");
    PressModalButton("APHE###aphe", true, 0);
    CheckModalText("Selected for purchase: APHE");
    PressModalButton("Review purchase");
    CheckModalText("R-36 Eruptor - Super: APHE");
    PressModalButton("Equipment");
    PressModalButton("APHE###aphe", true, 0);
    CHECK(!row.selected);
    row = {&group, 0, 0, 1};
    equipment.configured = 0;
    CheckModalText("Equipment upgrades disabled: check equipment-upgrades.json and the mod log.");
    PressModalButton("FDI###fdi", true, 0);
    CHECK(!row.selected);
    equipment = {};
    equipment.configured = 1;
    PressModalButton("Destroyer");
    Draw(0.20f);
}

static void CheckStratagemTab(const char* screenshot, bool expectGameIcons, float destroyerSide)
{
    stratagems.configured = stratagems.available = 1;
    PressModalButton("Stratagems");
    CheckModalText("No upgrades available for your equipped stratagems.");
    stratagems.count = 1;
    stratagems.tuning.eagle_uses = 1;
    stratagems.tuning.price[SMR_TIER_ELITE][RARE_SAMPLES] = 10;
    auto& row = stratagems.rows[0];
    row.config_index = 1;
    stratagems.tuning.sample_costs[1][SMR_STRAT_EAGLE_USE] = {17, 1};
    stratagems.tuning.effects[1][SMR_STRAT_EAGLE_USE] = {{2}, 1u << SMR_STRAT_VALUE_AMOUNT};
    row.type = HF_STRATAGEM_EAGLE_AIRSTRIKE;
    row.first[SMR_TIER_ELITE] = row.last[SMR_TIER_ELITE] = SMR_STRAT_EAGLE_USE;
    row.first[SMR_TIER_SUPER] = row.last[SMR_TIER_SUPER] = SMR_STRAT_EAGLE_REPEAT;
    row.eagle_repeat_available = 1;
    CheckModalText("Elite: Extra Eagle Use", "The Eagle carries additional charges", "Show Stats", "+2 uses");
    ImGuiWindow* panel = PanelWindow();
    CHECK(panel->DC.ChildWindows.Size == 2);
    ImGuiWindow* list = panel->DC.ChildWindows[0];
    ImGuiWindow* details = panel->DC.ChildWindows[1];
    CHECK(list->Pos.y == details->Pos.y && list->Size.y == details->Size.y);
    CHECK(list->Pos.x + list->Size.x <= details->Pos.x && panel->ScrollMax.y == 0);

    ImRect eagleUse = PressModalButton(list, "USE", SMR_TIER_ELITE, row.type);
    CheckUpgradeTileSize(eagleUse, destroyerSide);
    ImRect followUp = PressModalButton(list, "2X", SMR_TIER_SUPER, row.type);
    CHECK(eagleUse.Min.x == followUp.Min.x && eagleUse.Max.y < followUp.Min.y);
    CheckModalText("Super: Follow-up Run", "after your beacon activates.");
    PressModalButton(list, "2X", SMR_TIER_SUPER, row.type);
    CHECK(!row.selected[SMR_TIER_SUPER]);
    eagleUse.Translate(list->Pos);
    auto& io = ImGui::GetIO();
    io.AddMousePosEvent(eagleUse.GetCenter().x, eagleUse.GetCenter().y);
    CheckModalText("Selected for purchase: Extra Eagle Use", "17 / 0");
    CHECK(row.selected[SMR_TIER_ELITE] == SMR_STRAT_EAGLE_USE && !row.selected[SMR_TIER_SUPER]);
    io.AddMousePosEvent(details->Pos.x + details->Size.x / 2, details->Pos.y + 6);
    Draw();
    PressModalButton(details, "###UpgradeStats");
    CheckModalText("Elite: Extra Eagle Use", "+2 uses at deployment and after each rearm", "Hide Stats",
        "The Eagle carries additional charges");
    PressModalButton(details, "###UpgradeStats");

    stratagems.count = 3;
    auto& bomb = stratagems.rows[1];
    bomb.type = HF_STRATAGEM_EAGLE_500KG_BOMB;
    bomb.first[SMR_TIER_ELITE] = bomb.last[SMR_TIER_ELITE] = SMR_STRAT_EAGLE_USE;
    bomb.first[SMR_TIER_SUPER] = bomb.last[SMR_TIER_SUPER] = SMR_STRAT_EAGLE_REPEAT;
    auto& sentry = stratagems.rows[2];
    sentry.type = HF_STRATAGEM_AG16_GATLING_SENTRY;
    sentry.first[SMR_TIER_PLUS] = sentry.last[SMR_TIER_PLUS] = SMR_STRAT_AMMO;
    sentry.first[SMR_TIER_ELITE] = sentry.last[SMR_TIER_ELITE] = SMR_STRAT_HEALTH;
    SaveCheckoutTabScreenshot(screenshot, ".stratagems.bmp", expectGameIcons);
    const ImVec2 display = io.DisplaySize;
    io.DisplaySize.y = 320;
    const auto drawShortCheckout = [&] {
        BeginFrontendFrame();
        editorapp::Modal(nullptr, display.x, io.DisplaySize.y, 1.0f / 60);
        ImGui::Render();
    };
    drawShortCheckout();
    drawShortCheckout();
    CHECK(list->ScrollMax.y > 0 && panel->ScrollMax.y == 0);
    const ImVec2 detailsPosition = details->Pos;
    ImGui::SetScrollY(list, list->ScrollMax.y);
    drawShortCheckout();
    CHECK(list->Scroll.y > 0 && details->Scroll.y == 0);
    CHECK(details->Pos.x == detailsPosition.x && details->Pos.y == detailsPosition.y);
    CHECK(editorapp::upgradeDetailViews.stratagem.type == row.type);
    io.DisplaySize = display;
    stratagems.count = 1;
    Draw();

    PressModalButton("Review purchase");
    CheckModalText("Eagle Airstrike - Elite: Extra Eagle Use");

    io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
    PressModalButton("Stratagems");
    row = {};
    row.type = HF_STRATAGEM_ORBITAL_RAILCANNON_STRIKE;
    row.first[SMR_TIER_SUPER] = row.last[SMR_TIER_SUPER] = SMR_STRAT_RAILCANNON_REPEAT;
    stratagems.tuning.effects[0][SMR_STRAT_RAILCANNON_REPEAT] = {{3250}, 1u << SMR_STRAT_VALUE_AMOUNT};
    CheckModalText("Super: Follow-up Strike", "Railcannon follow-up is unavailable.", "when your beacon activates.");
    PressModalButton(details, "###UpgradeStats");
    CheckModalText("Follow-up delay: 3.250 s after activation.", "Railcannon follow-up is unavailable.");
    PressModalButton(list, "2X", SMR_TIER_SUPER, row.type);
    CHECK(!row.selected[SMR_TIER_SUPER]);
    stratagems.railcannon_available = 1;
    PressModalButton(list, "2X", SMR_TIER_SUPER, row.type);
    CHECK(row.selected[SMR_TIER_SUPER] == SMR_STRAT_RAILCANNON_REPEAT);
    PressModalButton("Review purchase");
    CheckModalText("Orbital Railcannon Strike - Super: Follow-up Strike");

    io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
    PressModalButton("Stratagems");
    row = {};
    row.type = HF_STRATAGEM_ORBITAL_GATLING_BARRAGE;
    row.first[SMR_TIER_ELITE] = SMR_STRAT_GATLING_SLOW;
    row.last[SMR_TIER_ELITE] = SMR_STRAT_GATLING_COOLDOWN;
    CheckModalText("Elite: Reduce Fire Rate", "+50% time between shells");
    PressModalButton(list, "FR+", SMR_TIER_ELITE, row.type);
    CheckModalText("Elite: Increase Fire Rate", "-50% time between shells");
    PressModalButton(list, "CD", SMR_TIER_ELITE, row.type);
    CheckModalText("Elite: Reduce Cooldown", "-50% salvos, -50% cooldown");
    PressModalButton("Review purchase");
    CheckModalText("Orbital Gatling Barrage - Elite: Reduce Cooldown");
    stratagems = {};
    PressModalButton("Destroyer");
    Draw(0.20f);
}

static void CheckIconCachePaths()
{
    wchar_t temporary[MAX_PATH];
    const DWORD length = GetTempPathW(MAX_PATH, temporary);
    CHECK(length > 0 && length < MAX_PATH);
    const std::wstring root = std::wstring(temporary) + L"HellForge-SMR-icons-" + std::to_wstring(GetCurrentProcessId());
    const std::wstring mods = root + L"\\mods";
    const std::wstring editor = mods + L"\\hellforge-editor";
    CHECK(CreateDirectoryW(root.c_str(), nullptr));
    CHECK(CreateDirectoryW(mods.c_str(), nullptr));
    CHECK(CreateDirectoryW(editor.c_str(), nullptr));
    const std::wstring cache = editor + L"\\game-icons.bin";
    const char icon[] = {'H', 'F', 'I', 'C', 1, 0, 0, 0, 1, 0, 0, 0,
        0, 4, 'T', 'e', 's', 't', 1, 0, 1, 0, static_cast<char>(255)};
    CHECK(hfjson::WriteAtomically(cache, std::string(icon, sizeof icon)));

    editorapp::Host host = {};
    host.api = &fixtureApi;
    const std::wstring folders[] = {
        mods + L"\\SpendMyResources",
        mods + L"\\.unpacked\\archive-hash\\wrapper\\SpendMyResources",
        mods + L"\\.UNPACKED\\archive-hash\\mods\\SpendMyResources",
        mods + L"\\.synced\\mod-hash\\SpendMyResources",
        mods + L"\\wrapper\\SpendMyResources"
    };
    for (const std::wstring& folder : folders)
    {
        const int bytes = WideCharToMultiByte(CP_UTF8, 0, folder.c_str(), -1, nullptr, 0, nullptr, nullptr);
        CHECK(bytes > 0);
        std::string utf8(static_cast<size_t>(bytes), '\0');
        CHECK(WideCharToMultiByte(CP_UTF8, 0, folder.c_str(), -1, &utf8[0], bytes, nullptr, nullptr));
        utf8.pop_back();
        host.modFolder = utf8;
        host.modsFolder = utf8.substr(0, utf8.find_last_of("\\/"));
        fixtureLog.clear();
        editorapp::Init(host);
        CHECK(icons::Find(icons::WEAPON, "Test"));
        CHECK(fixtureLog.find("No local game icon cache") == std::string::npos);
    }
    CHECK(DeleteFileW(cache.c_str()));
    fixtureLog.clear();
    editorapp::Init(host);
    CHECK(!icons::Find(icons::WEAPON, "Test"));
    CHECK(fixtureLog.find("No local game icon cache") != std::string::npos);
    CHECK(RemoveDirectoryW(editor.c_str()));
    CHECK(RemoveDirectoryW(mods.c_str()));
    CHECK(RemoveDirectoryW(root.c_str()));
}

static void CheckCheckoutExchange()
{
    using namespace editorapp;
    const SmrUpgrade purchased = upgrade.purchased;
    upgrade.purchased = SMR_UPGRADE_NONE;
    PressModalButton("##Orbital Upgrade", true);
    PressModalButton("Purchase##tab");
    CHECK(upgrade.selected == SMR_UPGRADE_ORBITAL && checkoutPanel == CheckoutPanel::Purchase);
    const int heldSince = modalChanges;
    transactionPending = 1;
    windowClosed = false;
    Opened();
    CHECK(windowClosed && menuScreen == MenuScreen::Closed && shopOpen && modalChanges == heldSince);
    transactionPending = 0;

    const unsigned savedBalance = upgrade.balance[REQUISITION_SLIPS];
    upgrade.balance[REQUISITION_SLIPS] = 4749;
    CheckModalText("Not enough requisition for this purchase.");
    OpenMenuPage("Currency Exchange");
    CHECK(menuScreen == MenuScreen::Exchange && shopOpen && modalShown);
    CheckExchangeText("Currency exchange (ship only)");
    CHECK(!CheckoutWindow()->Active);
    PressExchangeButton("##exchange-receive-0");
    const int trades = exchangeCalls;
    PressExchangeButton("Exchange");
    CHECK(exchangeCalls == trades + 1 && exchangeFrom == COMMON_SAMPLES && exchangeTo == REQUISITION_SLIPS);
    ++upgrade.balance[REQUISITION_SLIPS];
    Closed();
    CheckModalText("Total due:", "4750", nullptr, "Not enough requisition for this purchase.");
    CHECK(menuScreen == MenuScreen::Closed && shopOpen && upgrade.selected == SMR_UPGRADE_ORBITAL &&
        checkoutPanel == CheckoutPanel::Purchase && modalChanges == heldSince);
    upgrade.balance[REQUISITION_SLIPS] = savedBalance;

    OpenMenuPage("Currency Exchange");
    windowClosed = false;
    PressEscape();
    CHECK(menuScreen == MenuScreen::Home && shopOpen && modalShown);
    PressEscape();
    Draw();
    CHECK(windowClosed && menuScreen == MenuScreen::Closed && shopOpen &&
        CheckoutWindow()->Active && modalChanges == heldSince);

    OpenMenuPage("Currency Exchange");
    CHECK(menuScreen == MenuScreen::Exchange);
    pickerOpen = false;
    windowClosed = false;
    Tick();
    CHECK(!windowClosed && menuScreen == MenuScreen::Exchange && !shopOpen && modalShown && !automaticReady);
    Closed();
    CHECK(!modalShown);
    pickerOpen = true;
    upgrade.purchased = purchased;
}

static void RemoveSettingsFixture(const std::wstring& fixtureData)
{
    ImGui::DestroyContext();
    CHECK(DeleteFileW(editorapp::panelPositionsPath.c_str()));
    const auto settingsFolder = SmrUserDataFolder();
    for (size_t i = 0; const char* name = ConfigFileName(i); ++i)
        CHECK(DeleteFileW((settingsFolder + L"\\" + hfjson::Wide(name)).c_str()));
    CHECK(RemoveDirectoryW(settingsFolder.c_str()) && RemoveDirectoryW(fixtureData.c_str()));
}

int main(int argc, char** argv)
{
    if (argc == 3 && (!strcmp(argv[1], "--currency-icons") || !strcmp(argv[1], "--currency-icons12")))
        return CheckCurrencyImages(argv[2], !strcmp(argv[1], "--currency-icons12"));
    if (argc > 4)
    {
        puts("Usage: checkout_frontend_test.exe [screenshot.bmp [HellForge mods folder or - [mod folder]]]\n"
            "       checkout_frontend_test.exe --kill-audio <mod folder>");
        return 2;
    }
    fixtureApi.game_state = FixtureState;
    fixtureApi.log = CaptureLog;
    wchar_t temporary[MAX_PATH];
    const DWORD temporaryLength = GetTempPathW(MAX_PATH, temporary);
    CHECK(temporaryLength > 0 && temporaryLength < MAX_PATH);
    const auto fixtureData = std::wstring(temporary) + L"HellForge-SpendMyResources-" +
        std::to_wstring(GetCurrentProcessId());
    CHECK(CreateDirectoryW(fixtureData.c_str(), nullptr) && SetEnvironmentVariableW(L"LOCALAPPDATA", fixtureData.c_str()));
    CheckIconCachePaths();
    editorapp::Host host = {};
    host.api = &fixtureApi; host.mod = &fixtureMod; host.modal = Show; host.close = Close;
    const bool killAudioOnly = argc == 3 && !strcmp(argv[1], "--kill-audio");
    const bool expectGameIcons = !killAudioOnly && argc >= 3 && strcmp(argv[2], "-") != 0;
    if (expectGameIcons) host.modsFolder = argv[2];
    if (argc == 4) host.modFolder = argv[3];
    if (killAudioOnly) host.modFolder = argv[2];
    editorapp::Init(host);
    RegisterCheckoutIcons(fixtureData);
    ImGui::CreateContext();
    for (auto& position : editorapp::panelPositions) position = {};
    hf_overlay_hotkey = VK_F2;
    hf_overlay_key_label = "F2";
    editorapp::panelPositionsLoaded = false;
    auto& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = ImVec2(1280, 720);
    io.DeltaTime = 1.0f / 60;
    unsigned char* pixels;
    int width, height;
    CHECK(ui::BuildFonts(editorapp::PixelScale(1280, 720)));
    CheckDefaultUiSettings();
    io.Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);
    SmrEnsureConfigFiles(&fixtureMod);
    CHECK(!SmrConfigAttention()[0]);
    if (killAudioOnly)
    {
        CheckKillBlips();
        fixtureState = HF_STATE_SHIP;
        ToggleSettingsFixture();
        const auto text = DrawSettingsText();
        CHECK(text.find("Adjust panel positions") != std::string::npos && text.find("Test reward sound") == std::string::npos);
        ToggleSettingsFixture();
        editorapp::SavePanelPositions();
        RemoveSettingsFixture(fixtureData);
        puts("PASS frontend: the counter posts the stock UI click; settings have no reward sound test button.");
        return 0;
    }
    if (argc == 2 && !strcmp(argv[1], "--host-config"))
    {
        CheckHostSharing();
        RemoveSettingsFixture(fixtureData);
        puts("PASS frontend: host sharing is off initially and persists when toggled.");
        return 0;
    }
    const auto ratesPath = SmrUserDataFolder() + L"\\exchange-rates.json";
    CHECK(hfjson::WriteAtomically(ratesPath, "{broken"));
    SmrEnsureConfigFiles(&fixtureMod);
    CHECK(!CanOpenOverlay(&fixtureApi, nullptr));
    editorapp::Tick();
    CHECK(modalShown && !editorapp::NoticeShown());
    Draw();
    ImGuiWindow* configWindow = ImGui::FindWindowByName("Spend My Resources: configuration needs attention");
    CHECK(configWindow && configWindow->Active);
    CheckModalText("Your configuration requires attention.", "exchange-rates.json.backup", "Acknowledge");
    ActivateLayoutItem(configWindow, "Acknowledge");
    CHECK(!SmrConfigAttention()[0] && !modalShown && CanOpenOverlay(&fixtureApi, nullptr));
    CHECK(DeleteFileW((ratesPath + L".backup").c_str()));
    CHECK(CanOpenOverlay(&fixtureApi, nullptr) && hf_overlay_hotkey == VK_F2);
    CheckShortcuts();
    // Keep the pixel-based controls and screenshots at their fixture size.
    CHECK(hfjson::WriteAtomically(editorapp::panelPositionsPath,
        "{\"version\":1,\"scale_percent\":100,\"font\":\"ProggyClean\"}"));
    editorapp::LoadPanelPositions();
    CheckMenuNavigation();
    CheckConfigSearch();
    CheckConfigEditing();
    CheckSettingsDiscard();
    CheckPricePicker();
    CheckEquipmentConfigEditing();
    CheckInheritedEffectEditing();
    CheckCustomConfigReset();
    const char* screenshot = argc >= 2 ? argv[1] : nullptr;
    CheckSettingsLayout(screenshot);
    fixtureState = HF_STATE_MISSION;
    CHECK(CanOpenOverlay(&fixtureApi, nullptr));
    editorapp::Tick();
    CHECK(!editorapp::NoticeShown());
    fixtureState = HF_STATE_SHIP;
    editorapp::Tick();
    CHECK(!modalShown);
    CheckCostPanel("Loadout cost: 2000 Req", true);
    loadoutQuote.count = 0;
    loadoutQuote.total = 0;
    CheckCostPanel("Loadout cost: 0 Req", false);
    quoteValid = false;
    CheckCostPanel("Loadout cost unavailable", false);
    CheckCostPanel("Loadout cost unavailable", false, 1920, 1080);
    CheckCustomCostPosition();
    requested = true;
    editorapp::Tick();
    CHECK(modalShown && editorapp::shopOpen && !editorapp::NoticeShown());
    Draw();
    Draw();
    CheckAnimatedTabs();
    CHECK(CheckoutWindow()->Flags & ImGuiWindowFlags_NoMove);
    const float destroyerSide = PressModalButton("##Orbital Upgrade", true).GetWidth();
    CHECK(destroyerSide > 0);
    PressModalButton(" X ##Clear destroyer", true);
    CheckHelldiverTab(screenshot, expectGameIcons, destroyerSide);
    CheckEquipmentTab(screenshot, expectGameIcons, destroyerSide);
    CheckStratagemTab(screenshot, expectGameIcons, destroyerSide);
    ImGuiWindow* checkoutWindow = CheckoutWindow();
    const ImVec2 checkoutPos = checkoutWindow->Pos;
    const int opened = modalChanges;
    const char* choices[] = {"##Eagle Upgrade", "##Defensive Upgrade", "##Support Upgrade", "##Extra Stratagem Slot"};
    const SmrUpgrade expected[] = {SMR_UPGRADE_EAGLE, SMR_UPGRADE_DEFENSIVE, SMR_UPGRADE_SUPPORT, SMR_UPGRADE_NONE};
    for (size_t i = 0; i < IM_ARRAYSIZE(choices); ++i)
    {
        PressModalButton(choices[i], true);
        CHECK(editorapp::destroyerSelection == i + 1);
        CHECK(upgrade.selected == expected[i]);
        CHECK(editorapp::checkoutPanel == editorapp::CheckoutPanel::Destroyer && !purchaseCalls && modalShown);
    }
    PressModalButton("Review purchase");
    CHECK(!upgrade.selected && !purchaseCalls && modalShown);
    PressModalButton(" X ##Clear destroyer", true);
    CHECK(!editorapp::destroyerSelection && !editorapp::destroyerExtra && !upgrade.selected);
    PressModalButton("##Extra Stratagem Slot", true);
    CheckModalText("Choose an extra stratagem", "Cost:", "Selected: None");
    CheckModalText("50 / 50", "10 / 40", "1 / 3");
    CheckModalText("5 / 20", "2000 / 5000");
    CheckModalText("Offensive", "Support", "Defensive");
    const ImRect first = PressExtraTile(HF_STRATAGEM_EAGLE_500KG_BOMB);
    CHECK(upgrade.selected == SMR_UPGRADE_EXTRA_SLOT && upgrade.extra == HF_STRATAGEM_EAGLE_500KG_BOMB);
    const ImRect second = PressExtraTile(HF_STRATAGEM_EAGLE_AIRSTRIKE);
    CHECK(upgrade.selected == SMR_UPGRADE_EXTRA_SLOT && upgrade.extra == HF_STRATAGEM_EAGLE_AIRSTRIKE);
    CHECK(first.Min.y == second.Min.y && first.Max.x < second.Min.x);
    CheckModalText("Selected: Eagle Airstrike");
    PressExtraTile(kCustomExtra);
    CheckModalText("Selected: Custom Eagle");
    PressModalButton(" X ##Clear destroyer", true);
    CHECK(!upgrade.selected && !upgrade.extra && !editorapp::destroyerExtra);
    PressModalButton("##Extra Stratagem Slot", true);
    CHECK(!upgrade.selected && !editorapp::destroyerExtra);
    PressExtraTile(HF_STRATAGEM_EAGLE_AIRSTRIKE);
    if (screenshot) SaveFrontendScreenshot(screenshot, expectGameIcons);
    const ImRect select = PressModalButton("Review purchase");
    CHECK(select.Max.y > select.Min.y && select.Max.y + checkoutPos.y <= checkoutWindow->InnerClipRect.Max.y);
    CHECK(upgrade.selected == SMR_UPGRADE_EXTRA_SLOT && upgrade.extra == HF_STRATAGEM_EAGLE_AIRSTRIKE && !purchaseCalls);
    CheckModalText("Extra stratagem: Eagle Airstrike", "Extra Stratagem Slot", "Total due:");
    CheckModalText("4750", "50", "10");
    CheckPurchaseInvoice(screenshot, expectGameIcons);
    PressModalButton("Destroyer");
    CheckModalText("Selected for purchase: Extra Stratagem Slot", "Selected: Eagle Airstrike");
    PressExtraTile(HF_STRATAGEM_EAGLE_500KG_BOMB);
    CHECK(upgrade.extra == HF_STRATAGEM_EAGLE_500KG_BOMB);
    PressModalButton("Review purchase");
    CheckModalText("Extra stratagem: Eagle 500kg Bomb");
    PressModalButton("Destroyer");
    PressModalButton("##Defensive Upgrade", true);
    ToggleUpgradeStats();
    CheckModalText("Equipped defensive stratagems: -66% to cooldowns and unlimited uses.", "and Eagle rearm: +50%",
        "10 / 50");
    PressModalButton("##Support Upgrade", true);
    CheckModalText("Equipped support stratagems: -62.5% to cooldowns and unlimited uses.", "and Eagle rearm: -25%",
        "7 / 50");
    CHECK(upgrade.selected == SMR_UPGRADE_SUPPORT && !upgrade.extra && !purchaseCalls);
    PressModalButton("##Support Upgrade", true);
    CHECK(!upgrade.selected);
    PressModalButton("##Support Upgrade", true);
    CHECK(upgrade.selected == SMR_UPGRADE_SUPPORT);
    PressModalButton("Review purchase");
    CheckModalText("Total due:", "4750", "7");
    CheckModalText("2 / 40", "1 / 3");
    upgrade.balance[REQUISITION_SLIPS] = 4749;
    CheckModalText("Not enough requisition for this purchase.", "2000 / 4749");
    PressModalButton("Purchase");
    CHECK(!purchaseCalls);
    upgrade.balance[REQUISITION_SLIPS] = 5000;
    upgrade.balance[SUPER_SAMPLES] = 0;
    CheckModalText("1 / 0");
    PressModalButton("Purchase");
    CHECK(!purchaseCalls);
    upgrade.balance[SUPER_SAMPLES] = 3;
    PressModalButton("Destroyer");
    PressModalButton(" X ##Clear destroyer", true);
    CHECK(!upgrade.selected && !upgrade.extra && !editorapp::destroyerExtra);
    PressModalButton("Purchase##tab");
    CheckModalText("Total due:", "2750");
    CHECK(modalShown && modalChanges == opened && !purchaseCalls && !automaticReady);
    CHECK(CheckoutWindow() == checkoutWindow && checkoutWindow->Pos.x == checkoutPos.x && checkoutWindow->Pos.y == checkoutPos.y);
    PressModalButton("Destroyer");
    PressModalButton("##Support Upgrade", true);
    CHECK(upgrade.selected == SMR_UPGRADE_SUPPORT);
    io.AddKeyEvent(ImGuiKey_Escape, true);
    Draw();
    CHECK(!modalShown && !editorapp::shopOpen && !upgrade.selected && !upgrade.extra && !automaticReady);
    io.AddKeyEvent(ImGuiKey_Escape, false);

    due = 0;
    const unsigned supportReq = tuning[SMR_UPGRADE_SUPPORT].price[REQUISITION_SLIPS];
    tuning[SMR_UPGRADE_SUPPORT].price[REQUISITION_SLIPS] = 0;
    requested = true;
    editorapp::Tick();
    PressModalButton("##Support Upgrade", true);
    CheckModalText("Support Upgrade", "Show Stats", "Cost:", "Equipped support stratagems:");
    PressModalButton("Review purchase");
    CheckModalText("After purchase, you will ready automatically.", "Total due:", "7");
    ImGui::NewFrame();
    ImGui::LogToBuffer();
    editorapp::Modal(nullptr, 1280, 720, 1.0f / 60);
    const std::string summary = GImGui->LogBuffer.c_str();
    ImGui::LogFinish();
    ImGui::Render();
    const size_t total = summary.find("Total due:");
    CHECK(total != std::string::npos);
    const std::string totalLine = summary.substr(total, summary.find('\n', total) - total);
    CHECK(totalLine.find("7") != std::string::npos && totalLine.find("0") == std::string::npos);
    CHECK(upgrade.selected == SMR_UPGRADE_SUPPORT && !purchaseCalls && modalShown);
    editorapp::CloseCheckout();
    tuning[SMR_UPGRADE_SUPPORT].price[REQUISITION_SLIPS] = supportReq;

    upgrade.available = 0;
    requested = true;
    editorapp::Tick();
    CheckModalText("Upgrade selection unavailable.");
    PressModalButton("##Support Upgrade", true);
    CHECK(!upgrade.selected);
    PressModalButton("Purchase##tab");
    CheckModalText("Nothing to purchase.");
    PressModalButton("Continue to Ready");
    CHECK(continueCalls == 1 && !purchaseCalls && modalShown && !automaticReady);
    editorapp::Tick();
    CHECK(!modalShown && automaticReady);
    automaticReady = false;

    upgrade.available = 1;
    requested = true;
    editorapp::Tick();
    CHECK(editorapp::destroyerSelection == 0 && !editorapp::destroyerExtra);
    Draw();
    PressModalButton("##Support Upgrade", true);
    PressModalButton("Review purchase");
    due = 0;
    CheckModalText("Total due:", "2000", "7");
    PressModalButton("Purchase");
    CHECK(purchaseCalls == 1 && transactionPending && !upgrade.purchased);
    PressModalButton("Destroyer");
    CHECK(editorapp::checkoutPanel == editorapp::CheckoutPanel::Purchase);
    editorapp::checkoutPanel = editorapp::CheckoutPanel::Destroyer;
    Draw();
    PressModalButton("##Orbital Upgrade", true);
    PressModalButton(" X ##Clear destroyer", true);
    CHECK(upgrade.selected == SMR_UPGRADE_SUPPORT && !upgrade.extra);
    editorapp::checkoutPanel = editorapp::CheckoutPanel::Purchase;
    Draw();
    io.AddKeyEvent(ImGuiKey_Escape, true);
    Draw();
    CHECK(modalShown && purchaseCalls == 1);
    io.AddKeyEvent(ImGuiKey_Escape, false);
    transactionPending = 0;
    checkoutComplete = true;
    upgrade.purchased = upgrade.selected;
    upgrade.selected = SMR_UPGRADE_NONE;
    editorapp::Tick();
    CHECK(!modalShown && !editorapp::shopOpen && automaticReady);
    automaticReady = false;
    due = 2750;
    pickerOpen = true;
    OpenMenuPage("Currency Exchange");
    CHECK(editorapp::menuScreen == editorapp::MenuScreen::Exchange &&
        !editorapp::shopOpen && modalShown && !editorapp::NoticeShown());
    for (int i = 0; i < 2; ++i)
    {
        ImGui::NewFrame();
        editorapp::Frame(nullptr, 1280, 720, 1.0f / 60);
        ImGui::Render();
    }
    CHECK(ImGui::FindWindowByName("Spend My Resources - Currency Exchange"));
    CHECK(!automaticReady && !editorapp::shopOpen);
    CheckExchangeControls(screenshot);
    CheckExchangeResponsiveLayout(screenshot);
    CHECK(ImGui::FindWindowByName("Spend My Resources - Currency Exchange")->Flags & ImGuiWindowFlags_NoMove);
    CHECK(!automaticReady && !editorapp::shopOpen);
    requested = true;
    windowClosed = false;
    editorapp::Tick();
    CHECK(windowClosed && editorapp::menuScreen == editorapp::MenuScreen::Closed && editorapp::shopOpen && modalShown);
    Draw();
    PressModalButton("##Orbital Upgrade", true);
    PressModalButton(" X ##Clear destroyer", true);
    CHECK(upgrade.purchased == SMR_UPGRADE_SUPPORT && !upgrade.selected);
    CheckCheckoutExchange();
    OpenMenuPage("Currency Exchange");
    fixtureState = HF_STATE_MISSION;
    windowClosed = false;
    editorapp::Tick();
    CHECK(!windowClosed && editorapp::menuScreen == editorapp::MenuScreen::Exchange &&
        !editorapp::shopOpen && modalShown);
    editorapp::Closed();
    CHECK(!modalShown);
    fixtureState = HF_STATE_SHIP;
    io.AddKeyEvent(ImGuiKey_Escape, false);
    requested = true;
    editorapp::Tick();
    CHECK(modalShown);
    checkoutComplete = true;
    due = 0;
    editorapp::Tick();
    CHECK(!modalShown);
    CHECK(automaticReady);
    due = 2750;
    requested = true;
    editorapp::Tick();
    CHECK(modalShown);
    pickerOpen = false;
    editorapp::Tick();
    CHECK(!modalShown);
    CHECK(!editorapp::NoticeShown());
    CHECK(!automaticReady);
    CheckKillCard();
    CheckKillSummary();
    CheckAutoStimOverlay();
    CheckLayoutScreen();
    CheckHostSharing();
    CheckUiScale();
    CheckUiFont();
    RemoveSettingsFixture(fixtureData);
    puts("PASS frontend: F2 menu, settings, exchange, UI layout, config warnings, Auto-Stim and checkout.");
}
