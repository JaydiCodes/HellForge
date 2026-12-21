#include "frontend_internal.h"
#include "../upgrade_loadouts.h"
#include "../../text/checkout.h"
#include "../../text/loadouts.h"
#include "../../text/settings.h"
#include "misc/cpp/imgui_stdlib.h"
#include <algorithm>
#include <cstdio>
#include <limits>
#include <vector>

namespace editorapp
{
static constexpr size_t kNoLoadout = std::numeric_limits<size_t>::max();
static UpgradeLoadoutStore loadoutStore;
static UpgradeLoadout draft;
static size_t selectedLoadout = kNoLoadout;
static bool loadoutsReady, editing, draftDirty, browserHadCheckout, browserHadKeyboardNavigation;
static std::string loadoutStatus, lastLoadoutError, checkoutWarning;
static UpgradeDetailViews savedDetails;
static size_t savedDestroyerSelection;
static uint32_t savedDestroyerExtra;
static SmrHelldiverPerk savedHelldiverSelection;

static void LoadoutError(const std::string& error)
{
    loadoutStatus = error;
    if (error != lastLoadoutError && api->log)
        api->log(mod, "Upgrade loadouts: %s", error.c_str());
    lastLoadoutError = error;
}

static bool LoadStore()
{
    UpgradeLoadoutStore loaded;
    std::string error;
    const char* logs = api->logs_folder ? api->logs_folder(mod) : nullptr;
    if (!LoadUpgradeLoadouts(logs, loaded, error))
    {
        loadoutsReady = false;
        LoadoutError(error);
        return false;
    }
    loadoutStore = std::move(loaded);
    loadoutsReady = true;
    loadoutStatus.clear();
    lastLoadoutError.clear();
    return true;
}

static bool CommitStore(UpgradeLoadoutStore& changed)
{
    std::string error;
    if (!SaveUpgradeLoadouts(changed, error))
    {
        LoadoutError(error);
        return false;
    }
    loadoutStore = std::move(changed);
    lastLoadoutError.clear();
    return true;
}

void InitUpgradeLoadouts()
{
    loadoutStore = {};
    draft = {};
    selectedLoadout = kNoLoadout;
    loadoutsReady = editing = draftDirty = false;
    loadoutStatus.clear();
    lastLoadoutError.clear();
    checkoutWarning.clear();
}

static void ResetDraftView()
{
    upgradeDetailViews = {};
    destroyerSelection = draft.destroyer ? static_cast<size_t>(draft.destroyer - 1) : 0;
    destroyerExtra = draft.extra;
    helldiverSelection = SMR_PERK_PRIMARY_TRADEOFF;
    for (auto perk : draft.helldiver)
        if (perk)
        {
            helldiverSelection = perk;
            break;
        }
}

void OpenUpgradeBrowser()
{
    browserHadCheckout = shopOpen;
    browserHadKeyboardNavigation = (ImGui::GetIO().ConfigFlags & ImGuiConfigFlags_NavEnableKeyboard) != 0;
    ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    savedDetails = upgradeDetailViews;
    savedDestroyerSelection = destroyerSelection;
    savedDestroyerExtra = destroyerExtra;
    savedHelldiverSelection = helldiverSelection;
    LoadStore();
    draft = {};
    selectedLoadout = kNoLoadout;
    editing = draftDirty = false;
    ResetDraftView();
    SmrRequestExtraCatalogue();
    SetScreens(shopOpen, MenuScreen::Upgrades);
}

void CloseUpgradeBrowser()
{
    if (!browserHadKeyboardNavigation) ImGui::GetIO().ConfigFlags &= ~ImGuiConfigFlags_NavEnableKeyboard;
    if (browserHadCheckout == shopOpen)
    {
        upgradeDetailViews = savedDetails;
        destroyerSelection = savedDestroyerSelection;
        destroyerExtra = savedDestroyerExtra;
        helldiverSelection = savedHelldiverSelection;
    }
    else
    {
        upgradeDetailViews = {};
        destroyerSelection = 0;
        destroyerExtra = 0;
        helldiverSelection = SMR_PERK_PRIMARY_TRADEOFF;
    }
    draft = {};
    selectedLoadout = kNoLoadout;
    editing = draftDirty = false;
}

bool BrowsingUpgrades() { return menuScreen == MenuScreen::Upgrades; }
bool LoadoutHasUnsavedChanges() { return BrowsingUpgrades() && editing && draftDirty; }
bool UpgradeDraftEditable() { return BrowsingUpgrades() && loadoutsReady && editing; }

SmrDestroyerStatus UpgradeDestroyer()
{
    SmrDestroyerStatus status = SmrDestroyer(mod);
    if (BrowsingUpgrades())
    {
        status.available = UpgradeDraftEditable();
        status.selected = draft.destroyer;
        status.purchased = SMR_UPGRADE_NONE;
        status.extra = draft.extra;
        status.extra_name[0] = '\0';
    }
    return status;
}

SmrHelldiverStatus UpgradeHelldiver()
{
    SmrHelldiverStatus status = SmrHelldiver(mod);
    if (BrowsingUpgrades())
        for (size_t tier = 0; tier < SMR_TIER_COUNT; ++tier)
        {
            status.available[tier] = UpgradeDraftEditable();
            status.selected[tier] = draft.helldiver[tier];
            status.purchased[tier] = SMR_PERK_NONE;
        }
    return status;
}

void UpgradeStratagems(SmrStratagemStatus& status)
{
    const bool browsing = BrowsingUpgrades();
    SmrGetStratagems(&status, browsing);
    if (!browsing) return;
    status.available = status.configured && UpgradeDraftEditable();
    for (const auto& pick : draft.stratagems)
        for (size_t i = 0; i < status.count; ++i)
            if (status.rows[i].type == pick.type && static_cast<unsigned>(pick.tier) < SMR_TIER_COUNT)
                status.rows[i].selected[pick.tier] = pick.effect;
}

unsigned UpgradeEquipmentChoice(const SmrEquipmentGroup& group)
{
    for (const auto& pick : draft.equipment)
        if (pick.item == group.item && pick.tier == group.tier_id)
            for (size_t i = 0; i < group.count; ++i)
                if (pick.choice == group.choices[i].key) return static_cast<unsigned>(i + 1);
    return 0;
}

bool ChooseDestroyer(SmrUpgrade upgrade, uint32_t extra, uint32_t stable)
{
    if (!BrowsingUpgrades()) return SmrSelectUpgrade(mod, upgrade, extra) != 0;
    if (!UpgradeDraftEditable()) return false;
    if (upgrade != SMR_UPGRADE_EXTRA_SLOT) extra = stable = 0;
    if (draft.destroyer != upgrade || draft.extra != extra || draft.extraStable != stable)
    {
        draft.destroyer = upgrade;
        draft.extra = extra;
        draft.extraStable = stable;
        draftDirty = true;
    }
    return true;
}

bool ChooseHelldiver(SmrHelldiverTier tier, SmrHelldiverPerk perk)
{
    if (!BrowsingUpgrades()) return SmrSelectHelldiver(mod, tier, perk) != 0;
    if (!UpgradeDraftEditable() || static_cast<unsigned>(tier) >= SMR_TIER_COUNT) return false;
    if (draft.helldiver[tier] != perk)
    {
        draft.helldiver[tier] = perk;
        draftDirty = true;
    }
    return true;
}

bool ChooseEquipment(const SmrEquipmentGroup& group, unsigned choice)
{
    if (!BrowsingUpgrades()) return SmrSelectEquipment(mod, &group, choice) != 0;
    if (!UpgradeDraftEditable() || choice > group.count) return false;
    auto existing = std::find_if(draft.equipment.begin(), draft.equipment.end(), [&](const auto& pick) {
        return pick.item == group.item && pick.tier == group.tier_id;
    });
    if (!choice)
    {
        if (existing != draft.equipment.end())
        {
            draft.equipment.erase(existing);
            draftDirty = true;
        }
    }
    else if (existing == draft.equipment.end())
    {
        draft.equipment.push_back({group.item, group.tier_id, group.choices[choice - 1].key});
        draftDirty = true;
    }
    else if (existing->choice != group.choices[choice - 1].key)
    {
        existing->choice = group.choices[choice - 1].key;
        draftDirty = true;
    }
    return true;
}

bool ChooseStratagem(uint32_t type, SmrHelldiverTier tier, SmrStratagemEffect effect)
{
    if (!BrowsingUpgrades()) return SmrSelectStratagem(mod, type, tier, effect) != 0;
    if (!UpgradeDraftEditable() || static_cast<unsigned>(tier) >= SMR_TIER_COUNT) return false;
    auto existing = std::find_if(draft.stratagems.begin(), draft.stratagems.end(), [&](const auto& pick) {
        return pick.type == type && pick.tier == tier;
    });
    if (!effect)
    {
        if (existing != draft.stratagems.end())
        {
            draft.stratagems.erase(existing);
            draftDirty = true;
        }
    }
    else if (existing == draft.stratagems.end())
    {
        draft.stratagems.push_back({type, tier, effect});
        draftDirty = true;
    }
    else if (existing->effect != effect)
    {
        existing->effect = effect;
        draftDirty = true;
    }
    return true;
}

bool UpgradeExtraSelected(const SmrExtraChoice& choice)
{
    if (!BrowsingUpgrades()) return choice.type == destroyerExtra;
    if (draft.destroyer != SMR_UPGRADE_EXTRA_SLOT) return false;
    return draft.extra <= SMR_VANILLA_STRATAGEM_MAX ? draft.extra == choice.type :
        choice.type > SMR_VANILLA_STRATAGEM_MAX && draft.extraStable && draft.extraStable == choice.stable_id;
}

static void SelectDraft(size_t index)
{
    draft = loadoutStore.loadouts[index];
    selectedLoadout = index;
    editing = true;
    draftDirty = false;
    loadoutStatus.clear();
    ResetDraftView();
}

static void DiscardDraft()
{
    DiscardDeactivatedInput();
    if (selectedLoadout < loadoutStore.loadouts.size()) SelectDraft(selectedLoadout);
    else
    {
        draft = {};
        editing = draftDirty = false;
        ResetDraftView();
    }
}

static void SaveDraft()
{
    if (!ValidLoadoutName(draft.name))
    {
        LoadoutError(SMR_TEXT_LOADOUTS_NAME_INVALID);
        return;
    }
    for (size_t i = 0; i < loadoutStore.loadouts.size(); ++i)
        if (i != selectedLoadout && loadoutStore.loadouts[i].name == draft.name)
        {
            LoadoutError(SMR_TEXT_LOADOUTS_NAME_DUPLICATE);
            return;
        }
    UpgradeLoadoutStore changed = loadoutStore;
    size_t index = selectedLoadout;
    if (index == kNoLoadout)
    {
        index = changed.loadouts.size();
        changed.loadouts.push_back(draft);
    }
    else
    {
        if (changed.defaultName == changed.loadouts[index].name) changed.defaultName = draft.name;
        changed.loadouts[index] = draft;
    }
    if (!CommitStore(changed)) return;
    selectedLoadout = index;
    draftDirty = false;
    loadoutStatus = SMR_TEXT_LOADOUTS_SAVED;
}

static bool LoadoutRow(const std::string& name, bool selected)
{
    const bool clicked = ImGui::Selectable("##loadout", selected);
    const ImVec2 min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
    const ImVec4 clip(min.x, min.y, max.x, max.y);
    ImGui::GetWindowDrawList()->AddText(ImGui::GetFont(), ImGui::GetFontSize(),
        ImVec2(min.x + ImGui::GetStyle().FramePadding.x, min.y),
        ImGui::GetColorU32(ImGuiCol_Text), name.c_str(), nullptr, 0, &clip);
    return clicked;
}

static void DeletePrompt()
{
    if (!ImGui::BeginPopupModal(SMR_TEXT_LOADOUTS_DELETE_TITLE, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
    ImGui::TextWrapped(SMR_TEXT_LOADOUTS_DELETE_HELP);
    if (ShopButton(SMR_TEXT_LOADOUTS_CANCEL, true)) ImGui::CloseCurrentPopup();
    ImGui::SameLine();
    if (ShopButton(SMR_TEXT_LOADOUTS_DELETE, true))
    {
        UpgradeLoadoutStore changed = loadoutStore;
        if (changed.defaultName == changed.loadouts[selectedLoadout].name) changed.defaultName.clear();
        changed.loadouts.erase(changed.loadouts.begin() + selectedLoadout);
        if (CommitStore(changed))
        {
            selectedLoadout = kNoLoadout;
            draft = {};
            editing = draftDirty = false;
            loadoutStatus.clear();
            ResetDraftView();
        }
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

static void LoadoutSidebar()
{
    ImGui::TextWrapped(SMR_TEXT_LOADOUTS_BROWSE);
    if (!loadoutsReady)
    {
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kWarning), "%s", loadoutStatus.c_str());
        if (ShopButton(SMR_TEXT_LOADOUTS_RETRY, true)) LoadStore();
        return;
    }
    if (ShopButton(SMR_TEXT_LOADOUTS_NEW, !draftDirty))
    {
        draft = {};
        selectedLoadout = kNoLoadout;
        editing = true;
        draftDirty = false;
        loadoutStatus.clear();
        ResetDraftView();
    }
    if (draftDirty) ImGui::TextWrapped(SMR_TEXT_LOADOUTS_SAVE_FIRST);
    if (ImGui::BeginChild("Saved upgrade loadouts", ImVec2(0, UiPixels(170)), ImGuiChildFlags_Borders))
    {
        if (loadoutStore.loadouts.empty()) ImGui::TextDisabled(SMR_TEXT_LOADOUTS_EMPTY);
        ImGui::BeginDisabled(draftDirty);
        for (size_t i = 0; i < loadoutStore.loadouts.size(); ++i)
        {
            ImGui::PushID(static_cast<int>(i));
            const auto& item = loadoutStore.loadouts[i];
            const std::string label = item.name + (item.name == loadoutStore.defaultName ? SMR_TEXT_LOADOUTS_DEFAULT_SUFFIX : "");
            if (LoadoutRow(label, editing && selectedLoadout == i) && !draftDirty) SelectDraft(i);
            ImGui::PopID();
        }
        ImGui::EndDisabled();
    }
    ImGui::EndChild();
    if (editing)
    {
        ImGui::SetNextItemWidth(-1);
        if (ImGui::InputTextWithHint("##loadout-name", SMR_TEXT_LOADOUTS_NAME, &draft.name))
            draftDirty = true;
        if (ShopButton(SMR_TEXT_LOADOUTS_SAVE, true, true)) SaveDraft();
        if (draftDirty && ShopButton(SMR_TEXT_LOADOUTS_DISCARD, true)) DiscardDraft();
        if (selectedLoadout < loadoutStore.loadouts.size())
        {
            bool isDefault = loadoutStore.defaultName == loadoutStore.loadouts[selectedLoadout].name;
            ImGui::BeginDisabled(draftDirty);
            if (ImGui::Checkbox(SMR_TEXT_LOADOUTS_DEFAULT, &isDefault) && !draftDirty)
            {
                UpgradeLoadoutStore changed = loadoutStore;
                changed.defaultName = isDefault ? changed.loadouts[selectedLoadout].name : "";
                if (CommitStore(changed)) loadoutStatus.clear();
            }
            if (ShopButton(SMR_TEXT_LOADOUTS_DELETE, !draftDirty))
                ImGui::OpenPopup(SMR_TEXT_LOADOUTS_DELETE_TITLE);
            ImGui::EndDisabled();
            DeletePrompt();
        }
    }
    if (!loadoutStatus.empty())
    {
        ImGui::Spacing();
        ImGui::TextWrapped("%s", loadoutStatus.c_str());
    }
}

static void UpgradeCatalogue()
{
    ImGui::TextWrapped("%s", editing ? SMR_TEXT_LOADOUTS_HELP : SMR_TEXT_LOADOUTS_EDIT_HELP);
    if (!ImGui::BeginTabBar("Upgrade catalogue")) return;
    const bool pending = !UpgradeDraftEditable();
    if (ImGui::BeginTabItem(SMR_TEXT_TAB_DESTROYER))
    {
        const float side = DestroyerTileSide(ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ScrollbarSize);
        DestroyerPanel(UpgradeDestroyer(), pending, side);
        ImGui::EndTabItem();
    }
    if (ImGui::BeginTabItem(SMR_TEXT_TAB_HELLDIVER))
    {
        const float side = DestroyerTileSide(ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ScrollbarSize);
        HelldiverPanel(UpgradeHelldiver(), pending, side);
        ImGui::EndTabItem();
    }
    if (ImGui::BeginTabItem(SMR_TEXT_TAB_EQUIPMENT))
    {
        const float side = DestroyerTileSide(ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ScrollbarSize);
        EquipmentPanel(pending, side);
        ImGui::EndTabItem();
    }
    if (ImGui::BeginTabItem(SMR_TEXT_TAB_STRATAGEMS))
    {
        const float side = DestroyerTileSide(ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ScrollbarSize);
        SmrStratagemStatus status;
        UpgradeStratagems(status);
        StratagemPanel(status, pending, side);
        ImGui::EndTabItem();
    }
    ImGui::EndTabBar();
}

static void DiscardPrompt()
{
    if (!ConfigExitPending()) return;
    if (!ImGui::IsPopupOpen(SMR_TEXT_LOADOUTS_DISCARD_TITLE))
        ImGui::OpenPopup(SMR_TEXT_LOADOUTS_DISCARD_TITLE);
    if (!ImGui::BeginPopupModal(SMR_TEXT_LOADOUTS_DISCARD_TITLE, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
    ImGui::TextWrapped(SMR_TEXT_LOADOUTS_DISCARD_HELP);
    const bool keep = ShopButton(SMR_TEXT_SETTINGS_KEEP_EDITING, true);
    ImGui::SameLine();
    const bool discard = ShopButton(SMR_TEXT_LOADOUTS_DISCARD, true);
    if (keep || discard || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
    {
        ImGui::CloseCurrentPopup();
        if (discard) ConfirmConfigExit();
        else CancelConfigExit();
    }
    ImGui::EndPopup();
}

void UpgradesFrame(float width, float height)
{
    const ShopTheme theme;
    PrepareMenuWindow(width, height);
    if (ImGui::Begin(SMR_TEXT_LOADOUTS_WINDOW, nullptr, ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove))
    {
        if (ShopButton(SMR_TEXT_MENU_BACK, true)) BackMenu();
        ImGui::SameLine();
        ImGui::TextUnformatted(SMR_TEXT_MENU_UPGRADES);
        ImGui::Separator();
        const float sidebar = std::min(UiPixels(240), ImGui::GetContentRegionAvail().x * 0.35f);
        if (ImGui::BeginChild("Loadout editor", ImVec2(sidebar, 0), ImGuiChildFlags_Borders))
            LoadoutSidebar();
        ImGui::EndChild();
        ImGui::SameLine();
        if (ImGui::BeginChild("All upgrades", ImVec2(0, 0), ImGuiChildFlags_Borders))
            UpgradeCatalogue();
        ImGui::EndChild();
        DiscardPrompt();
    }
    ImGui::End();
}

bool HasUpgradeLoadouts() { return loadoutsReady && !loadoutStore.loadouts.empty(); }

static void ApplyLoadout(const UpgradeLoadout& loadout)
{
    std::vector<SmrSavedEquipmentPick> equipment;
    equipment.reserve(loadout.equipment.size());
    for (const auto& pick : loadout.equipment) equipment.push_back({pick.item, pick.tier, pick.choice.c_str()});
    SmrSavedUpgrades saved = {};
    saved.destroyer = loadout.destroyer;
    saved.extra = loadout.extra;
    saved.extra_stable = loadout.extraStable;
    std::copy(loadout.helldiver.begin(), loadout.helldiver.end(), saved.helldiver);
    saved.equipment = equipment.data();
    saved.equipment_count = equipment.size();
    saved.stratagems = loadout.stratagems.data();
    saved.stratagem_count = loadout.stratagems.size();
    unsigned skipped = 0;
    if (!SmrApplyUpgradeLoadout(mod, &saved, &skipped))
    {
        checkoutWarning = SMR_TEXT_LOADOUTS_APPLY_FAILED;
        if (api->log) api->log(mod, "%s", checkoutWarning.c_str());
    }
    else if (skipped)
    {
        char text[192];
        snprintf(text, sizeof text, SMR_TEXT_LOADOUTS_SKIPPED, skipped);
        checkoutWarning = text;
        if (api->log) api->log(mod, "%s", checkoutWarning.c_str());
    }
    else checkoutWarning.clear();
    checkoutPanel = CheckoutPanel::Purchase;
    tabIndicator = HasUpgradeLoadouts() ? 5.0f : 4.0f;
}

void LoadoutCheckoutOpened()
{
    checkoutWarning.clear();
    if (!LoadStore())
    {
        checkoutWarning = loadoutStatus;
        return;
    }
    for (const auto& loadout : loadoutStore.loadouts)
        if (loadout.name == loadoutStore.defaultName)
        {
            ApplyLoadout(loadout);
            break;
        }
}

void LoadoutCheckoutPanel(bool pending)
{
    ImGui::TextWrapped(SMR_TEXT_LOADOUTS_SELECT);
    ImGui::BeginDisabled(pending);
    for (size_t i = 0; i < loadoutStore.loadouts.size(); ++i)
    {
        ImGui::PushID(static_cast<int>(i));
        const auto& loadout = loadoutStore.loadouts[i];
        const std::string label = loadout.name +
            (loadout.name == loadoutStore.defaultName ? SMR_TEXT_LOADOUTS_DEFAULT_SUFFIX : "");
        if (LoadoutRow(label, false) && !pending) ApplyLoadout(loadout);
        ImGui::PopID();
    }
    ImGui::EndDisabled();
}

void LoadoutCheckoutWarning()
{
    if (checkoutWarning.empty()) return;
    ImGui::PushStyleColor(ImGuiCol_Text, kWarning);
    ImGui::TextWrapped("%s", checkoutWarning.c_str());
    ImGui::PopStyleColor();
}
}
