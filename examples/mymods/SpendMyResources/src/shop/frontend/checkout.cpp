#include "frontend_internal.h"
#include "../../text/checkout.h"
#include <algorithm>
#include <vector>

namespace editorapp
{
CheckoutPanel checkoutPanel;
float tabIndicator;
UpgradeDetailViews upgradeDetailViews;

static void AlignInvoiceAmount(float width)
{
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.0f, ImGui::GetContentRegionAvail().x - width));
}

static void InvoiceSection(const char* title)
{
    ImGui::TableNextRow();
    ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg0, ImGui::GetColorU32(kSurface));
    ImGui::TableSetColumnIndex(0);
    ImGui::PushStyleColor(ImGuiCol_Text, kAccentText);
    ImGui::TextWrapped("%s", title);
    ImGui::PopStyleColor();
}

static void InvoiceLine(const std::string& description, const unsigned price[CURRENCY_COUNT],
    const char* status = SMR_TEXT_NO_CHARGE, const char* extra = nullptr)
{
    ImGui::TableNextRow();
    ImGui::TableSetColumnIndex(0);
    ImGui::TextWrapped("%s", description.c_str());
    if (extra)
    {
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        ImGui::TextWrapped(SMR_TEXT_EXTRA_STRATAGEM_FORMAT, extra);
        ImGui::PopStyleColor();
    }
    ImGui::TableSetColumnIndex(1);
    bool charged = false;
    for (size_t currency : kUpgradeCurrencies)
        if (price[currency])
        {
            const std::string amount = std::to_string(price[currency]);
            DrawCurrencyIcon(currency);
            AlignInvoiceAmount(ImGui::CalcTextSize(amount.c_str()).x);
            ImGui::TextUnformatted(amount.c_str());
            charged = true;
        }
    if (!charged)
    {
        AlignInvoiceAmount(ImGui::CalcTextSize(status).x);
        ImGui::TextDisabled("%s", status);
    }
}

static void PurchaseInvoice(const SmrDestroyerStatus& upgrade, const SmrHelldiverStatus& helldiver,
    const SmrEquipmentStatus& equipment, const SmrStratagemStatus& stratagems, bool upgrades)
{
    std::vector<SmrItem> items;
    SmrItem item;
    for (size_t i = 0; SmrShopItem(i, &item); ++i)
        if (item.selected) items.push_back(item);
    if (items.empty() && !upgrades) return;

    ImGui::TextUnformatted(SMR_TEXT_INVOICE);
    ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(UiPixels(8), UiPixels(5)));
    if (ImGui::BeginTable("Invoice", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_PadOuterX))
    {
        const float currencyWidth = UiPixels(kCurrencyIconSize) + ImGui::GetStyle().ItemInnerSpacing.x +
            ImGui::CalcTextSize("0000000000").x;
        const float amountWidth = std::max({currencyWidth,
            ImGui::CalcTextSize(SMR_TEXT_ACCESS_READY).x, ImGui::CalcTextSize(SMR_TEXT_NO_CHARGE).x,
            ImGui::CalcTextSize(SMR_TEXT_INVOICE_AMOUNT).x});
        ImGui::TableSetupColumn(SMR_TEXT_INVOICE_ITEM, ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn(SMR_TEXT_INVOICE_AMOUNT, ImGuiTableColumnFlags_WidthFixed, amountWidth);
        ImGui::TableNextRow(ImGuiTableRowFlags_Headers);
        ImGui::TableSetColumnIndex(0);
        ImGui::TextUnformatted(SMR_TEXT_INVOICE_ITEM);
        ImGui::TableSetColumnIndex(1);
        AlignInvoiceAmount(ImGui::CalcTextSize(SMR_TEXT_INVOICE_AMOUNT).x);
        ImGui::TextUnformatted(SMR_TEXT_INVOICE_AMOUNT);

        if (!items.empty()) InvoiceSection(SMR_TEXT_PURCHASE_RESTRICTED_ACCESS);
        for (const auto& selected : items)
        {
            unsigned itemPrice[CURRENCY_COUNT] = {};
            if (!selected.access) itemPrice[REQUISITION_SLIPS] = selected.price;
            InvoiceLine(selected.name, itemPrice, selected.access ? SMR_TEXT_ACCESS_READY : SMR_TEXT_NO_CHARGE);
        }
        if (upgrades) InvoiceSection(SMR_TEXT_INVOICE_UPGRADES);
        if (const auto* tuning = SmrGetUpgradeTuning(upgrade.selected))
            InvoiceLine(UpgradeName(upgrade.selected), tuning->price, SMR_TEXT_NO_CHARGE,
                upgrade.selected == SMR_UPGRADE_EXTRA_SLOT && upgrade.extra_name[0] ? upgrade.extra_name : nullptr);
        for (int tier = 0; tier < SMR_TIER_COUNT; ++tier)
            if (const auto* tuning = SmrGetHelldiverTuning(helldiver.selected[tier]))
                InvoiceLine(std::string(kHelldiverTiers[tier]) + ": " + PerkName(helldiver.selected[tier]), tuning->price);
        for (const auto& row : equipment.tiers)
            if (row.selected)
            {
                const auto& choice = row.group->choices[row.selected - 1];
                InvoiceLine(std::string(row.group->weapon) + " - " + kHelldiverTiers[row.group->tier] + ": " +
                    choice.title, choice.price);
            }
        for (size_t i = 0; i < stratagems.count; ++i)
        {
            const auto& row = stratagems.rows[i];
            for (size_t tier = 0; tier < SMR_TIER_COUNT; ++tier)
                if (const SmrStratagemEffect effect = row.selected[tier])
                {
                    unsigned itemPrice[CURRENCY_COUNT];
                    for (size_t currency : kUpgradeCurrencies)
                        itemPrice[currency] = SmrStratagemPrice(&stratagems.tuning, row.config_index, tier, effect, currency);
                    InvoiceLine(std::string(SmrExtraName(row.type)) + " - " + kHelldiverTiers[tier] + ": " +
                        StratagemEffectName(effect), itemPrice);
                }
        }
        ImGui::EndTable();
    }
    ImGui::PopStyleVar();
}

