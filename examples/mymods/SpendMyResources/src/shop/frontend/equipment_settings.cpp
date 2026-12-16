#include "equipment_settings.h"
#include "frontend_internal.h"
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

static bool EditText(Value& row, const char* key, const char* label, bool multiline = false)
{
    const auto* old = row.Find(key);
    std::string text = old ? old->text : "";
    const auto id = FieldId(label);
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (!(multiline ? ImGui::InputTextMultiline(id.c_str(), &text, ImVec2(-1, ImGui::GetTextLineHeightWithSpacing() * 3)) :
        ImGui::InputText(id.c_str(), &text))) return false;
    row.At(key) = Value::MakeString(text);
    return true;
}

static bool EditNumber(Value& row, const char* key, const char* label, const char* hint = "")
{
    const auto* old = row.Find(key);
    std::string text = old ? old->text : "";
    const auto id = FieldId(label);
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (!ImGui::InputTextWithHint(id.c_str(), hint, &text, ImGuiInputTextFlags_CharsScientific)) return false;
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
static bool Pick(Value& row, const char* key, const char* label, Draw draw)
{
    const auto current = row.GetString(key);
    const auto id = FieldId(label);
    ImGui::SetNextItemWidth(-FLT_MIN);
    const bool open = ImGui::BeginCombo(id.c_str(), current.c_str());
    if (!current.empty()) ImGui::SetItemTooltip("%s", current.c_str());
    if (!open) return false;
    bool changed = false;
    draw([&](const char* item) {
        if (ImGui::Selectable(item, current == item) && current != item)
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

template<typename Draw, typename Add>
static bool Rows(std::vector<Value>& rows, const char* labelKey, Draw draw, Add add)
{
    bool changed = false;
    for (size_t i = 0; i < rows.size(); ++i)
    {
        ImGui::PushID(static_cast<int>(i));
        auto& row = rows[i];
        const auto label = row.GetString(labelKey, row.GetString("id"));
        const char* title = label.empty() ? SMR_TEXT_EQUIPMENT_UNNAMED : label.c_str();
        const auto& style = ImGui::GetStyle();
        const float available = ImGui::GetContentRegionAvail().x;
        const float arrowWidth = ImGui::GetFontSize() + 2 * style.FramePadding.x;
        const float removeWidth = ImGui::CalcTextSize(SMR_TEXT_EQUIPMENT_REMOVE).x + 2 * style.FramePadding.x;
        const bool inlineRemove = arrowWidth + ImGui::CalcTextSize(title).x + style.ItemSpacing.x + removeWidth <= available;
        const auto wrapped = WrapLabel(title, std::max(1.0f, available - arrowWidth));
        const bool open = ImGui::TreeNodeEx("row", ImGuiTreeNodeFlags_AllowOverlap, "%s",
            wrapped.c_str());
        if (inlineRemove) ImGui::SameLine();
        const bool erase = ShopButton(SMR_TEXT_EQUIPMENT_REMOVE, true);
        if (open)
        {
            if (!erase) changed |= draw(row);
            ImGui::TreePop();
        }
        ImGui::PopID();
        if (erase)
        {
            rows.erase(rows.begin() + i);
            return true;
        }
    }
    return add() || changed;
}

static bool DrawPriceOverride(Value& row, unsigned currency)
{
    if (!ImGui::TreeNode(SMR_TEXT_EQUIPMENT_PRICE)) return false;
    auto* price = row.Find("price");
    auto draft = price ? *price : Object();
    const bool changed = EditNumber(draft, kEquipmentCurrencies[currency], kCurrencies[currency].name,
        SMR_TEXT_SETTING_INHERIT);
    if (changed) row.At("price") = std::move(draft);
    ImGui::TreePop();
    return changed;
}

static bool DrawTierPrices(Value& prices)
{
    bool changed = false;
    for (const auto& tier : kEquipmentTiers)
        if (ImGui::TreeNode(tier.id, "%s", tier.name))
        {
            changed |= EditNumber(prices.At(tier.id), kEquipmentCurrencies[tier.sample], kCurrencies[tier.sample].name, "0");
            ImGui::TreePop();
        }
    return changed;
}

static bool DrawOption(Value& option, const Value& bindings, const HfContent& custom)
{
    bool changed = EditText(option, "id", SMR_TEXT_EQUIPMENT_ID);
    changed |= EditText(option, "name", SMR_TEXT_EQUIPMENT_NAME);
    ImGui::TextWrapped("%s", SMR_TEXT_EQUIPMENT_DESCRIPTION);
    changed |= EditText(option, "description", "##description", true);
    changed |= EditNumber(option, "sample_cost", SMR_TEXT_EQUIPMENT_SAMPLE_COST, "-1");
    auto& edits = option.At("edits").items;
    const auto editableTarget = [&](const EquipmentFieldPath& path) -> HfRef {
        const auto* target = bindings.Find(kEquipmentTargets[path.target]);
        HfRef id;
        if (!target || !ParseEquipmentTarget(*target, path.target, id) || !id) return 0;
        if (!custom.entity || id != custom.entity || path.target != 3) return id;
        if (!custom.base_entity || !api->component_record) return 0;
        uint32_t stride;
        const auto own = api->component_record(path.field.component, id, &stride);
        return own && own != api->component_record(path.field.component, custom.base_entity, &stride) ? id : 0;
    };
    changed |= Rows(edits, "field", [&](Value& edit) {
        bool edited = Pick(edit, "field", SMR_TEXT_EQUIPMENT_FIELD, [&](auto item) {
            for (size_t i = 0; const auto* path = EquipmentPath(i); ++i)
                if (editableTarget(*path)) item(path->path);
        });
        const auto* path = FindEquipmentPath(edit.GetString("field"));
        const bool projectile = path && path->projectile;
        if (projectile && edited) edit.At("operation") = Value::MakeString("set");
        if (!projectile)
            edited |= Pick(edit, "operation", SMR_TEXT_EQUIPMENT_OPERATION, [&](auto item) {
                for (const char* op : kEquipmentOperations) item(op);
            });
        edited |= EditNumber(edit, "value", SMR_TEXT_EQUIPMENT_VALUE);
        if (projectile)
        {
            ImGui::TextDisabled("?");
            ImGui::SetItemTooltip(SMR_TEXT_EQUIPMENT_PROJECTILE_HELP);
        }
        const HfRef target = path ? editableTarget(*path) : 0;
        HfLiveValue current{};
        ImGui::PushTextWrapPos(0);
        if (target && api->get_live && api->get_live(mod, target, &path->field, &current) &&
            std::isfinite(current.now.number))
            ImGui::TextDisabled(SMR_TEXT_EQUIPMENT_CURRENT_VALUE, path->field.type == HF_TYPE_F32 ? 9 : 10,
                current.now.number);
        else
            ImGui::TextDisabled("%s", SMR_TEXT_EQUIPMENT_CURRENT_UNAVAILABLE);
        ImGui::PopTextWrapPos();
        return edited;
    }, [&] {
        size_t i = 0;
        const auto* field = EquipmentPath(i);
        while (field && !editableTarget(*field)) field = EquipmentPath(++i);
        const bool add = ShopButton(SMR_TEXT_EQUIPMENT_ADD_EDIT, field && edits.size() < SMR_MAX_EQUIPMENT_EDITS);
        if (!field)
        {
            ImGui::TextWrapped("%s", SMR_TEXT_EQUIPMENT_ADD_EDIT_NEEDS_TARGET);
            return false;
        }
        if (!add) return false;
        edits.push_back(Object({{"field", Value::MakeString(field->path)}, {"operation", Value::MakeString("set")},
            {"value", Value::MakeNumber(0, true)}}));
        return true;
    });
    return changed;
}

static bool DrawWeaponTier(Value& application, const Value& bindings, const HfContent& custom, const EquipmentTier& tier)
{
    const bool price = DrawPriceOverride(application, tier.sample);
    auto& options = application.At("options").items;
    return Rows(options, "name", [&](Value& option) {
        return DrawOption(option, bindings, custom);
    }, [&] {
        if (!ShopButton(SMR_TEXT_EQUIPMENT_ADD_OPTION, true)) return false;
        const auto id = NextId(options, "option_");
        options.push_back(Object({{"id", Value::MakeString(id)}, {"name", Value::MakeString(id)},
            {"description", Value::MakeString("")}, {"edits", List()}}));
        return true;
    }) || price;
}

static bool DrawWeapon(Value& weapon)
{
    bool changed = EditText(weapon, "name", SMR_TEXT_EQUIPMENT_NAME);
    const double previous = weapon.GetNumber("primary");
    const bool itemEdited = EditNumber(weapon, "primary", SMR_TEXT_EQUIPMENT_ITEM_ID);
    const double item = weapon.GetNumber("primary");
    auto& bindings = weapon.At("targets");
    if (itemEdited)
    {
        if (item != previous) bindings = Object();
        FillWeaponTargets(bindings, item);
        changed = true;
    }
    const auto custom = item >= 1 && item <= UINT32_MAX && item == std::floor(item) && !FindCatalogWeapon(static_cast<uint32_t>(item)) ?
        FindContent(HF_KIND_ITEM, static_cast<uint32_t>(item)) : HfContent{};
    if (ImGui::TreeNode(SMR_TEXT_EQUIPMENT_TARGETS))
    {
        for (const char* target : kEquipmentTargets)
            if (const auto* binding = bindings.Find(target); binding && !binding->IsNull())
                ImGui::TextWrapped("%s: %s", target, binding->text.c_str());
        ImGui::TreePop();
    }
    auto& applications = weapon.At("tiers").items;
    for (const auto& tier : kEquipmentTiers)
        if (ImGui::TreeNode(tier.id, "%s", tier.name))
        {
            const auto application = std::find_if(applications.begin(), applications.end(),
                [&](const Value& row) { return row.GetString("id") == tier.id; });
            if (application != applications.end()) changed |= DrawWeaponTier(*application, bindings, custom, tier);
            else
            {
                auto draft = Object({{"id", Value::MakeString(tier.id)}, {"options", List()}});
                if (DrawWeaponTier(draft, bindings, custom, tier))
                {
                    applications.push_back(std::move(draft));
                    changed = true;
                }
            }
            ImGui::TreePop();
        }
    return changed;
}

static bool AddWeapon(std::vector<Value>& weapons)
{
    static ImGuiTextFilter filter;
    if (!BeginLoadoutPicker(SMR_TEXT_EQUIPMENT_ADD_WEAPON, "weapon-picker", SMR_TEXT_EQUIPMENT_FIND_WEAPON, filter))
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

bool DrawEquipmentSettings(Value& root)
{
    ImGui::TextWrapped("%s", SMR_TEXT_EQUIPMENT_SETTINGS_HELP);
    bool changed = false;
    if (ImGui::TreeNode(SMR_TEXT_EQUIPMENT_TIERS))
    {
        changed |= DrawTierPrices(root.At("tier_prices"));
        ImGui::TreePop();
    }
    if (ImGui::TreeNode(SMR_TEXT_EQUIPMENT_WEAPONS))
    {
        auto& weapons = root.At("weapons").items;
        changed |= Rows(weapons, "name", [&](Value& weapon) {
            return DrawWeapon(weapon);
        }, [&] { return AddWeapon(weapons); });
        ImGui::TreePop();
    }
    return changed;
}
}
