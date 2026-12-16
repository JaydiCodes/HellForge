#include "frontend_internal.h"
#include "../../text/exchange.h"
#include "../../text/settings.h"
#include <algorithm>
#include <cstdio>

namespace editorapp
{
static constexpr float kExchangeTileSide = 56.0f;

static float ExchangeCurrencyRow(const char* role, const SmrCurrency* currencies, int count, int* selected, bool enabled)
{
    const float tileSide = UiPixels(kExchangeTileSide), iconSide = UiPixels(36);
    const float inset = (tileSide - iconSide) / 2;
    const float spacing = ImGui::GetStyle().ItemSpacing.x;
    const int columns = std::max(1, static_cast<int>((ImGui::GetContentRegionAvail().x + spacing) / (tileSide + spacing)));
    for (int i = 0; i < count; ++i)
    {
        if (i && i % columns) ImGui::SameLine();
        char label[32];
        snprintf(label, sizeof label, "##exchange-%s-%d", role, i);
        if (UpgradeTile(label, tileSide, *selected == i) && enabled) *selected = i;
        const ImVec2 min = ImGui::GetItemRectMin();
        const bool visible = ImGui::IsItemVisible();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip | ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("%s", currencies[i].name);
        if (visible) DrawCurrencyGraphic(static_cast<size_t>(i), ImVec2(min.x + inset, min.y + inset), iconSide);
    }
    const int firstRow = std::min(count, columns);
    return firstRow ? firstRow * tileSide + (firstRow - 1) * spacing : 0;
}

static void ExchangeArrow(float width)
{
    if (width <= 0) return;
    const ImVec2 min = ImGui::GetCursorScreenPos();
    ImGui::Dummy(ImVec2(width, UiPixels(20)));
    const float x = min.x + width / 2, y = min.y + UiPixels(2);
    const ImU32 color = ImGui::GetColorU32(kAccent);
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const float stroke = UiPixels(2);
    draw->AddLine(ImVec2(x, y), ImVec2(x, y + UiPixels(13)), color, stroke);
    draw->AddLine(ImVec2(x - UiPixels(5), y + UiPixels(9)), ImVec2(x, y + UiPixels(14)), color, stroke);
    draw->AddLine(ImVec2(x + UiPixels(5), y + UiPixels(9)), ImVec2(x, y + UiPixels(14)), color, stroke);
}

static void ExchangeWallet(const SmrCurrency* currencies, int count)
{
    ImGui::SeparatorText(SMR_TEXT_EXCHANGE_WALLET_BALANCES);
    if (!count) ImGui::TextWrapped("%s", SMR_TEXT_EXCHANGE_BALANCES_UNAVAILABLE);
    for (int i = 0; i < count; ++i)
    {
        const SmrCurrency& currency = currencies[i];
        DrawCurrencyIcon(static_cast<size_t>(i), currency.cap ? SMR_TEXT_WALLET_BALANCE_CAP : SMR_TEXT_WALLET_BALANCE_HINT);
        ImGui::TextWrapped("%s", currency.name);
        const float indent = UiPixels(kCurrencyIconSize) + ImGui::GetStyle().ItemInnerSpacing.x;
        ImGui::Indent(indent);
        if (!currency.ready) ImGui::TextWrapped("%s", SMR_TEXT_UNAVAILABLE);
        else if (currency.cap) ImGui::TextWrapped("%u / %u", currency.amount, currency.cap);
        else ImGui::TextWrapped("%u", currency.amount);
        ImGui::Unindent(indent);
        if (i + 1 < count) ImGui::Spacing();
    }
}

static void ExchangeSelectedBalance(const SmrCurrency* currency, bool giving)
{
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
    if (!currency || !currency->ready) ImGui::TextWrapped("%s", SMR_TEXT_EXCHANGE_BALANCE_UNAVAILABLE);
    else if (giving) ImGui::TextWrapped(SMR_TEXT_EXCHANGE_AVAILABLE, currency->amount);
    else if (currency->cap) ImGui::TextWrapped(SMR_TEXT_EXCHANGE_CURRENT_CAP, currency->amount, currency->cap);
    else ImGui::TextWrapped(SMR_TEXT_EXCHANGE_CURRENT, currency->amount);
    ImGui::PopStyleColor();
}

static void ExchangeTrade(const SmrCurrency* currencies, int count, bool ready, bool pending, bool onShip)
{
    static int from = 0, to = 1, batches = 1;
    ImGui::SeparatorText(SMR_TEXT_EXCHANGE_CHOOSE);
    ImGui::TextWrapped(SMR_TEXT_EXCHANGE_GIVE_FORMAT, from < count ? currencies[from].name : SMR_TEXT_UNAVAILABLE);
    ImGui::BeginDisabled(pending || !onShip);
    const float rowWidth = ExchangeCurrencyRow("give", currencies, count, &from, !pending && onShip);
    ImGui::EndDisabled();
    const SmrCurrency* source = from < count ? &currencies[from] : nullptr;
    ExchangeSelectedBalance(source, true);
    ExchangeArrow(rowWidth);
    ImGui::TextWrapped(SMR_TEXT_EXCHANGE_RECEIVE_FORMAT, to < count ? currencies[to].name : SMR_TEXT_UNAVAILABLE);
    ImGui::BeginDisabled(pending || !onShip);
    ExchangeCurrencyRow("receive", currencies, count, &to, !pending && onShip);
    ImGui::EndDisabled();
    const SmrCurrency* target = to < count ? &currencies[to] : nullptr;
    ExchangeSelectedBalance(target, false);

    ImGui::Spacing();
    ImGui::TextUnformatted(SMR_TEXT_EXCHANGE_BATCHES);
    ImGui::BeginDisabled(pending || !onShip);
    ImGui::SetNextItemWidth(std::min(UiPixels(160), ImGui::GetContentRegionAvail().x));
    ImGui::InputInt("###exchange-batches", &batches);
    ImGui::EndDisabled();
    ImGui::PushTextWrapPos(0);
    ImGui::TextDisabled("%s", SMR_TEXT_EXCHANGE_BATCH_HELP);
    ImGui::PopTextWrapPos();

    unsigned debit = 0, credit = 0, unitDebit = 0, unitCredit = 0;
    const bool unitQuote = source && target && SmrExchangeQuote(from, to, 1, &unitDebit, &unitCredit);
    const bool quote = source && target && batches > 0 &&
        SmrExchangeQuote(from, to, static_cast<unsigned>(batches), &debit, &credit);
    const bool funds = quote && source->amount >= debit;
    const bool room = quote && static_cast<uint64_t>(target->amount) + credit <=
        (target->cap ? target->cap : UINT32_MAX);
    ImGui::Spacing();
    ImGui::SeparatorText(SMR_TEXT_EXCHANGE_REVIEW);
    if (unitQuote)
    {
        const std::string give = Amount(unitDebit, source->name), receive = Amount(unitCredit, target->name);
        ImGui::TextWrapped(SMR_TEXT_EXCHANGE_RATE_FORMAT, give.c_str(), receive.c_str());
    }
    if (quote)
    {
        const std::string give = Amount(debit, source->name), receive = Amount(credit, target->name);
        ImGui::TextWrapped(SMR_TEXT_EXCHANGE_TOTAL_GIVE, give.c_str());
        ImGui::TextWrapped(SMR_TEXT_EXCHANGE_TOTAL_RECEIVE, receive.c_str());
    }
    const char* reason = !onShip ? SMR_TEXT_EXCHANGE_SHIP_ONLY :
        pending ? SMR_TEXT_EXCHANGE_PENDING :
        !ready || !source || !target ? SMR_TEXT_EXCHANGE_BALANCES_UNAVAILABLE :
        from == to ? SMR_TEXT_EXCHANGE_SAME_CURRENCY :
        batches <= 0 ? SMR_TEXT_EXCHANGE_INVALID_BATCHES :
        !quote ? SMR_TEXT_EXCHANGE_QUOTE_UNAVAILABLE :
        !funds ? SMR_TEXT_EXCHANGE_INSUFFICIENT_FUNDS :
        !room ? SMR_TEXT_EXCHANGE_EXCEEDS_CAP : nullptr;
    if (reason)
    {
        ImGui::PushStyleColor(ImGuiCol_Text, kWarning);
        ImGui::TextWrapped("%s", reason);
        ImGui::PopStyleColor();
    }
    if (ShopButton(pending ? SMR_TEXT_PROCESSING : SMR_TEXT_EXCHANGE_BUTTON, ready && !pending && funds && room, true))
        SmrExchange(mod, from, to, static_cast<unsigned>(batches));
    char message[192];
    SmrMessage(message, sizeof message);
    if (message[0]) ImGui::TextWrapped("%s", message);
}

void ExchangeFrame(float width, float height)
{
    const ShopTheme theme;
    PrepareMenuWindow(width, height);
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoCollapse |
        ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar |
        ImGuiWindowFlags_NoScrollWithMouse;
    const auto& style = ImGui::GetStyle();
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(style.ItemSpacing.x, std::max(style.ItemSpacing.y, UiPixels(8))));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,
        ImVec2(style.FramePadding.x, std::max(style.FramePadding.y, (UiPixels(30) - ImGui::GetFontSize()) * 0.5f)));
    if (ImGui::Begin(SMR_TEXT_EXCHANGE_WINDOW, nullptr, flags))
    {
        if (ShopButton(SMR_TEXT_MENU_BACK, true))
        {
            BackMenu();
            ImGui::End();
            ImGui::PopStyleVar(2);
            return;
        }
        ImGui::SameLine();
        ImGui::TextWrapped(SMR_TEXT_SETTINGS_CLOSE_HELP, hf_overlay_key_label);
        ImGui::PushTextWrapPos(0);
        ImGui::TextDisabled("%s", SMR_TEXT_EXCHANGE_SHIP_ONLY);
        ImGui::PopTextWrapPos();
        ImGui::Separator();
        const bool onShip = api->game_state(mod) == HF_STATE_SHIP;
        SmrCurrency currencies[CURRENCY_COUNT] = {};
        int count = 0;
        bool ready = onShip, pending = false;
        while (count < static_cast<int>(CURRENCY_COUNT) && SmrCurrencyItem(count, &currencies[count]))
        {
            if (!currencies[count].ready) ready = false;
            pending |= currencies[count].pending != 0;
            ++count;
        }
        ready &= count == static_cast<int>(CURRENCY_COUNT);
        const float available = ImGui::GetContentRegionAvail().x;
        float walletWidth = UiPixels(210);
        for (int i = 0; i < count; ++i)
            walletWidth = std::max(walletWidth, ImGui::CalcTextSize(currencies[i].name).x +
                UiPixels(kCurrencyIconSize) + style.ItemInnerSpacing.x + 2 * style.WindowPadding.x + style.ScrollbarSize);
        walletWidth = std::min(walletWidth, available * 0.42f);
        const float rowWidth = count * UiPixels(kExchangeTileSide) + std::max(0, count - 1) * style.ItemSpacing.x;
        const float tradeWidth = std::max(rowWidth, UiPixels(200)) + 2 * style.WindowPadding.x + style.ScrollbarSize;
        const bool sideBySide = available >= walletWidth + tradeWidth + style.ItemSpacing.x;
        if (sideBySide)
        {
            if (ImGui::BeginChild("Exchange wallet", ImVec2(walletWidth, 0), ImGuiChildFlags_Borders))
                ExchangeWallet(currencies, count);
            ImGui::EndChild();
            ImGui::SameLine();
        }
        if (ImGui::BeginChild("Exchange trade", ImVec2(0, 0), ImGuiChildFlags_Borders))
        {
            ExchangeTrade(currencies, count, ready, pending, onShip);
            if (!sideBySide)
            {
                ImGui::Spacing();
                ExchangeWallet(currencies, count);
            }
        }
        ImGui::EndChild();
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
}
}
