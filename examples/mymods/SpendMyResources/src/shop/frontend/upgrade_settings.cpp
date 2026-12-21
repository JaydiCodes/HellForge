#include "upgrade_settings.h"
#include "frontend_internal.h"
#include "../../config/equipment_config.h"
#include "../../gameplay/stratagem_catalog.h"
#include "../../gameplay/stratagem_fields.h"
#include "../../text/settings.h"
#include <algorithm>
#include <cfloat>
#include <cstring>
#include <iterator>

namespace editorapp
{
using hfjson::Value;

enum class ChoiceNames { Plain, Tier, Destroyer, Perk, Effect };
struct Choice { std::string key, label; };
static std::string ChoiceName(const std::string& key, ChoiceNames names)
{
    static constexpr const char* destroyer[] = {"", "orbital", "eagle", "defensive", "support", "extra_slot"};
    static constexpr const char* perks[] = {"", "primary_tradeoff", "secondary_tradeoff", "grenade_kit",
        "armored", "sprinter", "endurance", "auto_stim", "field_medic", "hellnaut"};
    static_assert(std::size(destroyer) == SMR_UPGRADE_COUNT);
    static_assert(std::size(perks) == SMR_PERK_COUNT);
    if (names == ChoiceNames::Tier)
        for (const auto& tier : kEquipmentTiers)
            if (key == tier.id) return tier.name;
    if (names == ChoiceNames::Destroyer)
        for (size_t i = 1; i < std::size(destroyer); ++i)
            if (key == destroyer[i]) return UpgradeName(static_cast<SmrUpgrade>(i));
    if (names == ChoiceNames::Perk)
        for (size_t i = 1; i < std::size(perks); ++i)
            if (key == perks[i]) return PerkName(static_cast<SmrHelldiverPerk>(i));
    if (names == ChoiceNames::Effect)
        for (size_t i = 1; i < std::size(kStratagemEffectKeys); ++i)
            if (key == kStratagemEffectKeys[i]) return StratagemEffectName(static_cast<SmrStratagemEffect>(i));
    return SettingName(key);
}

static const Value* ObjectChild(const Value* object, const std::string& key)
{
    if (!object || object->kind != Value::Object) return nullptr;
    const auto* child = object->Find(key);
    return child && child->kind == Value::Object ? child : nullptr;
}

static Value* ObjectChild(Value* object, const std::string& key)
{
    if (!object || object->kind != Value::Object) return nullptr;
    auto* child = object->Find(key);
    return child && child->kind == Value::Object ? child : nullptr;
}

static void AddChoices(std::vector<Choice>& choices, const Value* object, ChoiceNames names, bool objectsOnly)
{
    if (!object || object->kind != Value::Object) return;
    for (const auto& member : object->members)
    {
        if (objectsOnly && member.second.kind != Value::Object) continue;
        if (std::any_of(choices.begin(), choices.end(), [&](const auto& choice) { return choice.key == member.first; }))
            continue;
        choices.push_back({member.first, ChoiceName(member.first, names)});
    }
}

static bool SelectChoice(const char* id, const char* label, const std::vector<Choice>& choices, std::string& selected)
{
    ImGui::TextWrapped("%s", label);
    if (choices.empty())
    {
        ImGui::TextDisabled("%s", SMR_TEXT_SETTINGS_EMPTY_GROUP);
        const bool changed = !selected.empty();
        selected.clear();
        if (changed) DiscardDeactivatedInput();
        return changed;
    }
    auto current = std::find_if(choices.begin(), choices.end(), [&](const auto& choice) { return choice.key == selected; });
    bool changed = current == choices.end();
    if (changed)
    {
        current = choices.begin();
        selected = current->key;
    }
    ImGui::SetNextItemWidth(-FLT_MIN);
    const bool open = ImGui::BeginCombo(id, current->label.c_str());
    ImGui::SetItemTooltip("%s", current->label.c_str());
    if (open)
    {
        for (const auto& choice : choices)
        {
            const auto row = choice.label + "###" + choice.key;
            if (ImGui::Selectable(row.c_str(), selected == choice.key) && selected != choice.key)
            {
                selected = choice.key;
                changed = true;
            }
        }
        ImGui::EndCombo();
    }
    if (changed) DiscardDeactivatedInput();
    return changed;
}

static bool IsCurrency(const std::string& key)
{
    return std::any_of(std::begin(kEquipmentCurrencies), std::end(kEquipmentCurrencies),
        [&](const char* currency) { return key == currency; });
}

enum class Fields { All, Prices, Effects };

static bool DrawFields(Value& object, const Value* defaults, Fields fields, bool inherit, bool editable,
    const char* prefix = nullptr)
{
    bool changed = false;
    ImGui::BeginDisabled(!editable);
    for (auto it = object.members.begin(); it != object.members.end();)
    {
        auto& member = *it;
        if (member.second.kind == Value::Object ||
            (fields == Fields::Prices && !IsCurrency(member.first)) ||
            (fields == Fields::Effects && IsCurrency(member.first)))
        {
            ++it;
            continue;
        }
        const auto label = prefix ? std::string(prefix) + " - " + SettingName(member.first) : SettingName(member.first);
        const auto* original = defaults ? defaults->Find(member.first) : nullptr;
        bool remove = false;
        ImGui::PushID(member.first.c_str());
        changed |= DrawConfigField(member.first, label, member.second, original, editable, true, inherit, remove);
        ImGui::PopID();
        if (member.first == "sample_cost")
        {
            ImGui::PushTextWrapPos(0);
            ImGui::TextDisabled("%s", SMR_TEXT_UPGRADE_SAMPLE_COST_HELP);
            ImGui::PopTextWrapPos();
        }
        if (remove) it = object.members.erase(it);
        else ++it;
    }
    ImGui::EndDisabled();
    return changed;
}

static bool DrawDestroyer(Value& root, const Value& defaults, UpgradeSettingsState& state, bool editable)
{
    bool changed = false;
    const bool compact = CompactSettingsTabs({SMR_TEXT_UPGRADE_PRICES, SMR_TEXT_DESTROYER_OPTIONS});
    if (!ImGui::BeginTabBar("Upgrade settings")) return false;
    for (const auto& tab : {std::pair{SMR_TEXT_UPGRADE_PRICES, Fields::Prices},
             std::pair{SMR_TEXT_DESTROYER_OPTIONS, Fields::Effects}})
    {
        const auto label = SettingsTabLabel(tab.first,
            tab.second == Fields::Prices ? SMR_TEXT_SETTINGS_TAB_PRICES : SMR_TEXT_SETTINGS_TAB_UPGRADES, compact);
        const bool show = ImGui::BeginTabItem(label.c_str());
        if (compact) ImGui::SetItemTooltip("%s", tab.first);
        if (!show) continue;
        if (tab.second == Fields::Prices) ImGui::TextWrapped("%s", SMR_TEXT_UPGRADE_PRICES_HELP);
        std::vector<Choice> choices;
        AddChoices(choices, &root, ChoiceNames::Destroyer, true);
        SelectChoice("##upgrade-item", SMR_TEXT_UPGRADE_CHOICE, choices, state.item);
        auto* section = ObjectChild(&root, state.item);
        if (section)
        {
            ImGui::PushID(state.item.c_str());
            changed |= DrawFields(*section, ObjectChild(&defaults, state.item), tab.second, false, editable);
            ImGui::PopID();
        }
        ImGui::EndTabItem();
    }
    ImGui::EndTabBar();
    return changed;
}

static bool DrawTierPrices(Value& root, const Value& defaults, bool editable)
{
    bool changed = false;
    for (const auto& tier : kEquipmentTiers)
    {
        auto* section = ObjectChild(&root, tier.id);
        if (!section) continue;
        ImGui::PushID(tier.id);
        changed |= DrawFields(*section, ObjectChild(&defaults, tier.id), Fields::Prices, false, editable, tier.name);
        ImGui::PopID();
    }
    return changed;
}

static Value* SelectTier(Value& root, UpgradeSettingsState& state)
{
    std::vector<Choice> choices;
    AddChoices(choices, &root, ChoiceNames::Tier, true);
    if (SelectChoice("##upgrade-tier", SMR_TEXT_EQUIPMENT_TIER, choices, state.tier))
    {
        state.option.clear();
        state.field.clear();
        state.nativeField.clear();
    }
    return ObjectChild(&root, state.tier);
}

static bool DrawHelldiverOptions(Value& root, const Value& defaults, UpgradeSettingsState& state, bool editable)
{
    auto* tier = SelectTier(root, state);
    if (!tier) return false;
    const auto* originalTier = ObjectChild(&defaults, state.tier);
    std::vector<Choice> choices;
    AddChoices(choices, tier, ChoiceNames::Perk, true);
    SelectChoice("##upgrade-option", SMR_TEXT_EQUIPMENT_OPTION, choices, state.option);
    auto* option = ObjectChild(tier, state.option);
    if (!option) return false;
    ImGui::PushID(state.tier.c_str());
    ImGui::PushID(state.option.c_str());
    const bool changed = DrawFields(*option, ObjectChild(originalTier, state.option), Fields::All, false, editable);
    ImGui::PopID();
    ImGui::PopID();
    return changed;
}

static void AddStratagemChoices(std::vector<Choice>& choices, const Value& root)
{
    for (const auto& tier : root.members)
    {
        AddChoices(choices, ObjectChild(&tier.second, "effects"), ChoiceNames::Plain, true);
        AddChoices(choices, ObjectChild(&tier.second, "sample_costs"), ChoiceNames::Plain, true);
    }
}

static bool HasStratagem(const Value* tier, const std::string& item)
{
    return ObjectChild(ObjectChild(tier, "effects"), item) || ObjectChild(ObjectChild(tier, "sample_costs"), item);
}

static std::string FirstStratagemTier(const Value& root, const Value& defaults, const std::string& item)
{
    for (const auto& tier : kEquipmentTiers)
        if (HasStratagem(ObjectChild(&root, tier.id), item) || HasStratagem(ObjectChild(&defaults, tier.id), item))
            return tier.id;
    return {};
}

static bool DrawStratagemCost(Value& tier, const Value* defaults, const std::string& item,
    const std::string& option, bool editable)
{
    auto* costs = ObjectChild(&tier, "sample_costs");
    auto* entries = ObjectChild(costs, item);
    const auto* current = entries ? entries->Find(option) : nullptr;
    const auto* originalEntries = ObjectChild(ObjectChild(defaults, "sample_costs"), item);
    const auto* original = originalEntries ? originalEntries->Find(option) : nullptr;
    const auto inherited = Value::MakeNumber(-1, true);
    Value value = current ? *current : inherited;
    const auto* comparison = original ? original : current ? nullptr : &inherited;
    bool remove = false;
    ImGui::BeginDisabled(!editable);
    ImGui::PushID("sample_cost");
    const bool changed = DrawConfigField("sample_cost", SMR_TEXT_EQUIPMENT_SAMPLE_COST, value,
        comparison, editable, true, false, remove);
    ImGui::PopID();
    ImGui::EndDisabled();
    ImGui::PushTextWrapPos(0);
    ImGui::TextDisabled("%s", SMR_TEXT_UPGRADE_SAMPLE_COST_HELP);
    ImGui::PopTextWrapPos();
    if (!changed) return false;
    if (remove && entries)
    {
        entries->Erase(option);
        if (entries->members.empty())
        {
            costs->Erase(item);
            if (costs->members.empty()) tier.Erase("sample_costs");
        }
    }
    else if (!remove)
        tier.At("sample_costs").At(item).At(option) = std::move(value);
    return true;
}

static bool StratagemInheritedValue(const Value& root, const UpgradeSettingsState& state,
    std::string& value, std::string& error)
{
    size_t index = 0, effect = 1;
    while (index < STRATAGEM_UPGRADE_COUNT && state.item != kStratagemUpgrades[index].name) ++index;
    while (effect < std::size(kStratagemEffectKeys) && state.option != kStratagemEffectKeys[effect]) ++effect;
    SmrStratagemValue field;
    if (index == STRATAGEM_UPGRADE_COUNT || effect == std::size(kStratagemEffectKeys) ||
        !StratagemValueField(static_cast<SmrStratagemEffect>(effect), state.field, field))
    {
        error = SMR_TEXT_STRATAGEM_UNKNOWN_FIELD;
        return false;
    }
    const auto text = hfjson::Write(root);
    const SmrConfigInput input = {text.c_str(), nullptr};
    SmrStratagemTuning tuning;
    char detail[256];
    if (!SmrLoadStratagemConfig(&tuning, detail, sizeof detail, &input))
    {
        error = detail;
        return false;
    }
    tuning.effects[index][effect].set &= ~(1u << field);
    value = Value::MakeNumber(SmrStratagemEffectValue(&tuning, index,
        static_cast<SmrStratagemEffect>(effect), field), false).text;
    return true;
}

static bool StratagemBehaviorField(SmrStratagemEffect effect, const std::string& field)
{
    if (effect == SMR_STRAT_RAILCANNON_REPEAT) return field == "delay_ms";
    if (effect == SMR_STRAT_EAGLE_REPEAT)
        return field == "delay_ms" || field == "distance_min" || field == "distance_max" ||
            field == "angle_min_degrees" || field == "angle_max_degrees";
    return SmrIsGatlingTargeting(effect) && (field == "search_radius" || field == "tracking_speed");
}

static bool DrawStratagemEffects(Value& root, Value& tier, const Value* defaults,
    UpgradeSettingsState& state, bool editable)
{
    auto* effects = ObjectChild(&tier, "effects");
    auto* entries = ObjectChild(effects, state.item);
    auto* values = ObjectChild(entries, state.option);
    const auto* original = ObjectChild(ObjectChild(ObjectChild(defaults, "effects"), state.item), state.option);
    Value inherited;
    if (!values && original)
    {
        inherited = *original;
        for (auto& field : inherited.members) field.second = {};
        values = &inherited;
    }
    size_t effect = 1;
    while (effect < std::size(kStratagemEffectKeys) && state.option != kStratagemEffectKeys[effect]) ++effect;
    if (effect == std::size(kStratagemEffectKeys)) return false;
    std::vector<Choice> fields;
    for (const auto* source : {original, static_cast<const Value*>(values)})
    {
        if (!source || source->kind != Value::Object) continue;
        for (const auto& member : source->members)
            if (StratagemBehaviorField(static_cast<SmrStratagemEffect>(effect), member.first) &&
                std::none_of(fields.begin(), fields.end(), [&](const auto& field) { return field.key == member.first; }))
                fields.push_back({member.first, SettingName(member.first)});
    }
    if (fields.empty()) return false;
    ImGui::Separator();
    ImGui::TextWrapped("%s", SMR_TEXT_STRATAGEM_BEHAVIOR_SETTINGS);
    ImGui::PushID("effects");
    SelectChoice("##upgrade-field", SMR_TEXT_EQUIPMENT_EDIT, fields, state.field);
    auto* current = values ? values->Find(state.field) : nullptr;
    const auto* originalField = original ? original->Find(state.field) : nullptr;
    Value value = current ? *current : Value{};
    std::string hint, error;
    const bool hasHint = StratagemInheritedValue(root, state, hint, error);
    bool remove = false;
    ImGui::BeginDisabled(!editable);
    ImGui::PushID(state.field.c_str());
    const bool changed = DrawConfigField(state.field, SMR_TEXT_EQUIPMENT_VALUE, value, originalField,
        editable, true, true, remove, hasHint ? hint.c_str() : nullptr);
    ImGui::PopID();
    ImGui::EndDisabled();
    ImGui::PushTextWrapPos(0);
    if (hasHint) ImGui::TextDisabled(SMR_TEXT_STRATAGEM_VALUE_HELP, hint.c_str());
    else ImGui::TextDisabled(SMR_TEXT_STRATAGEM_VALUE_UNAVAILABLE, error.c_str());
    ImGui::PopTextWrapPos();
    ImGui::PopID();
    if (!changed) return false;
    if (remove) values->Erase(state.field);
    else values->At(state.field) = std::move(value);
    if (values == &inherited)
        tier.At("effects").At(state.item).At(state.option) = std::move(inherited);
    else if (values->members.empty())
    {
        entries->Erase(state.option);
        if (entries->members.empty())
        {
            effects->Erase(state.item);
            if (effects->members.empty()) tier.Erase("effects");
        }
    }
    return true;
}

static bool DrawStratagemNativeFields(Value& root, Value& tier, UpgradeSettingsState& state, bool editable)
{
    size_t row = 0, effect = 1;
    while (row < STRATAGEM_UPGRADE_COUNT && state.item != kStratagemUpgrades[row].name) ++row;
    while (effect < std::size(kStratagemEffectKeys) && state.option != kStratagemEffectKeys[effect]) ++effect;
    if (row == STRATAGEM_UPGRADE_COUNT || effect == std::size(kStratagemEffectKeys)) return false;

    Value inherited = root;
    for (const auto& tierName : kEquipmentTiers)
        if (auto* section = ObjectChild(&inherited, tierName.id)) section->Erase("field_overrides");
    SmrStratagemTuning tuning;
    char detail[256];
    if (!ReadStratagemInheritedConfig(hfjson::Write(inherited), &tuning, detail, sizeof detail))
    {
        ImGui::TextWrapped(SMR_TEXT_STRATAGEM_VALUE_UNAVAILABLE, detail);
        return false;
    }
    SmrStratagemFieldEdit edits[SMR_STRATAGEM_EDIT_LIMIT];
    const auto selectedEffect = static_cast<SmrStratagemEffect>(effect);
    auto count = SmrStratagemFieldEdits(&tuning, row, kStratagemUpgrades[row].type, selectedEffect, edits);
    if (!count) return false;
    auto* overrides = ObjectChild(&tier, "field_overrides");
    auto* entries = ObjectChild(ObjectChild(overrides, state.item), state.option);
    if (entries)
        for (const auto& entry : entries->members)
            for (int candidate = 0; candidate < SMR_STRATAGEM_FIELD_COUNT; ++candidate)
            {
                const auto field = static_cast<SmrStratagemField>(candidate);
                if (SmrOptionalJumpField(selectedEffect, field) && entry.first == SmrStratagemFieldSpecAt(field)->path)
                    SmrAppendStratagemField(&tuning, row, selectedEffect, field, SMR_STRAT_OP_PERCENT, 0, 0, 0, edits, &count);
            }
    std::vector<Choice> choices;
    for (size_t i = 0; i < count; ++i)
    {
        const auto* spec = SmrStratagemFieldSpecAt(edits[i].field);
        choices.push_back({spec->path, spec->path});
    }
    ImGui::Separator();
    ImGui::TextWrapped("%s", SMR_TEXT_EQUIPMENT_EDITS);
    ImGui::PushID("native-fields");
    SelectChoice("##stratagem-native-field", SMR_TEXT_EQUIPMENT_EDIT, choices, state.nativeField);
    size_t selected = 0;
    while (selected < count && state.nativeField != SmrStratagemFieldSpecAt(edits[selected].field)->path) ++selected;
    if (selected == count)
    {
        ImGui::PopID();
        return false;
    }
    const auto& inheritedEdit = edits[selected];
    const auto* spec = SmrStratagemFieldSpecAt(inheritedEdit.field);
    const auto* stored = entries ? entries->Find(state.nativeField) : nullptr;
    const auto* current = stored && stored->kind == Value::Object ? stored : nullptr;
    auto operation = current ? current->GetString("operation") : SmrStratagemOpName(inheritedEdit.operation);
    const auto* savedValue = current ? current->Find("value") : nullptr;
    Value value = savedValue ? *savedValue : Value{};
    const auto inheritedNumber = Value::MakeNumber(inheritedEdit.value, false);
    const Value inherit;
    ImGui::BeginDisabled(!editable);
    ImGui::TextWrapped("%s", SMR_TEXT_EQUIPMENT_OPERATION);
    ImGui::SetNextItemWidth(-FLT_MIN);
    bool changed = false;
    if (ImGui::BeginCombo("##field-operation", operation.c_str()))
    {
        for (unsigned i = 0; i <= SMR_STRAT_OP_ADD; ++i)
        {
            if (spec->reference && i != SMR_STRAT_OP_SET) continue;
            const char* name = SmrStratagemOpName(static_cast<SmrStratagemOp>(i));
            if (ImGui::Selectable(name, operation == name) && operation != name)
            {
                operation = name;
                if (value.IsNull()) value = inheritedNumber;
                changed = true;
            }
        }
        ImGui::EndCombo();
    }
    ImGui::PushID(state.nativeField.c_str());
    bool remove = false;
    changed |= DrawConfigField("value", SMR_TEXT_EQUIPMENT_VALUE, value, current ? nullptr : &inherit,
        editable, true, true, remove, inheritedNumber.text.c_str());
    ImGui::PopID();
    ImGui::EndDisabled();
    const auto& upgrade = kStratagemUpgrades[row];
    const HfRef target = SmrStratagemTargetRef(spec->target, upgrade.type, upgrade.payload);
    HfLiveValue live{};
    const bool hasCurrent = target && api->get_live && api->get_live(mod, target, spec->field, &live);
    DrawCurrentValue(hasCurrent ? &live : nullptr);
    ImGui::TextDisabled(SMR_TEXT_STRATAGEM_FIELD_INHERITED,
        SmrStratagemOpName(inheritedEdit.operation), inheritedNumber.text.c_str());
    if (inheritedEdit.conditional) ImGui::TextWrapped("%s", SMR_TEXT_STRATAGEM_FIELD_CONDITIONAL);
    if (effect == SMR_STRAT_JUMP_RAPID || effect == SMR_STRAT_JUMP_RANGE || effect == SMR_STRAT_JUMP_ASSAULT)
        ImGui::TextWrapped("%s", SMR_TEXT_STRATAGEM_JUMP_COMBINATION);
    ImGui::PopID();
    if (!changed) return false;
    if (remove || value.IsNull())
    {
        if (entries)
        {
            entries->Erase(state.nativeField);
            if (entries->members.empty())
            {
                auto* item = ObjectChild(overrides, state.item);
                item->Erase(state.option);
                if (item->members.empty()) overrides->Erase(state.item);
            }
        }
    }
    else
    {
        Value field;
        field.kind = Value::Object;
        field.At("operation") = Value::MakeString(operation);
        field.At("value") = std::move(value);
        tier.At("field_overrides").At(state.item).At(state.option).At(state.nativeField) = std::move(field);
    }
    return true;
}

static bool DrawStratagemOptions(Value& root, const Value& defaults, UpgradeSettingsState& state, bool editable)
{
    std::vector<Choice> items;
    AddStratagemChoices(items, root);
    AddStratagemChoices(items, defaults);
    if (SelectChoice("##upgrade-item", SMR_TEXT_STRATAGEM_CHOICE, items, state.item))
    {
        state.tier = FirstStratagemTier(root, defaults, state.item);
        state.option.clear();
        state.field.clear();
        state.nativeField.clear();
    }
    auto* tier = SelectTier(root, state);
    if (!tier) return false;
    const auto* originalTier = ObjectChild(&defaults, state.tier);
    std::vector<Choice> options;
    const Value* sections[] = {tier, originalTier};
    for (const auto* section : sections)
    {
        AddChoices(options, ObjectChild(ObjectChild(section, "effects"), state.item), ChoiceNames::Effect, false);
        AddChoices(options, ObjectChild(ObjectChild(section, "sample_costs"), state.item), ChoiceNames::Effect, false);
    }
    if (options.empty())
    {
        ImGui::TextWrapped("%s", SMR_TEXT_STRATAGEM_NO_OPTIONS);
        return false;
    }
    if (SelectChoice("##upgrade-option", SMR_TEXT_EQUIPMENT_OPTION, options, state.option))
    {
        state.field.clear();
        state.nativeField.clear();
    }
    ImGui::PushID(state.tier.c_str());
    ImGui::PushID(state.item.c_str());
    ImGui::PushID(state.option.c_str());
    bool changed = DrawStratagemCost(*tier, originalTier, state.item, state.option, editable);
    changed |= DrawStratagemNativeFields(root, *tier, state, editable);
    changed |= DrawStratagemEffects(root, *tier, originalTier, state, editable);
    ImGui::PopID();
    ImGui::PopID();
    ImGui::PopID();
    return changed;
}

bool IsUpgradeSettings(const char* name)
{
    return !strcmp(name, "destroyer-upgrades.json") || !strcmp(name, "helldiver-upgrades.json") ||
        !strcmp(name, "stratagem-upgrades.json");
}

bool DrawUpgradeSettings(const char* name, Value& root, const Value& defaults, UpgradeSettingsState& state, bool editable)
{
    if (!strcmp(name, "destroyer-upgrades.json")) return DrawDestroyer(root, defaults, state, editable);
    const bool stratagem = !strcmp(name, "stratagem-upgrades.json");
    const char* upgrades = stratagem ? SMR_TEXT_STRATAGEM_OPTIONS : SMR_TEXT_HELLDIVER_OPTIONS;
    const bool compact = CompactSettingsTabs({SMR_TEXT_EQUIPMENT_TIERS, upgrades});
    const auto pricesTab = SettingsTabLabel(SMR_TEXT_EQUIPMENT_TIERS, SMR_TEXT_SETTINGS_TAB_PRICES, compact);
    const auto upgradesTab = SettingsTabLabel(upgrades, SMR_TEXT_SETTINGS_TAB_UPGRADES, compact);
    bool changed = false;
    if (ImGui::BeginTabBar("Upgrade settings"))
    {
        const bool showPrices = ImGui::BeginTabItem(pricesTab.c_str());
        if (compact) ImGui::SetItemTooltip("%s", SMR_TEXT_EQUIPMENT_TIERS);
        if (showPrices)
        {
            ImGui::TextWrapped("%s", stratagem ? SMR_TEXT_STRATAGEM_PRICES_HELP : SMR_TEXT_EQUIPMENT_PRICES_HELP);
            changed |= DrawTierPrices(root, defaults, editable);
            ImGui::EndTabItem();
        }
        const bool showUpgrades = ImGui::BeginTabItem(upgradesTab.c_str());
        if (compact) ImGui::SetItemTooltip("%s", upgrades);
        if (showUpgrades)
        {
            changed |= stratagem ? DrawStratagemOptions(root, defaults, state, editable) :
                DrawHelldiverOptions(root, defaults, state, editable);
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    return changed;
}
}
