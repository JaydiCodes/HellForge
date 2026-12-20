#include "frontend_internal.h"
#include "../../text/rewards.h"
#include <algorithm>
#include <cmath>
#include <cfloat>

namespace editorapp
{
static constexpr ULONGLONG kKillDelayMs = 3000, kKillFadeInMs = 250, kKillHoldMs = 5000, kKillFadeOutMs = 500;
static constexpr ULONGLONG kSummaryDelayMs = 3000, kSummaryHoldMs = 10000;
ULONGLONG (WINAPI* killClock)() = GetTickCount64;
static ULONGLONG lastBlipAt;
struct KillCard
{
    ULONGLONG shownAt;
    double from;
    uint64_t reward, drawnAmount;
    bool visible, summary;
};
static KillCard killCard;
static uint32_t lastKillSequence;
static struct
{
    ULONGLONG showAt;
    uint64_t from, reward;
} pendingKills;
static SmrKillSummary missionSummary;
static bool summaryPending, wasOnShip;
static ULONGLONG shipAt;

bool KillCardShowing(ULONGLONG now)
{
    const uint32_t state = api->game_state(mod);
    const ULONGLONG hold = killCard.summary ? kSummaryHoldMs : kKillHoldMs;
    const bool inPlace = state == (killCard.summary ? HF_STATE_SHIP : HF_STATE_MISSION);
    if (killCard.visible && (!inPlace || now - killCard.shownAt >= hold + kKillFadeOutMs))
        killCard.visible = false;
    return killCard.visible;
}

bool KillSummaryShowing(ULONGLONG now)
{
    return killCard.summary && KillCardShowing(now);
}

float KillCardAlpha(ULONGLONG now)
{
    if (!KillCardShowing(now)) return 0.0f;
    const ULONGLONG elapsed = now - killCard.shownAt;
    const ULONGLONG hold = killCard.summary ? kSummaryHoldMs : kKillHoldMs;
    const float in = std::min(1.0f, static_cast<float>(elapsed) / kKillFadeInMs);
    const float out = elapsed <= hold ? 1.0f :
        1.0f - static_cast<float>(elapsed - hold) / kKillFadeOutMs;
    return in * out;
}

double KillCardAmount(ULONGLONG now)
{
    const double t = std::min(1.0, static_cast<double>(now - killCard.shownAt) / kKillCountMs);
    const double eased = 1.0 - (1.0 - t) * (1.0 - t) * (1.0 - t);
    return killCard.from + (killCard.reward - killCard.from) * eased;
}

static void FollowKillBlips(ULONGLONG now, uint64_t amount)
{
    const bool rising = amount > killCard.drawnAmount;
    killCard.drawnAmount = amount;
    const ULONGLONG elapsed = now - killCard.shownAt;
    if (killCard.summary || !rising || elapsed > kKillCountMs || now - lastBlipAt < kKillBlipIntervalMs) return;
    lastBlipAt = now;
    QueueKillBlip();
}

void FollowKills()
{
    SmrKillNotice notice;
    SmrLastKill(&notice);
    const bool newKill = notice.sequence != lastKillSequence;
    lastKillSequence = notice.sequence;
    if (api->game_state(mod) != HF_STATE_MISSION)
    {
        pendingKills = {};
        if (!killCard.summary) killCard = {};
        return;
    }
    const ULONGLONG now = killClock();
    const bool showing = KillCardShowing(now);
    if (newKill)
    {
        if (!pendingKills.showAt) pendingKills.from = notice.before - notice.base;
        pendingKills.reward = notice.after - notice.base;
        // Kills during a card share one countdown starting after its fade-out.
        const ULONGLONG cardEnd = !killCard.summary && killCard.shownAt ?
            killCard.shownAt + kKillHoldMs + kKillFadeOutMs : 0;
        pendingKills.showAt = std::max<ULONGLONG>(notice.recorded_at, cardEnd) + kKillDelayMs;
    }
    if (showing || !pendingKills.showAt || now < pendingKills.showAt) return;
    killCard = {now, static_cast<double>(pendingKills.from), pendingKills.reward, pendingKills.from, true, false};
    pendingKills = {};
}

void FollowKillSummary()
{
    const ULONGLONG now = killClock();
    const bool onShip = api->game_state(mod) == HF_STATE_SHIP;
    if (wasOnShip && !onShip)
    {
        summaryPending = false;
        if (killCard.summary) killCard.visible = false;
    }
    if (onShip && !wasOnShip) shipAt = now;
    wasOnShip = onShip;

    SmrKillSummary latest;
    SmrLastKillSummary(&latest);
    if (latest.sequence != missionSummary.sequence)
    {
        missionSummary = latest;
        summaryPending = latest.sequence != 0;
    }
    if (!onShip || !summaryPending || now - shipAt < kSummaryDelayMs) return;
    summaryPending = false;
    killCard.reward = missionSummary.earned + missionSummary.time_bonus;
    killCard.from = static_cast<double>(killCard.reward);
    killCard.shownAt = now;
    killCard.visible = killCard.summary = true;
}

static void CenterNextLine(float width)
{
    ImGui::SetCursorPosX((ImGui::GetWindowWidth() - width) / 2);
}

void KillRewardFrame(float width, float height)
{
    const ULONGLONG now = killClock();
    if (!KillCardShowing(now)) return;
    const float alpha = KillCardAlpha(now);
    ImVec2 place, pivot;
    PanelPlace(PositionPanel::KillReward, width, height, &place, &pivot);
    ImGui::SetNextWindowPos(place, ImGuiCond_Always, pivot);
    // A minimum width keeps the centered card from jittering as the digits change.
    ImGui::SetNextWindowSizeConstraints(ImVec2(UiPixels(kKillCardMinWidth), 0), ImVec2(FLT_MAX, FLT_MAX));
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, alpha);
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
        ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoInputs |
        ImGuiWindowFlags_NoNav;
    if (ImGui::Begin(SMR_TEXT_KILL_REWARD, nullptr, flags))
    {
        const char* title = !killCard.summary ? SMR_TEXT_KILL_REWARD :
            missionSummary.time_bonus ? SMR_TEXT_MISSION_REWARDS : SMR_TEXT_MISSION_KILL_REWARDS;
        CenterNextLine(ImGui::CalcTextSize(title).x);
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kAccentText), "%s", title);
        const uint64_t reward = static_cast<uint64_t>(std::llround(KillCardAmount(now)));
        FollowKillBlips(now, reward);
        const std::string amount = std::to_string(reward);
        CenterNextLine(UiPixels(kCurrencyIconSize) + ImGui::GetStyle().ItemInnerSpacing.x + ImGui::CalcTextSize(amount.c_str()).x);
        if (killCard.summary) ImGui::PushStyleColor(ImGuiCol_Text, kAccentText);
        DrawCurrencyAmount(REQUISITION_SLIPS, reward);
        if (killCard.summary)
        {
            ImGui::PopStyleColor();
            ImGui::Separator();
            const char* reduced = missionSummary.outcome == SMR_KILL_OUTCOME_ABANDONED ? SMR_TEXT_KILL_REWARD_ABANDONED :
                missionSummary.outcome == SMR_KILL_OUTCOME_FAILED ? SMR_TEXT_KILL_REWARD_FAILED : nullptr;
            if (reduced)
            {
                ImGui::Text(SMR_TEXT_TEAM_KILL_COUNT, missionSummary.team_kills);
                ImGui::Text(SMR_TEXT_OWN_KILL_COUNT, missionSummary.own_kills);
                ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kWarning), reduced,
                    static_cast<unsigned>(SMR_KILL_REDUCED_PERCENT));
                ImGui::TextDisabled(SMR_TEXT_TIME_REWARD_NOT_PAID);
            }
            else
            {
                ImGui::Text(SMR_TEXT_TEAM_KILLS, missionSummary.team_kills,
                    static_cast<unsigned long long>(missionSummary.team));
                ImGui::Text(SMR_TEXT_OWN_KILLS, missionSummary.own_kills,
                    static_cast<unsigned long long>(missionSummary.mine));
                ImGui::Text(SMR_TEXT_KILL_REWARD_SHARE, missionSummary.players,
                    missionSummary.players == 1 ? "" : SMR_TEXT_PLURAL_S,
                    static_cast<unsigned long long>(missionSummary.share));
                ImGui::Text(SMR_TEXT_KILL_REWARD_BONUS, static_cast<unsigned long long>(missionSummary.bonus));
                if (missionSummary.time_bonus)
                    ImGui::Text(SMR_TEXT_TIME_REWARD, missionSummary.time_left_seconds / 60,
                        missionSummary.time_left_seconds % 60, static_cast<unsigned long long>(missionSummary.time_bonus));
            }
            ImGui::TextDisabled(SMR_TEXT_KILL_REWARD_BEFORE_CAP);
        }
    }
    TrackPanel(PositionPanel::KillReward);
    ImGui::End();
    ImGui::PopStyleVar();
}
}
