#include "frontend_internal.h"
#include "../../config/config_path.h"
#include "json.h"
#include "misc/cpp/imgui_stdlib.h"
#include <algorithm>

namespace editorapp
{
struct ConfigDraft
{
    const char* name;
    hfjson::Value values;
    std::string error;
    bool loaded = false;
    bool editable = false;
    bool dirty = false;
};

static std::vector<ConfigDraft> drafts;

void ResetConfigDrafts() { drafts.clear(); }

static bool DrawSettings(hfjson::Value& object)
{
    bool changed = false;
    int index = 0;
    for (auto& member : object.members)
    {
        ImGui::PushID(index++);
        auto& value = member.second;
        if (value.kind == hfjson::Value::Object)
        {
            if (ImGui::TreeNode("section", "%s", member.first.c_str()))
            {
                changed |= DrawSettings(value);
                ImGui::TreePop();
            }
        }
        else if (value.kind == hfjson::Value::Number)
        {
            ImGui::SetNextItemWidth(125);
            changed |= ImGui::InputText("##value", &value.text,
                ImGuiInputTextFlags_CharsScientific | ImGuiInputTextFlags_AutoSelectAll);
            ImGui::SameLine();
            ImGui::TextUnformatted(member.first.c_str());
        }
        else
            ImGui::Text("%s: unsupported value", member.first.c_str());
        ImGui::PopID();
    }
    return changed;
}

static void LogConfigError(const ConfigDraft& draft)
{
    if (api->log) api->log(mod, "Spend My Resources settings %s: %s", draft.name, draft.error.c_str());
}

static void DrawFile(ConfigDraft& draft)
{
    if (!draft.loaded)
    {
        draft.loaded = true;
        draft.editable = ReadEditableConfig(draft.name, draft.values, draft.error);
        if (!draft.editable) LogConfigError(draft);
    }
    if (draft.editable)
    {
        const bool onShip = api->game_state(mod) == HF_STATE_SHIP;
        if (ShopButton("Save this file", draft.dirty && onShip, true))
        {
            draft.error.clear();
            if (SaveEditableConfig(draft.name, draft.values, draft.error))
            {
                draft.dirty = false;
                SmrRequestConfigApply(mod, draft.name);
            }
            else LogConfigError(draft);
        }
        ImGui::SameLine();
        if (draft.dirty) ImGui::TextUnformatted("Unsaved changes");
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
    if (!draft.error.empty())
    {
        ImGui::PushStyleColor(ImGuiCol_Text, kWarning);
        ImGui::TextWrapped("%s", draft.error.c_str());
        ImGui::PopStyleColor();
    }
    if (!draft.editable) return;
    if (ImGui::BeginChild("Settings fields"))
    {
        if (draft.values.members.empty())
            ImGui::TextWrapped("This file has no entries. Add entries to the JSON file with the game closed.");
        ImGui::BeginDisabled(api->game_state(mod) != HF_STATE_SHIP);
        draft.dirty |= DrawSettings(draft.values);
        ImGui::EndDisabled();
    }
    ImGui::EndChild();
}

void ConfigFrame(float width, float height)
{
    if (drafts.empty())
        for (size_t i = 0; const char* name = ConfigFileName(i); ++i)
            drafts.push_back({name, {}, {}});
    const ShopTheme theme;
    ImGui::SetNextWindowPos(ImVec2(width * 0.5f, height * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(std::min(1020.0f, width), std::min(700.0f, height)), ImGuiCond_Always);
    if (ImGui::Begin("Spend My Resources - Settings", nullptr,
            ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove))
    {
        if (ImGui::Button("Adjust panel positions")) OpenLayout();
        ImGui::SameLine();
        ImGui::TextWrapped("%s or Esc closes settings and discards unsaved edits.", LayoutKeyLabel());
        LayoutSaveStatus();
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
