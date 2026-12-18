#include "equipment_settings.h"
#include "frontend_internal.h"
#include "../../config/equipment_import.h"
#include "../../text/settings.h"
#include "misc/cpp/imgui_stdlib.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>

namespace editorapp
{
using hfjson::Value;

using TargetIds = std::array<HfRef, std::size(kEquipmentTargets)>;
static constexpr struct CatalogWeapon { uint32_t id; const char* name; TargetIds targets; } loadoutItems[] = {
#include "smr_equipment_weapons.inc"
};

static const CatalogWeapon* FindCatalogWeapon(uint64_t id)
{
    const auto* found = std::find_if(std::begin(loadoutItems), std::end(loadoutItems),
        [id](const auto& item) { return item.id == id; });
    return found == std::end(loadoutItems) ? nullptr : found;
}

static HfContent FindContent(uint32_t kind, HfRef id)
{
    if (api->content && id)
        for (uint32_t i = 0;; ++i)
        {
            HfContent entry{};
            entry.size = sizeof entry;
            if (!api->content(mod, i, &entry)) break;
            if (entry.kind == kind && entry.id == id) return entry;
        }
    return {};
}

static HfRef ReadRecordLink(HfRef record, const HfField& field)
{
    HfLiveValue value{};
    return record && api->get_live && api->get_live(mod, record, &field, &value) ?
        static_cast<uint32_t>(value.base.number) : 0;
}

static TargetIds ResolveTargets(uint32_t item)
{
    if (const auto* weapon = FindCatalogWeapon(item)) return weapon->targets;
    const auto custom = FindContent(HF_KIND_ITEM, item);
    if (!custom.entity || !FindCatalogWeapon(custom.base)) return {};

    // Never point a modded weapon's upgrades at the vanilla records it inherits.
    const auto round = ReadRecordLink(custom.entity, HF_FIELD(ProjectileWeapon, projectile));
    auto damage = ReadRecordLink(round, HF_FIELD(ProjectileSettings, damage));
    if (custom.beam) damage = ReadRecordLink(custom.beam, HF_FIELD(BeamSettings, damage));
    if (custom.arc) damage = ReadRecordLink(custom.arc, HF_FIELD(ArcSettings, damage));
    if (custom.spray_damage) damage = custom.spray_damage;
    const auto explosion = FindContent(HF_KIND_EXPLOSION,
        ReadRecordLink(round, HF_FIELD(ProjectileSettings, impact_explosion))).id;
    const auto impact = ReadRecordLink(explosion, HF_FIELD(ExplosionSettings, damage));
    return {FindContent(HF_KIND_DAMAGE, damage).id, FindContent(HF_KIND_DAMAGE, impact).id, explosion, custom.entity};
}

static void FillWeaponTargets(Value& bindings, double item)
{
    if (item < 1 || item > UINT32_MAX || item != std::floor(item)) return;
    const auto ids = ResolveTargets(static_cast<uint32_t>(item));
    for (size_t i = 0; i < ids.size(); ++i)
        if (ids[i] && !bindings.Find(kEquipmentTargets[i]))
            bindings.At(kEquipmentTargets[i]) = Value::MakeString(std::to_string(ids[i]));
}

void FillEquipmentTargets(Value& root)
{
    for (auto& weapon : root.At("weapons").items)
        FillWeaponTargets(weapon.At("targets"), weapon.GetNumber("primary"));
}

static Value Object(std::initializer_list<std::pair<std::string, Value>> members = {})
{
    Value value;
    value.kind = Value::Object;
    value.members.assign(members);
    return value;
}

static Value List()
{
    Value value;
    value.kind = Value::Array;
    return value;
}

static std::string FieldId(const char* label)
{
    if (label[0] == '#' && label[1] == '#') return label;
    ImGui::TextWrapped("%s", label);
    return std::string("###") + label;
}

static bool EditText(Value& row, const char* key, const char* label, bool editable, bool multiline = false)
{
    const auto* old = row.Find(key);
    std::string text = old ? old->text : "";
    const auto id = FieldId(label);
    ImGui::SetNextItemWidth(-FLT_MIN);
    const ImGuiInputTextFlags flags = editable ? ImGuiInputTextFlags_None : ImGuiInputTextFlags_ReadOnly;
    if (!(multiline ? ImGui::InputTextMultiline(id.c_str(), &text, ImVec2(-1, ImGui::GetTextLineHeightWithSpacing() * 3), flags) :
        ImGui::InputText(id.c_str(), &text, flags))) return false;
    row.At(key) = Value::MakeString(text);
    return true;
}

static bool EditNumber(Value& row, const char* key, const char* label, bool editable, const char* hint = "")
{
    const auto* old = row.Find(key);
    std::string text = old ? old->text : "";
    const auto id = FieldId(label);
    ImGui::SetNextItemWidth(-FLT_MIN);
    const ImGuiInputTextFlags flags = ImGuiInputTextFlags_CharsScientific | (editable ? 0 : ImGuiInputTextFlags_ReadOnly);
    if (!ImGui::InputTextWithHint(id.c_str(), hint, &text, flags)) return false;
    if (text.empty()) row.Erase(key);
    else
    {
        auto& next = row.At(key);
        next.kind = Value::Number;
        next.text = std::move(text);
    }
    return true;
}

template<typename Draw>
static bool Pick(Value& row, const char* key, const char* label, bool editable, Draw draw)
{
    const auto current = row.GetString(key);
    const auto id = FieldId(label);
    ImGui::SetNextItemWidth(-FLT_MIN);
    const bool open = ImGui::BeginCombo(id.c_str(), current.c_str());
    if (!current.empty()) ImGui::SetItemTooltip("%s", current.c_str());
    if (!open) return false;
    bool changed = false;
    draw([&](const char* item) {
        const bool selected = ImGui::Selectable(item, current == item);
        if (editable && selected && current != item)
        {
            row.At(key) = Value::MakeString(item);
            changed = true;
        }
    });
    ImGui::EndCombo();
    return changed;
}

static const Value* Find(const std::vector<Value>& rows, const std::string& id)
{
    const auto found = std::find_if(rows.begin(), rows.end(), [&](const Value& row) { return row.GetString("id") == id; });
    return found == rows.end() ? nullptr : &*found;
}

static std::string NextId(const std::vector<Value>& rows, const char* prefix)
{
    for (size_t i = 1;; ++i)
    {
        auto id = std::string(prefix) + std::to_string(i);
        if (!Find(rows, id)) return id;
    }
}

static bool SelectRow(const char* id, const char* label, const std::vector<Value>& rows,
    const char* labelKey, size_t& selected)
{
    selected = std::min(selected, rows.size() - 1);
    auto title = rows[selected].GetString(labelKey, rows[selected].GetString("id"));
    if (title.empty()) title = SMR_TEXT_EQUIPMENT_UNNAMED;
    ImGui::TextWrapped("%s", label);
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (!ImGui::BeginCombo(id, title.c_str())) return false;
    bool changed = false;
    for (size_t i = 0; i < rows.size(); ++i)
    {
        auto name = rows[i].GetString(labelKey, rows[i].GetString("id"));
        if (name.empty()) name = SMR_TEXT_EQUIPMENT_UNNAMED;
        const auto choice = name + "###row-" + std::to_string(i);
        if (ImGui::Selectable(choice.c_str(), selected == i) && selected != i)
        {
            selected = i;
            changed = true;
        }
    }
    ImGui::EndCombo();
    if (changed) DiscardDeactivatedInput();
    return changed;
}

static void SameLineIfRoom(const char* label)
{
    const auto& style = ImGui::GetStyle();
    const float right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
    const float width = ImGui::CalcTextSize(label).x + 2 * style.FramePadding.x;
    if (right - ImGui::GetItemRectMax().x >= width + style.ItemSpacing.x) ImGui::SameLine();
}

static bool DrawPriceOverride(Value& row, unsigned currency, bool editable)
{
    ImGui::TextWrapped("%s", SMR_TEXT_EQUIPMENT_TIER_PRICE_OVERRIDE);
    auto* price = row.Find("price");
    auto draft = price ? *price : Object();
    const bool changed = EditNumber(draft, kEquipmentCurrencies[currency], kCurrencies[currency].name, editable,
        SMR_TEXT_SETTING_INHERIT);
    if (changed) row.At("price") = std::move(draft);
    return changed;
}

static bool DrawTierPrices(Value& prices, bool editable)
{
    bool changed = false;
    ImGui::BeginDisabled(!editable);
    for (const auto& tier : kEquipmentTiers)
    {
        ImGui::PushID(tier.id);
        const auto label = std::string(tier.name) + " - " + kCurrencies[tier.sample].name;
        changed |= EditNumber(prices.At(tier.id), kEquipmentCurrencies[tier.sample], label.c_str(), editable, "0");
        ImGui::PopID();
    }
    ImGui::EndDisabled();
    return changed;
}

static bool HasOwnCustomComponent(const Value& row, const HfContent& custom, const EquipmentEdit& edit)
{
    const auto* path = FindEquipmentPath(row.GetString("field"));
    if (!path || path->target != 3 || !custom.entity || edit.target != custom.entity) return true;
    if (!custom.base_entity || !api->component_record) return false;
    uint32_t stride;
    const auto own = api->component_record(edit.field.component, edit.target, &stride);
    return own && own != api->component_record(edit.field.component, custom.base_entity, &stride);
}

static bool CurrentEquipmentValue(const Value& row, const Value& bindings, const HfContent& custom, HfLiveValue& value)
{
    HfRef targets[4] = {};
    for (size_t i = 0; i < std::size(kEquipmentTargets); ++i)
        if (const auto* target = bindings.Find(kEquipmentTargets[i]))
            if (!ParseEquipmentTarget(*target, static_cast<unsigned>(i), targets[i])) return false;
    EquipmentEdit edit;
    std::string why;
    if (!ParseEquipmentEdit(row, targets, edit, why)) return false;
    if (edit.stat_edit) return api->get_stat && api->get_stat(mod, &edit.stat, &value);
    return HasOwnCustomComponent(row, custom, edit) && api->get_live &&
        api->get_live(mod, edit.target, &edit.field, &value);
}

static bool ImportOption(Value& option, const Value& bindings, const CatalogWeapon* weapon, EquipmentSettingsState& state)
{
    bool imported = false;
    if (!weapon) state.importMessage = SMR_TEXT_EQUIPMENT_IMPORT_UNSUPPORTED;
    else if (!api->build_id || !api->build_id()) state.importMessage = SMR_TEXT_EQUIPMENT_IMPORT_NO_BUILD;
    else imported = ImportEquipmentChanges(modsFolder, api->build_id(), weapon->name, bindings, option, state.importMessage);
    state.importError = !imported;
    if (!imported && api->log) api->log(mod, "Could not import equipment changes: %s", state.importMessage.c_str());
    if (imported)
    {
        state.edit = option.At("edits").items.size() - 1;
        DiscardDeactivatedInput();
    }
    return imported;
}

static bool DrawOptionEdit(Value& edit, const Value& bindings, const HfContent& custom, bool editable)
{
    ImGui::BeginDisabled(!editable);
    const auto* path = FindEquipmentPath(edit.GetString("field"));
    const auto* binding = edit.Find("binding", Value::Object);
    const bool projectile = binding ? !binding->GetString("pick").empty() : path && path->projectile;
    bool changed = false;
    if (!projectile)
        changed |= Pick(edit, "operation", SMR_TEXT_EQUIPMENT_OPERATION, editable, [&](auto item) {
            for (const char* op : kEquipmentOperations) item(op);
        });
    changed |= EditNumber(edit, "value", SMR_TEXT_EQUIPMENT_VALUE, editable);
    ImGui::EndDisabled();
    if (projectile)
    {
        ImGui::TextDisabled("?");
        ImGui::SetItemTooltip(SMR_TEXT_EQUIPMENT_PROJECTILE_HELP);
    }
    HfLiveValue current{};
    ImGui::PushTextWrapPos(0);
    if (CurrentEquipmentValue(edit, bindings, custom, current) && std::isfinite(current.now.number))
        ImGui::TextDisabled(SMR_TEXT_EQUIPMENT_CURRENT_VALUE, current.now.type == HF_TYPE_F32 ? 9 : 10,
            current.now.number);
    else
        ImGui::TextDisabled("%s", SMR_TEXT_EQUIPMENT_CURRENT_UNAVAILABLE);
    ImGui::TextDisabled("%s", SMR_TEXT_EQUIPMENT_FIELD_HELP);
    ImGui::PopTextWrapPos();
    return changed;
}

static bool DrawOption(Value& option, const Value& bindings, const HfContent& custom,
    const CatalogWeapon* weapon, EquipmentSettingsState& state, bool editable)
{
    ImGui::BeginDisabled(!editable);
    bool changed = EditText(option, "id", SMR_TEXT_EQUIPMENT_ID, editable);
    changed |= EditText(option, "name", SMR_TEXT_EQUIPMENT_NAME, editable);
    ImGui::TextWrapped("%s", SMR_TEXT_EQUIPMENT_DESCRIPTION);
    changed |= EditText(option, "description", "##description", editable, true);
    changed |= EditNumber(option, "sample_cost", SMR_TEXT_EQUIPMENT_SAMPLE_COST, editable, "-1");
    ImGui::EndDisabled();
    ImGui::PushTextWrapPos(0);
    ImGui::TextDisabled("%s", SMR_TEXT_EQUIPMENT_SAMPLE_COST_HELP);
    ImGui::PopTextWrapPos();
    ImGui::Separator();
    ImGui::TextWrapped("%s", SMR_TEXT_EQUIPMENT_EDITS);
    if (ShopButton(SMR_TEXT_EQUIPMENT_IMPORT, editable))
        changed |= ImportOption(option, bindings, weapon, state);
    auto& edits = option.At("edits").items;
    if (!edits.empty())
    {
        SameLineIfRoom(SMR_TEXT_EQUIPMENT_REMOVE_EDIT);
        if (ShopButton(SMR_TEXT_EQUIPMENT_REMOVE_EDIT, editable))
        {
            edits.erase(edits.begin() + std::min(state.edit, edits.size() - 1));
            if (!edits.empty()) state.edit = std::min(state.edit, edits.size() - 1);
            DiscardDeactivatedInput();
            changed = true;
        }
    }
    if (!state.importMessage.empty())
    {
        if (state.importError) ImGui::PushStyleColor(ImGuiCol_Text, kWarning);
        ImGui::TextWrapped("%s", state.importMessage.c_str());
        if (state.importError) ImGui::PopStyleColor();
    }
    if (edits.empty())
    {
        ImGui::TextWrapped("%s", SMR_TEXT_EQUIPMENT_NO_EDITS);
        return changed;
    }
    SelectRow("##equipment-edit", SMR_TEXT_EQUIPMENT_EDIT, edits, "field", state.edit);
    ImGui::PushID(static_cast<int>(state.edit));
    changed |= DrawOptionEdit(edits[state.edit], bindings, custom, editable);
    ImGui::PopID();
    return changed;
}

static bool DrawWeaponTier(Value& application, const Value& bindings, const HfContent& custom, const CatalogWeapon* weapon,
    const EquipmentTier& tier, EquipmentSettingsState& state, bool editable)
{
    ImGui::BeginDisabled(!editable);
    bool changed = DrawPriceOverride(application, tier.sample, editable);
    ImGui::EndDisabled();
    auto& options = application.At("options").items;
    if (ShopButton(SMR_TEXT_EQUIPMENT_ADD_OPTION, editable))
    {
        const auto id = NextId(options, "option_");
        options.push_back(Object({{"id", Value::MakeString(id)}, {"name", Value::MakeString(id)},
            {"description", Value::MakeString("")}, {"edits", List()}}));
        state.option = options.size() - 1;
        state.edit = 0;
        state.importMessage.clear();
        DiscardDeactivatedInput();
        changed = true;
    }
    if (!options.empty())
    {
        SameLineIfRoom(SMR_TEXT_EQUIPMENT_REMOVE_OPTION);
        if (ShopButton(SMR_TEXT_EQUIPMENT_REMOVE_OPTION, editable))
        {
            options.erase(options.begin() + std::min(state.option, options.size() - 1));
            if (!options.empty()) state.option = std::min(state.option, options.size() - 1);
            state.edit = 0;
            state.importMessage.clear();
            DiscardDeactivatedInput();
            changed = true;
        }
    }
    if (options.empty())
    {
        ImGui::TextWrapped("%s", SMR_TEXT_EQUIPMENT_NO_OPTIONS);
        return changed;
    }
    if (SelectRow("##equipment-option", SMR_TEXT_EQUIPMENT_OPTION, options, "name", state.option))
    {
        state.edit = 0;
        state.importMessage.clear();
    }
    ImGui::PushID(static_cast<int>(state.option));
    changed |= DrawOption(options[state.option], bindings, custom, weapon, state, editable);
    ImGui::PopID();
    return changed;
}

static void SelectWeapon(EquipmentSettingsState& state, const Value& weapon, size_t index)
{
    state.weapon = index;
    state.tier = state.option = state.edit = 0;
    state.initialized = true;
    state.importMessage.clear();
    if (const auto* applications = weapon.Find("tiers"))
        for (size_t i = 0; i < std::size(kEquipmentTiers); ++i)
            if (std::any_of(applications->items.begin(), applications->items.end(), [&](const Value& row) {
                return row.GetString("id") == kEquipmentTiers[i].id;
            }))
            {
                state.tier = i;
                break;
            }
}

static bool DrawWeapon(Value& weapon, EquipmentSettingsState& state, bool editable)
{
    ImGui::BeginDisabled(!editable);
    bool changed = EditText(weapon, "name", SMR_TEXT_EQUIPMENT_NAME, editable);
    const double previous = weapon.GetNumber("primary");
    const bool itemEdited = EditNumber(weapon, "primary", SMR_TEXT_EQUIPMENT_ITEM_ID, editable);
    ImGui::EndDisabled();
    const double item = weapon.GetNumber("primary");
    auto& bindings = weapon.At("targets");
    if (itemEdited)
    {
        if (item != previous) bindings = Object();
        FillWeaponTargets(bindings, item);
        changed = true;
    }
    const auto* catalog = item >= 1 && item <= UINT32_MAX && item == std::floor(item) ?
        FindCatalogWeapon(static_cast<uint32_t>(item)) : nullptr;
    const auto custom = item >= 1 && item <= UINT32_MAX && item == std::floor(item) && !catalog ?
        FindContent(HF_KIND_ITEM, static_cast<uint32_t>(item)) : HfContent{};
    ImGui::TextWrapped("%s", SMR_TEXT_EQUIPMENT_TARGETS);
    for (const char* target : kEquipmentTargets)
        if (const auto* binding = bindings.Find(target); binding && !binding->IsNull())
            ImGui::TextWrapped("%s: %s", target, binding->text.c_str());
    ImGui::Separator();
    ImGui::TextWrapped("%s", SMR_TEXT_EQUIPMENT_TIER);
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::BeginCombo("##equipment-tier", kEquipmentTiers[state.tier].name))
    {
        for (size_t i = 0; i < std::size(kEquipmentTiers); ++i)
            if (ImGui::Selectable(kEquipmentTiers[i].name, state.tier == i) && state.tier != i)
            {
                state.tier = i;
                state.option = state.edit = 0;
                state.importMessage.clear();
                DiscardDeactivatedInput();
            }
        ImGui::EndCombo();
    }
    auto& applications = weapon.At("tiers").items;
    const auto& tier = kEquipmentTiers[state.tier];
    ImGui::PushID(tier.id);
    const auto application = std::find_if(applications.begin(), applications.end(),
        [&](const Value& row) { return row.GetString("id") == tier.id; });
    if (application != applications.end()) changed |= DrawWeaponTier(*application, bindings, custom, catalog, tier, state, editable);
    else
    {
        auto draft = Object({{"id", Value::MakeString(tier.id)}, {"options", List()}});
        if (DrawWeaponTier(draft, bindings, custom, catalog, tier, state, editable))
        {
            applications.push_back(std::move(draft));
            changed = true;
        }
    }
    ImGui::PopID();
    return changed;
}