static void PurchasePanel(uint64_t requisition, const unsigned price[CURRENCY_COUNT])
{
    const SmrDestroyerStatus upgrade = SmrDestroyer(mod);
    const SmrHelldiverStatus helldiver = SmrHelldiver(mod);
    const SmrEquipmentStatus equipment = SmrEquipment();
    const SmrStratagemStatus stratagems = SmrStratagems();
    bool perks = false;
    for (SmrHelldiverPerk perk : helldiver.selected) perks = perks || perk != SMR_PERK_NONE;
    for (const auto& row : equipment.tiers) perks = perks || row.selected;
    for (size_t i = 0; i < stratagems.count; ++i)
        for (SmrStratagemEffect effect : stratagems.rows[i].selected) perks = perks || effect;
    unsigned balance = 0;
    if (SmrBalance(&balance))
    {
        ImGui::TextUnformatted(SMR_TEXT_WALLET_BALANCE);
        ImGui::SameLine();
        DrawCurrencyAmount(REQUISITION_SLIPS, balance);
        if (balance < requisition)
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kWarning), SMR_TEXT_PURCHASE_NOT_ENOUGH_REQ);
    }
    else ImGui::TextDisabled(SMR_TEXT_PURCHASE_REQ_UNAVAILABLE);
    ImGui::Spacing();
    const bool upgrades = upgrade.selected || perks;
    PurchaseInvoice(upgrade, helldiver, equipment, stratagems, upgrades);
    if (upgrades)
    {
        ImGui::Spacing();
        ImGui::TextDisabled(SMR_TEXT_INVOICE_UPGRADE_BALANCE);
        UpgradeCostValues(price, upgrade.balance, true);
    }
}

static bool HasOtherCurrencyCharge(const unsigned price[CURRENCY_COUNT])
{
    for (size_t i : kUpgradeCurrencies)
        if (i != REQUISITION_SLIPS && price[i]) return true;
    return false;
}

static std::string PurchaseTotal(uint64_t requisition, const unsigned price[CURRENCY_COUNT])
{
    std::string totalDue;
    if (requisition || !HasOtherCurrencyCharge(price)) totalDue = std::to_string(requisition) + SMR_TEXT_REQ_AMOUNT_SUFFIX;
    for (size_t i : kUpgradeCurrencies)
        if (i != REQUISITION_SLIPS && price[i])
            totalDue += (totalDue.empty() ? "" : " + ") + Amount(price[i], kCurrencies[i].name);
    return SMR_TEXT_TOTAL_DUE " " + totalDue;
}

