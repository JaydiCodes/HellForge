#include <cstdio>
#include "imgui.h"
#include "debug_frontend.h"
#include "debug_menu.h"
#include "theme.h"

namespace
{
ImGuiTextFilter filter;
DbgCategory weaponCategory = DBG_PRIMARY;
bool reuse = true;

void Projectile(uint32_t type)
{
    const char* name = DbgProjectileName(type);
    if (!type) ImGui::TextDisabled("-");
    else if (name) ImGui::TextWrapped("%u  %s", type, name);
    else ImGui::Text("%u", type);
}

void Result(const DbgCheck& check)
{
    switch (check.result)
    {
    case DBG_SWAP_OK: ImGui::TextColored(ImVec4(0.45f, 0.9f, 0.45f, 1), "OK"); break;
    case DBG_SWAP_WRONG: ImGui::TextColored(ImVec4(1, 0.4f, 0.35f, 1), "NOT FIRED"); break;
    case DBG_SWAP_UNRESOLVED: ImGui::TextColored(ImVec4(1, 0.75f, 0.3f, 1), "Unknown"); break;
    default: ImGui::TextDisabled("No swap"); break;
    }
}

void Items(DbgCategory category, const DbgStatus& status)
{
    size_t count;
    const DbgItem* items = DbgItems(&count);
    const bool enabled = status.available && status.state != DBG_WORKING;
    bool any = false;
    if (category >= DBG_SUPPORT)
    {
        ImGui::Checkbox("Replace my last pick", &reuse);
        ImGui::TextWrapped("%s", !reuse ? "Each pick is added to your list with its own code, cooldown and uses." :
            category == DBG_OFFENSE ? "One slot, called with right x5. No cooldown or use limit. Eagles are always added." :
            "One slot, called with right x5. No cooldown or use limit.");
    }
    filter.Draw("Filter", 260.0f);
    if (ImGui::BeginChild("items"))
    {
        ImGui::BeginDisabled(!enabled);
        for (const bool modded : {true, false})
            for (size_t i = 0; i < count; ++i)
            {
                const DbgItem& item = items[i];
                if (item.category != category || (item.mod != nullptr) != modded ||
                    (!filter.PassFilter(item.name) && !(modded && filter.PassFilter(item.mod)))) continue;
                any = true;
                ImGui::PushID(static_cast<int>(i));
                if (ImGui::Selectable(item.name)) DbgRequest(&item, reuse);
                if (modded)
                {
                    ImGui::SameLine();
                    ImGui::TextDisabled("%s", item.mod);
                }
                ImGui::PopID();
            }
        ImGui::EndDisabled();
        if (!any) ImGui::TextDisabled("Nothing to show.");
    }
    ImGui::EndChild();
}

void Checks()
{
    ImGui::TextWrapped("Hold a weapon to check it. Sentry, drone and vehicle guns a mod changed appear when they spawn.");
    if (jdmenu::Button("Clear", true)) DbgClearChecks();
    DbgCheck checks[DBG_MAX_CHECKS];
    const size_t count = DbgChecks(checks, DBG_MAX_CHECKS);
    if (!ImGui::BeginTable("checks", 5, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_ScrollY))
        return;
    ImGui::TableSetupScrollFreeze(0, 1);
    for (const char* column : {"Weapon", "Base game", "Record", "Fires", "Swap"}) ImGui::TableSetupColumn(column);
    ImGui::TableHeadersRow();
    for (size_t i = 0; i < count; ++i)
    {
        const DbgCheck& check = checks[i];
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::TextWrapped("%s%s", check.name, check.held ? " (held)" : "");
        ImGui::TableNextColumn();
        Projectile(check.base);
        ImGui::TableNextColumn();
        Projectile(check.expected);
        ImGui::TableNextColumn();
        Projectile(check.fired);
        ImGui::TableNextColumn();
        Result(check);
    }
    ImGui::EndTable();
}
}

void DebugMenuOpened() { filter.Clear(); }

void DebugMenuDraw()
{
    DbgStatus status;
    DbgGetStatus(&status);
    ImGui::TextWrapped("%s", status.message[0] ? status.message : "Pick something to add.");
    if (status.entries >= 0) ImGui::TextDisabled("Mission stratagem list: %d of %d", status.entries, DBG_MISSION_ENTRIES);
    if (!ImGui::BeginTabBar("debug")) return;
    if (ImGui::BeginTabItem("Weapons"))
    {
        const struct { const char* label; DbgCategory category; } groups[] = {
            {"Primary", DBG_PRIMARY}, {"Sidearm", DBG_SIDEARM}, {"Support", DBG_SUPPORT_WEAPON}};
        for (const auto& group : groups)
        {
            if (ImGui::RadioButton(group.label, weaponCategory == group.category)) weaponCategory = group.category;
            ImGui::SameLine();
        }
        ImGui::NewLine();
        Items(weaponCategory, status);
        ImGui::EndTabItem();
    }
    if (ImGui::BeginTabItem("Support")) { Items(DBG_SUPPORT, status); ImGui::EndTabItem(); }
    if (ImGui::BeginTabItem("Defense")) { Items(DBG_DEFENSE, status); ImGui::EndTabItem(); }
    if (ImGui::BeginTabItem("Offense")) { Items(DBG_OFFENSE, status); ImGui::EndTabItem(); }
    if (ImGui::BeginTabItem("Projectiles")) { Checks(); ImGui::EndTabItem(); }
    ImGui::EndTabBar();
}