static bool AddWeapon(std::vector<Value>& weapons, bool editable)
{
    static ImGuiTextFilter filter;
    if (!BeginLoadoutPicker(SMR_TEXT_EQUIPMENT_ADD_WEAPON, "weapon-picker", SMR_TEXT_EQUIPMENT_FIND_WEAPON, filter, editable))
        return false;
    uint32_t chosen = 0;
    const char* name = nullptr;
    auto draw = [&](uint32_t id, const char* title) {
        if (!title || !*title || !filter.PassFilter(title) || std::any_of(weapons.begin(), weapons.end(),
                [id](const Value& weapon) { return weapon.GetNumber("primary") == id; })) return;
        const auto label = std::string(title) + "###" + std::to_string(id);
        if (ImGui::Selectable(label.c_str())) { chosen = id; name = title; }
    };
    for (const auto& item : loadoutItems) draw(item.id, item.name);
    if (api->content)
        for (uint32_t i = 0;; ++i)
        {
            HfContent entry{};
            entry.size = sizeof entry;
            if (!api->content(mod, i, &entry)) break;
            if (entry.kind == HF_KIND_ITEM && entry.id && entry.id <= UINT32_MAX && FindCatalogWeapon(entry.base))
                draw(static_cast<uint32_t>(entry.id), entry.title && *entry.title ? entry.title : entry.name);
        }
    ImGui::Separator();
    if (ImGui::Selectable(SMR_TEXT_EQUIPMENT_MANUAL_WEAPON)) name = SMR_TEXT_EQUIPMENT_UNNAMED;
    ImGui::EndPopup();
    if (!name) return false;
    auto bindings = Object();
    FillWeaponTargets(bindings, chosen);
    weapons.push_back(Object({{"name", Value::MakeString(name)}, {"primary", Value::MakeNumber(chosen, true)},
        {"targets", std::move(bindings)}, {"tiers", List()}}));
    return true;
}

