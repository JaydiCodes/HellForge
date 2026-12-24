#include <algorithm>
#include "imgui.h"
#include "jammer_frontend.h"
#include "jammer_settings.h"
#include "theme.h"

namespace
{
JammerSettings saved, draft;
bool initialized, saveFailed;

bool SameSettings(const JammerSettings& left, const JammerSettings& right)
{
    return left.minimum_radius == right.minimum_radius && left.base_range == right.base_range &&
        left.extra_range == right.extra_range && left.pulse_ms == right.pulse_ms &&
        left.block_range == right.block_range && left.outward_pulse == right.outward_pulse;
}

// Returns whether either control is still being edited.
bool Slider(const char* label, const char* id, int* value, int minimum, int maximum,
    const char* format, const char* unit)
{
    ImGui::TextWrapped("%s (min %d, max %d %s)", label, minimum, maximum, unit);
    const ImGuiStyle& style = ImGui::GetStyle();
    const float fieldWidth = std::max(ImGui::GetFrameHeight() * 3.0f,
        ImGui::CalcTextSize("00000").x + 2.0f * style.FramePadding.x);
    const bool inlineField = ImGui::GetContentRegionAvail().x >= 2.0f * fieldWidth + style.ItemSpacing.x;
    bool editing = false;
    ImGui::SetNextItemWidth(inlineField ? -fieldWidth - style.ItemSpacing.x : -1.0f);
    ImGui::SliderInt(id, value, minimum, maximum, format, ImGuiSliderFlags_AlwaysClamp);
    editing |= ImGui::IsItemActive();
    if (inlineField) ImGui::SameLine();
    ImGui::SetNextItemWidth(inlineField ? fieldWidth : -1.0f);
    ImGui::PushID(id);
    if (ImGui::InputInt("##value", value, 0, 0)) *value = std::clamp(*value, minimum, maximum);
    editing |= ImGui::IsItemActive();
    ImGui::PopID();
    return editing;
}
}

void JammerMenuOpened()
{
    const bool retainDraft = initialized && !SameSettings(draft, saved);
    JammerGetSettings(&saved);
    if (!retainDraft) draft = saved;
    initialized = true;
}

void JammerMenuDraw()
{
    if (!initialized) JammerMenuOpened();
    ImGui::TextWrapped("The hard-block radius changes between its minimum and maximum. "
        "The maximum cannot exceed the base range, which sets how far scrambling reaches. "
        "Each extra tower increases both the hard-block maximum and the scramble range. "
        "Drag a slider or type a value; limits can depend on the other settings.");
    ImGui::Spacing();
    Slider("Minimum hard-block radius", "##minimum-radius", &draft.minimum_radius,
        JAMMER_MINIMUM_RADIUS_MIN, std::min({JAMMER_MINIMUM_RADIUS_MAX, draft.block_range, draft.base_range}), "%d m", "m");
    Slider("Maximum hard-block radius", "##block-range", &draft.block_range,
        draft.minimum_radius, draft.base_range, "%d m", "m");
    const int maximumBase = std::min(JAMMER_BASE_RANGE_MAX,
        JAMMER_MAX_EFFECTIVE_RANGE - (JAMMER_MAX_TOWERS - 1) * draft.extra_range);
    const bool editingBase = Slider("Base range", "##base-range", &draft.base_range,
        std::max(JAMMER_BASE_RANGE_MIN, draft.minimum_radius), maximumBase, "%d m", "m");
    // Wait for the edit to finish: partly typed or dragged values must not shrink the hard block.
    if (!editingBase) draft.block_range = std::min(draft.block_range, draft.base_range);
    const int maximumExtra = std::min(JAMMER_EXTRA_RANGE_MAX,
        (JAMMER_MAX_EFFECTIVE_RANGE - draft.base_range) / (JAMMER_MAX_TOWERS - 1));
    Slider("Extra range per tower", "##extra-range", &draft.extra_range,
        JAMMER_EXTRA_RANGE_MIN, maximumExtra, "%d m", "m");
    bool outward = draft.outward_pulse != 0;
    if (ImGui::Checkbox("Pulse outward", &outward)) draft.outward_pulse = outward;
    ImGui::TextWrapped("%s", outward ?
        "On: the hard block grows from the minimum to the maximum each interval, then resets." :
        "Off: the hard block picks a random radius each interval. Longer radii are rarer.");
    Slider("Pulse interval", "##pulse-interval", &draft.pulse_ms,
        JAMMER_PULSE_MS_MIN, JAMMER_PULSE_MS_MAX, "%d ms", "ms");
    const bool dirty = !SameSettings(draft, saved);
    if (jdmenu::Button("Save settings", dirty, true))
    {
        draft.block_range = std::min(draft.block_range, draft.base_range);
        saveFailed = !JammerSaveSettings(&draft);
        if (!saveFailed) saved = draft;
    }
    ImGui::SameLine();
    if (jdmenu::Button("Discard", dirty))
    {
        draft = saved;
        saveFailed = false;
    }
    ImGui::SameLine();
    if (jdmenu::Button("Defaults", true))
    {
        draft = {JAMMER_DEFAULT_MINIMUM_RADIUS, JAMMER_DEFAULT_BASE_RANGE,
            JAMMER_DEFAULT_EXTRA_RANGE, JAMMER_DEFAULT_PULSE_MS, JAMMER_DEFAULT_BLOCK_RANGE,
            JAMMER_DEFAULT_OUTWARD_PULSE};
        saveFailed = false;
    }
    if (saveFailed) ImGui::TextWrapped("Could not save settings. Active values are unchanged.");
    else if (!SameSettings(draft, saved)) ImGui::TextDisabled("Unsaved changes.");
    else ImGui::TextDisabled("Changes apply after saving.");
}