static void PurchaseActions(uint64_t requisition, const unsigned price[CURRENCY_COUNT], bool hasCharges,
    SmrCheckoutAction action, int& pending)
{
    ImGui::PushStyleColor(ImGuiCol_Text, kAccentText);
    ImGui::TextUnformatted(SMR_TEXT_TOTAL_DUE);
    if (requisition || !HasOtherCurrencyCharge(price))
    {
        ImGui::SameLine();
        DrawCurrencyAmount(REQUISITION_SLIPS, requisition);
    }
    for (size_t i : kUpgradeCurrencies)
        if (i != REQUISITION_SLIPS && price[i])
        {
            ImGui::SameLine();
            DrawCurrencyAmount(i, price[i]);
        }
    ImGui::PopStyleColor();
    const char* label = pending ? SMR_TEXT_PROCESSING : hasCharges ? SMR_TEXT_PURCHASE : SMR_TEXT_CONTINUE_TO_READY;
    if (ShopButton(label, action != SMR_CHECKOUT_BLOCKED, true))
        pending = SmrConfirmCheckout(mod, action) != 0;
}

static void CheckoutTabs(bool pending)
{
    static constexpr struct { const char* label; CheckoutPanel panel; } tabs[] = {
        {SMR_TEXT_TAB_DESTROYER, CheckoutPanel::Destroyer}, {SMR_TEXT_TAB_HELLDIVER, CheckoutPanel::Helldiver},
        {SMR_TEXT_TAB_EQUIPMENT, CheckoutPanel::Equipment}, {SMR_TEXT_TAB_STRATAGEMS, CheckoutPanel::Stratagems},
        {SMR_TEXT_PURCHASE "##tab", CheckoutPanel::Purchase}
    };
    constexpr size_t count = IM_ARRAYSIZE(tabs);
    ImVec2 min[count], max[count];
    size_t current = 0;
    const float tabWidth = std::min(UiPixels(100), (ImGui::GetContentRegionAvail().x -
        (count - 1) * ImGui::GetStyle().ItemSpacing.x) / count);
    ImGui::BeginDisabled(pending);
    ImGui::PushStyleVar(ImGuiStyleVar_SelectableTextAlign, ImVec2(0.5f, 0.5f));
    for (size_t i = 0; i < IM_ARRAYSIZE(tabs); ++i)
    {
        if (i) ImGui::SameLine();
        const auto& tab = tabs[i];
        const bool active = checkoutPanel == tab.panel;
        const ImU32 surface = active ? kSurface : 0u;
        ImGui::PushStyleColor(ImGuiCol_Header, surface);
        ImGui::PushStyleColor(ImGuiCol_HeaderHovered, surface);
        ImGui::PushStyleColor(ImGuiCol_Text, active ? ImGui::ColorConvertU32ToFloat4(kAccentText) :
            ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        if (ImGui::Selectable(tab.label, active, 0, ImVec2(tabWidth, ImGui::GetFrameHeight())) && !pending)
            checkoutPanel = tab.panel;
        ImGui::PopStyleColor(3);
        min[i] = ImGui::GetItemRectMin();
        max[i] = ImGui::GetItemRectMax();
        HoverHighlight(tab.label, !pending);
    }
    ImGui::PopStyleVar();
    for (size_t i = 0; i < count; ++i)
        if (checkoutPanel == tabs[i].panel) current = i;
    /* tabIndicator is the underline position in tabs; a full sweep takes 0.16 s. */
    const float step = ImGui::GetIO().DeltaTime / 0.16f * (count - 1), target = static_cast<float>(current);
    tabIndicator = tabIndicator < target ? std::min(tabIndicator + step, target) : std::max(tabIndicator - step, target);
    const size_t from = std::min(static_cast<size_t>(tabIndicator), count - 2);
    const float t = tabIndicator - from, slide = t * t * (3.0f - 2.0f * t);
    const float left = min[from].x + (min[from + 1].x - min[from].x) * slide + UiPixels(3);
    const float right = max[from].x + (max[from + 1].x - max[from].x) * slide - UiPixels(3);
    const float bottom = max[0].y - UiPixels(1);
    ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(left, bottom - UiPixels(2)), ImVec2(right, bottom),
        ImGui::GetColorU32(kAccent));
    ImGui::EndDisabled();
}