static bool DrawWeapons(Value& root, EquipmentSettingsState& state, bool editable)
{
    auto& weapons = root.At("weapons").items;
    bool changed = AddWeapon(weapons, editable);
    if (changed)
    {
        SelectWeapon(state, weapons.back(), weapons.size() - 1);
        DiscardDeactivatedInput();
    }
    if (!weapons.empty())
    {
        if (!state.initialized || state.weapon >= weapons.size())
            SelectWeapon(state, weapons[std::min(state.weapon, weapons.size() - 1)],
                std::min(state.weapon, weapons.size() - 1));
        SameLineIfRoom(SMR_TEXT_EQUIPMENT_REMOVE_WEAPON);
        if (ShopButton(SMR_TEXT_EQUIPMENT_REMOVE_WEAPON, editable))
        {
            weapons.erase(weapons.begin() + state.weapon);
            DiscardDeactivatedInput();
            changed = true;
            state.initialized = false;
            if (!weapons.empty())
            {
                const auto next = std::min(state.weapon, weapons.size() - 1);
                SelectWeapon(state, weapons[next], next);
            }
        }
    }
    if (weapons.empty())
    {
        ImGui::TextWrapped("%s", SMR_TEXT_EQUIPMENT_NO_WEAPONS);
        return changed;
    }
    if (SelectRow("##equipment-weapon", SMR_TEXT_EQUIPMENT_WEAPON, weapons, "name", state.weapon))
        SelectWeapon(state, weapons[state.weapon], state.weapon);
    ImGui::Separator();
    ImGui::PushID(static_cast<int>(state.weapon));
    changed |= DrawWeapon(weapons[state.weapon], state, editable);
    ImGui::PopID();
    return changed;
}

