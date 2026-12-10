#include "frontend_internal.h"
#include "../../text/exchange.h"
#include <algorithm>
#include <cstdio>

namespace editorapp
{
static constexpr float kExchangeTileSide = 48.0f;

static void ExchangeCurrencyRow(const char* role, const SmrCurrency* currencies, int count, int* selected, bool enabled)
{
    const float tileSide = UiPixels(kExchangeTileSide), iconSide = UiPixels(30);
    const float inset = (tileSide - iconSide) / 2;
    for (int i = 0; i < count; ++i)
    {
        if (i) ImGui::SameLine();
        char label[32];
        snprintf(label, sizeof label, "##exchange-%s-%d", role, i);
        if (UpgradeTile(label, tileSide, *selected == i) && enabled) *selected = i;
        const ImVec2 min = ImGui::GetItemRectMin();
        DrawCurrencyGraphic(static_cast<size_t>(i), ImVec2(min.x + inset, min.y + inset), iconSide);
    }
}

static void ExchangeArrow(int count)
{
    const float width = count * UiPixels(kExchangeTileSide) + std::max(0, count - 1) * ImGui::GetStyle().ItemSpacing.x;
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

void Frame(ImDrawList*, float width, float height, float)
{
    const ConfigReadGuard configRead;
    const ShopTheme theme;
    PreparePanel(PositionPanel::Exchange, width, height);
    ImGui::SetNextWindowSizeConstraints(ImVec2(0, 0), ImVec2(width, height));
    bool visible = true;
    const ImGuiWindowFlags flags = ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoMove;
    if (ImGui::Begin(SMR_TEXT_EXCHANGE_WINDOW, &visible, flags))
    {
        ImGui::TextUnformatted(SMR_TEXT_EXCHANGE_SHIP_ONLY);
        ImGui::SameLine();
        ImGui::TextDisabled(SMR_TEXT_EXCHANGE_MOVE_PANELS, LayoutKeyLabel());
        if (shopOpen) ImGui::TextDisabled(SMR_TEXT_EXCHANGE_BACK_TO_CHECKOUT, hf_overlay_key_label);
        SmrCurrency currencies[CURRENCY_COUNT] = {};
        int count = 0;
        bool ready = true, pending = false;
        while (count < static_cast<int>(CURRENCY_COUNT) && SmrCurrencyItem(count, &currencies[count]))
        {
            if (!currencies[count].ready) ready = false;
            pending |= currencies[count].pending != 0;
            ++count;
        }
        ImGui::TextUnformatted(SMR_TEXT_EXCHANGE_WALLET_BALANCES);
        for (int i = 0; i < count; ++i)
        {
            const SmrCurrency& currency = currencies[i];
            DrawCurrencyIcon(static_cast<size_t>(i), currency.cap ? SMR_TEXT_WALLET_BALANCE_CAP : SMR_TEXT_WALLET_BALANCE_HINT);
            if (!currency.ready) ImGui::TextUnformatted(SMR_TEXT_UNAVAILABLE);
            else if (currency.cap) ImGui::Text("%u / %u", currency.amount, currency.cap);
            else ImGui::Text("%u", currency.amount);
        }
        static int from = 0, to = 1, batches = 1;
        ImGui::Separator();
        ImGui::BeginDisabled(pending);
        ImGui::Text(SMR_TEXT_EXCHANGE_GIVE_FORMAT, from < count ? currencies[from].name : SMR_TEXT_UNAVAILABLE);
        ExchangeCurrencyRow("give", currencies, count, &from, !pending);
        ExchangeArrow(count);
        ImGui::Text(SMR_TEXT_EXCHANGE_RECEIVE_FORMAT, to < count ? currencies[to].name : SMR_TEXT_UNAVAILABLE);
        ExchangeCurrencyRow("receive", currencies, count, &to, !pending);
        ImGui::InputInt(SMR_TEXT_EXCHANGE_BATCHES, &batches);
        ImGui::EndDisabled();
        unsigned debit = 0, credit = 0, unitDebit = 0, unitCredit = 0;
        SmrCurrency source = {}, target = {};
        bool quote = batches > 0 && SmrExchangeQuote(from, to, static_cast<unsigned>(batches), &debit, &credit);
        SmrCurrencyItem(from, &source);
        SmrCurrencyItem(to, &target);
        if (SmrExchangeQuote(from, to, 1, &unitDebit, &unitCredit))
        {
            ImGui::TextUnformatted(SMR_TEXT_EXCHANGE_RATE);
            ImGui::SameLine();
            DrawCurrencyIcon(from, SMR_TEXT_EXCHANGE_GIVEN_PER_BATCH);
            ImGui::Text("%u", unitDebit);
            ImGui::SameLine();
            ImGui::TextUnformatted("=");
            ImGui::SameLine();
            DrawCurrencyIcon(to, SMR_TEXT_EXCHANGE_RECEIVED_PER_BATCH);
            ImGui::Text("%u", unitCredit);
        }
        if (quote)
        {
            ImGui::TextUnformatted(SMR_TEXT_EXCHANGE_GIVE);
            ImGui::SameLine();
            DrawCurrencyIcon(from, SMR_TEXT_EXCHANGE_GIVE_HINT);
            ImGui::Text("%u", debit);
            ImGui::SameLine();
            ImGui::TextUnformatted(SMR_TEXT_EXCHANGE_RECEIVE);
            ImGui::SameLine();
            DrawCurrencyIcon(to, SMR_TEXT_EXCHANGE_RECEIVE_HINT);
            ImGui::Text("%u", credit);
        }
        bool funds = quote && source.amount >= debit;
        bool room = quote && static_cast<uint64_t>(target.amount) + credit <=
            (target.cap ? target.cap : UINT32_MAX);
        if (!quote) ImGui::TextDisabled(SMR_TEXT_EXCHANGE_QUOTE_UNAVAILABLE);
        else if (!funds) ImGui::TextDisabled(SMR_TEXT_EXCHANGE_INSUFFICIENT_FUNDS);
        else if (!room) ImGui::TextDisabled(SMR_TEXT_EXCHANGE_EXCEEDS_CAP);
        if (ShopButton(pending ? SMR_TEXT_PROCESSING : SMR_TEXT_EXCHANGE_BUTTON, ready && !pending && funds && room, true))
            SmrExchange(mod, from, to, static_cast<unsigned>(batches));
        ImGui::TextDisabled(SMR_TEXT_EXCHANGE_BATCH_HELP);
        char message[192];
        SmrMessage(message, sizeof message);
        ImGui::PushTextWrapPos(UiPixels(520));
        ImGui::TextWrapped("%s", message);
        ImGui::PopTextWrapPos();
    }
    TrackPanel(PositionPanel::Exchange);
    ImGui::End();
    if (!visible || ImGui::IsKeyPressed(ImGuiKey_Escape, false)) CloseExchange();
}
}
