#include "frontend_internal.h"
#include "../../config/config_path.h"
#include "json.h"
#include "imgui_internal.h"
#include "misc/cpp/imgui_stdlib.h"
#include <algorithm>

namespace editorapp
{
struct ConfigDraft
{
    const char* name;
    hfjson::Value values, defaults;
    std::string error, savedText, defaultText;
    bool loaded = false;
    bool editable = false;
    bool dirty = false;
    bool modified = false;
};

static std::vector<ConfigDraft> drafts;

void ResetConfigDrafts() { drafts.clear(); }

static bool ResetSettingButton(const hfjson::Value* original, bool modified)
{
    const auto cursor = ImGui::GetCursorScreenPos();
    const float padding = ImGui::GetStyle().FramePadding.y;
    const float side = ImGui::GetFrameHeight();
    ImGui::ItemSize(ImVec2(side, side), padding);
    ImGui::BeginDisabled(!modified);
    const bool pressed = ImGui::CloseButton(ImGui::GetID("##reset-setting"), ImVec2(cursor.x + padding, cursor.y + padding))
        && !(GImGui->CurrentItemFlags & ImGuiItemFlags_Disabled);
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip | ImGuiHoveredFlags_AllowWhenDisabled))
    {
        if (original) ImGui::SetTooltip("Reset to default: %s", original->text.c_str());
        else ImGui::SetTooltip("Remove this custom entry (no shipped value).");
    }
    ImGui::EndDisabled();
    return pressed;
}

static void DiscardDeactivatedInput()
{
    // ImGui can replay the last text edit after focus moves from the field to a reset button.
    GImGui->InputTextDeactivatedState.ID = 0;
}

static bool DrawSettings(hfjson::Value& object, const hfjson::Value* defaults)
{
    bool changed = false;
    for (auto it = object.members.begin(); it != object.members.end();)
    {
        auto& member = *it;
        ImGui::PushID(member.first.c_str());
        auto& value = member.second;
        const auto* original = defaults ? defaults->Find(member.first) : nullptr;
        bool remove = false;
        if (value.kind == hfjson::Value::Object)
        {
            if (ImGui::TreeNode("section", "%s", member.first.c_str()))
            {
                const bool childChanged = DrawSettings(value, original);
                changed |= childChanged;
                remove = childChanged && !original && value.members.empty();
                ImGui::TreePop();
            }
        }
        else if (value.kind == hfjson::Value::Number || (original && original->IsNull() && value.IsNull()))
        {
            constexpr ImGuiInputTextFlags flags = ImGuiInputTextFlags_CharsScientific | ImGuiInputTextFlags_AutoSelectAll;
            ImGui::SetNextItemWidth(UiPixels(125));
            if (original && original->IsNull())
            {
                if (ImGui::InputTextWithHint("##value", "Inherit", &value.text, flags))
                {
                    value.kind = value.text.empty() ? hfjson::Value::Null : hfjson::Value::Number;
                    changed = true;
                }
            }
            else changed |= ImGui::InputText("##value", &value.text, flags);
            bool modified = !original || original->kind != value.kind || original->text != value.text;
            ImGui::SameLine();
            if (ResetSettingButton(original, modified))
            {
                DiscardDeactivatedInput();
                if (original) value = *original;
                else remove = true;
                changed = true;
                modified = false;
            }
            ImGui::SameLine();
            ImGui::AlignTextToFramePadding();
            if (modified) ImGui::PushStyleColor(ImGuiCol_Text, kAccentText);
            ImGui::Text("%s%s", member.first.c_str(), modified ? (original ? " (modified)" : " (custom)") : "");
            if (modified) ImGui::PopStyleColor();
        }
        else
            ImGui::Text("%s: unsupported value", member.first.c_str());
        ImGui::PopID();
        if (remove) it = object.members.erase(it);
        else ++it;
    }
    return changed;
}

static void LogConfigError(const ConfigDraft& draft)
{
    if (api->log) api->log(mod, "Spend My Resources settings %s: %s", draft.name, draft.error.c_str());
}

static bool DrawFileToolbar(ConfigDraft& draft, bool onShip)
{
    const float height = ImGui::GetFrameHeight() + 2 * ImGui::GetStyle().WindowPadding.y;
    bool resetFile = false;
    if (ImGui::BeginChild("Settings toolbar", ImVec2(0, height), ImGuiChildFlags_Borders,
            ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse))
    {
        if (ShopButton("Save this file", draft.editable && draft.dirty && onShip, true))
        {
            draft.error.clear();
            if (SaveEditableConfig(draft.name, draft.values, draft.error))
            {
                draft.savedText = hfjson::Write(draft.values);
                draft.dirty = false;
                SmrRequestConfigApply(mod, draft.name);
            }
            else LogConfigError(draft);
        }
        ImGui::SameLine();
        resetFile = ShopButton("Reset file to defaults", draft.editable && draft.modified && onShip);
        ImGui::SetItemTooltip("Stage the shipped settings and remove custom entries. Save this file to keep the reset.");
        if (draft.dirty)
        {
            ImGui::SameLine();
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kAccentText), "Unsaved changes");
        }
    }
    ImGui::EndChild();
    return resetFile;
}