ImVec2 CheckoutSize(float width, float height)
{
    return ImVec2(std::min(width * 0.92f, UiPixels(560)), std::min(height * 0.92f, UiPixels(630)));
}

void CheckoutFrame(float width, float height)
{
    const ShopTheme theme;
    PreparePanel(PositionPanel::Checkout, width, height);
    ImGui::SetNextWindowSize(CheckoutSize(width, height), ImGuiCond_Always);
    bool visible = true;
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse |
        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove;
    unsigned gearCost, price[CURRENCY_COUNT];
    int pending;
    SmrCheckoutAction action = SmrCheckout(&gearCost, price, &pending);
    if (ImGui::Begin(SMR_TEXT_CHECKOUT_WINDOW, pending ? nullptr : &visible, flags))
    {
        CheckoutTabs(pending != 0);
        ImGui::Separator();
        const bool destroyer = checkoutPanel == CheckoutPanel::Destroyer;
        const bool helldiverTab = checkoutPanel == CheckoutPanel::Helldiver;
        const bool equipmentTab = checkoutPanel == CheckoutPanel::Equipment, purchase = checkoutPanel == CheckoutPanel::Purchase;
        const bool stratagemTab = checkoutPanel == CheckoutPanel::Stratagems;
        const uint64_t requisition = SmrRequisitionDue(gearCost, price);
        const bool hasCharges = requisition != 0 || HasOtherCurrencyCharge(price);
        const SmrDestroyerStatus upgrade = destroyer ? SmrDestroyer(mod) : SmrDestroyerStatus{};
        const SmrHelldiverStatus helldiver = helldiverTab ? SmrHelldiver(mod) : SmrHelldiverStatus{};
        SmrStratagemStatus stratagems = stratagemTab ? SmrStratagems() : SmrStratagemStatus{};
        const std::string totalText = purchase ? PurchaseTotal(requisition, price) : std::string{};
        const float spacing = ImGui::GetStyle().ItemSpacing.y;
        float footer = ImGui::GetFrameHeightWithSpacing() + spacing;
        if (purchase)
            footer += ImGui::CalcTextSize(totalText.c_str(), nullptr, false, ImGui::GetContentRegionAvail().x).y + spacing;
        if (ImGui::BeginChild(destroyer ? "Destroyer panel" : helldiverTab ? "Helldiver panel" :
                equipmentTab ? "Equipment panel" : stratagemTab ? "Stratagem panel" : "Purchase panel",
                ImVec2(0, -footer)))
        {
            // Reserve the same scrollbar space on every tab, even when it doesn't scroll.
            const float tileSide = DestroyerTileSide(ImGui::GetWindowWidth() - ImGui::GetStyle().ScrollbarSize);
            if (destroyer) DestroyerPanel(upgrade, pending != 0, tileSide);
            else if (helldiverTab) HelldiverPanel(helldiver, pending != 0, tileSide);
            else if (equipmentTab) EquipmentPanel(pending != 0, tileSide);
            else if (stratagemTab) StratagemPanel(stratagems, pending != 0, tileSide);
            else
            {
                PurchasePanel(requisition, price);
                if (hasCharges) ImGui::TextDisabled(SMR_TEXT_PURCHASE_AUTO_READY);
                else if (action == SMR_CHECKOUT_CONTINUE) ImGui::TextUnformatted(SMR_TEXT_PURCHASE_NOTHING_DUE);
            }
            char message[192];
            SmrMessage(message, sizeof message);
            ImGui::TextWrapped("%s", message);
        }
        ImGui::EndChild();
        ImGui::Separator();
        if (destroyer) DestroyerActions(pending != 0);
        else if (helldiverTab) HelldiverActions(pending != 0);
        else if (equipmentTab) EquipmentActions(pending != 0);
        else if (stratagemTab) StratagemActions(stratagems, pending != 0);
        else PurchaseActions(requisition, price, hasCharges, action, pending);
    }
    ImGui::End();
    if (!pending && (!visible || ImGui::IsKeyPressed(ImGuiKey_Escape, false))) CloseCheckout();
}
}