bool DrawEquipmentSettings(Value& root, EquipmentSettingsState& state, bool editable)
{
    bool changed = false;
    const bool compact = CompactSettingsTabs({SMR_TEXT_EQUIPMENT_TIERS, SMR_TEXT_EQUIPMENT_WEAPONS, SMR_TEXT_EQUIPMENT_GUIDE});
    const auto prices = SettingsTabLabel(SMR_TEXT_EQUIPMENT_TIERS, SMR_TEXT_SETTINGS_TAB_PRICES, compact);
    const auto weapons = SettingsTabLabel(SMR_TEXT_EQUIPMENT_WEAPONS, SMR_TEXT_SETTINGS_TAB_UPGRADES, compact);
    const auto guide = SettingsTabLabel(SMR_TEXT_EQUIPMENT_GUIDE, SMR_TEXT_EQUIPMENT_GUIDE, compact);
    if (ImGui::BeginTabBar("Equipment settings"))
    {
        const bool showPrices = ImGui::BeginTabItem(prices.c_str());
        if (compact) ImGui::SetItemTooltip("%s", SMR_TEXT_EQUIPMENT_TIERS);
        if (showPrices)
        {
            ImGui::TextWrapped("%s", SMR_TEXT_EQUIPMENT_PRICES_HELP);
            changed |= DrawTierPrices(root.At("tier_prices"), editable);
            ImGui::EndTabItem();
        }
        const bool showWeapons = ImGui::BeginTabItem(weapons.c_str());
        if (compact) ImGui::SetItemTooltip("%s", SMR_TEXT_EQUIPMENT_WEAPONS);
        if (showWeapons)
        {
            ImGui::TextWrapped("%s", SMR_TEXT_EQUIPMENT_WEAPONS_HELP);
            changed |= DrawWeapons(root, state, editable);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem(guide.c_str()))
        {
            for (const char* text : {SMR_TEXT_EQUIPMENT_GUIDE_1, SMR_TEXT_EQUIPMENT_GUIDE_2, SMR_TEXT_EQUIPMENT_GUIDE_3,
                    SMR_TEXT_EQUIPMENT_GUIDE_4, SMR_TEXT_EQUIPMENT_GUIDE_5, SMR_TEXT_EQUIPMENT_GUIDE_6,
                    SMR_TEXT_EQUIPMENT_GUIDE_SHARED, SMR_TEXT_EQUIPMENT_GUIDE_SHARING, SMR_TEXT_EQUIPMENT_GUIDE_PATH})
            {
                ImGui::TextWrapped("%s", text);
                ImGui::Spacing();
            }
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    return changed;
}
}