static void DrawFileStatus(const ConfigDraft& draft, bool onShip)
{
    // Messages can wrap or appear after saving without moving the editor beneath them.
    const float height = 2 * ImGui::GetTextLineHeightWithSpacing();
    if (ImGui::BeginChild("Settings status", ImVec2(0, height)))
    {
        if (!draft.error.empty())
        {
            ImGui::PushStyleColor(ImGuiCol_Text, kWarning);
            ImGui::TextWrapped("%s", draft.error.c_str());
            ImGui::PopStyleColor();
        }
        if (draft.editable)
        {
            if (!onShip) ImGui::TextWrapped("Configuration changes can only be saved and applied on the ship.");
            char status[384];
            const auto state = SmrConfigApplyStatus(draft.name, status, sizeof status);
            if (state != SMR_CONFIG_UNCHANGED)
            {
                const bool warning = state == SMR_CONFIG_FAILED || state == SMR_CONFIG_RESTART;
                if (warning) ImGui::PushStyleColor(ImGuiCol_Text, kWarning);
                ImGui::TextWrapped("%s", status);
                if (warning) ImGui::PopStyleColor();
            }
        }
    }
    ImGui::EndChild();
}

static void DrawFile(ConfigDraft& draft)
{
    if (!draft.loaded)
    {
        draft.loaded = true;
        draft.editable = ReadEditableConfig(draft.name, draft.values, draft.error) &&
            ReadDefaultConfig(draft.name, draft.defaults, draft.error);
        if (draft.editable)
        {
            draft.savedText = hfjson::Write(draft.values);
            draft.defaultText = hfjson::Write(draft.defaults);
            draft.modified = draft.savedText != draft.defaultText;
        }
        else LogConfigError(draft);
    }
    const bool onShip = api->game_state(mod) == HF_STATE_SHIP;
    const bool resetFile = DrawFileToolbar(draft, onShip);
    DrawFileStatus(draft, onShip);
    if (!draft.editable) return;
    bool changed = false;
    if (ImGui::BeginChild("Settings fields"))
    {
        if (draft.values.members.empty())
            ImGui::TextWrapped("This file has no entries. Add entries to the JSON file with the game closed.");
        ImGui::BeginDisabled(!onShip);
        changed = DrawSettings(draft.values, &draft.defaults);
        ImGui::EndDisabled();
    }
    ImGui::EndChild();
    if (resetFile)
    {
        DiscardDeactivatedInput();
        draft.values = draft.defaults;
    }
    if (changed || resetFile)
    {
        const auto text = hfjson::Write(draft.values);
        draft.dirty = text != draft.savedText;
        draft.modified = text != draft.defaultText;
        draft.error.clear();
    }
}

void ConfigFrame(float width, float height)
{
    if (drafts.empty())
        for (size_t i = 0; const char* name = ConfigFileName(i); ++i)
            drafts.push_back(ConfigDraft{name, {}, {}, {}, {}, {}});
    const ShopTheme theme;
    ImGui::SetNextWindowPos(ImVec2(width * 0.5f, height * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(std::min(UiPixels(1020), width), std::min(UiPixels(700), height)), ImGuiCond_Always);
    if (ImGui::Begin("Spend My Resources - Settings", nullptr,
            ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize |
            ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse))
    {
        UiScaleControls();
        UiFontControls();
        if (ShopButton("Adjust panel positions", true)) OpenLayout();
        ImGui::SameLine();
        ImGui::TextWrapped("%s or Esc closes settings and discards unsaved edits.", LayoutKeyLabel());
        LayoutSaveStatus();
        ImGui::Separator();
        if (ImGui::BeginTabBar("Configuration files", ImGuiTabBarFlags_FittingPolicyScroll))
        {
            if (ImGui::BeginTabItem("ui-layout.json"))
            {
                ImGui::TextUnformatted("Shortcut changes apply immediately.");
                LayoutShortcuts();
                ImGui::EndTabItem();
            }
            for (auto& draft : drafts)
            {
                // Reserve the dirty marker's width even when a file has no pending edits.
                ImGui::SetNextItemWidth(ImGui::TabItemCalcSize(draft.name, true).x);
                const auto flags = draft.dirty ? ImGuiTabItemFlags_UnsavedDocument : ImGuiTabItemFlags_None;
                if (!ImGui::BeginTabItem(draft.name, nullptr, flags)) continue;
                DrawFile(draft);
                ImGui::EndTabItem();
            }
            ImGui::EndTabBar();
        }
    }
    ImGui::End();
}
}
