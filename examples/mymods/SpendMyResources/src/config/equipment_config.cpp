#include "equipment_config.h"

#include <algorithm>
#include <cfloat>
#include <charconv>
#include <cmath>
#include <deque>
#include <memory>
#include <string_view>

#define FIELD(prefix, role, component, name) {prefix "." #name, role, HF_FIELD(component, name), false}
#define AT(prefix, role, component, name, i) {prefix "." #name "." #i, role, HF_FIELD_AT(component, name, i), false}
#define DAMAGE(prefix, role) \
    FIELD(prefix, role, DamageInfo, standard_damage), FIELD(prefix, role, DamageInfo, durable_damage), \
    AT(prefix, role, DamageInfo, armor_penetration, 0), AT(prefix, role, DamageInfo, armor_penetration, 1), \
    AT(prefix, role, DamageInfo, armor_penetration, 2), AT(prefix, role, DamageInfo, armor_penetration, 3), \
    FIELD(prefix, role, DamageInfo, demolition), FIELD(prefix, role, DamageInfo, stagger), \
    FIELD(prefix, role, DamageInfo, push_force)
static const EquipmentFieldPath paths[] = {
    DAMAGE("damage", 0), DAMAGE("explosion.damage", 1),
    FIELD("explosion", 2, ExplosionSettings, inner_radius),
    FIELD("explosion", 2, ExplosionSettings, outer_radius),
    FIELD("explosion", 2, ExplosionSettings, shockwave_radius),
    FIELD("explosion", 2, ExplosionSettings, shrapnel_count),
    AT("weapon", 3, ProjectileWeapon, fire_rate, 0),
    AT("weapon", 3, ProjectileWeapon, fire_rate, 1),
    AT("weapon", 3, ProjectileWeapon, fire_rate, 2),
    FIELD("weapon", 3, ProjectileWeapon, speed_multiplier),
    FIELD("weapon", 3, ProjectileWeapon, heat_buildup),
    FIELD("weapon", 3, ProjectileWeapon, maximum_heat),
    FIELD("weapon", 3, ProjectileWeapon, heat_bleed_speed),
    FIELD("weapon", 3, ProjectileWeapon, heat_bleed_delay),
    {"weapon.projectile", 3, HF_FIELD(ProjectileWeapon, projectile), true},
    {"rounds.primary_projectile", 3, HF_FIELD(WeaponRounds, primary_projectile), true},
    {"rounds.alternate_projectile", 3, HF_FIELD(WeaponRounds, alternate_projectile), true},
    FIELD("rounds", 3, WeaponRounds, starting_rounds),
    FIELD("rounds", 3, WeaponRounds, spare_rounds),
    FIELD("rounds", 3, WeaponRounds, feed_capacity_1),
    FIELD("rounds", 3, WeaponRounds, feed_capacity_2),
    FIELD("rounds", 3, WeaponRounds, rounds_from_supply),
    FIELD("rounds", 3, WeaponRounds, rounds_per_reload),
};
#undef DAMAGE
#undef AT
#undef FIELD

const EquipmentFieldPath* EquipmentPath(size_t index)
{
    return index < sizeof paths / sizeof *paths ? &paths[index] : nullptr;
}

const EquipmentFieldPath* FindEquipmentPath(const std::string& path)
{
    for (const auto& field : paths)
        if (path == field.path) return &field;
    return nullptr;
}

struct SmrEquipmentCatalogue
{
    std::deque<std::string> strings;
    std::deque<std::vector<EquipmentEdit>> edits;
    std::deque<std::vector<SmrEquipmentChoice>> choices;
    std::vector<SmrEquipmentGroup> groups;

    const char* Keep(const std::string& text) { return strings.emplace_back(text).c_str(); }
};

using hfjson::Value;

static bool HasKeys(const Value& object, std::initializer_list<std::string_view> keys)
{
    if (object.kind != Value::Object) return false;
    for (auto it = object.members.begin(); it != object.members.end(); ++it)
        if (std::find(keys.begin(), keys.end(), it->first) == keys.end() ||
            std::any_of(object.members.begin(), it, [&](const auto& prior) { return prior.first == it->first; }))
            return false;
    return true;
}

static std::string Text(const Value& object, const char* key)
{
    const auto* value = object.Find(key, Value::String);
    return value && value->text.find('\0') == std::string::npos ? value->text : "";
}

static bool Number(const Value* field, double min, double max, bool whole, double& out)
{
    if (!field || field->kind != Value::Number) return false;
    out = field->AsNumber();
    return std::isfinite(out) && out >= min && out <= max && (!whole || out == std::floor(out));
}

bool ParseEquipmentTarget(const Value& value, unsigned role, HfRef& target)
{
    if (value.IsNull())
    {
        target = 0;
        return true;
    }
    if (value.kind == Value::String)
    {
        std::string_view text(value.text);
        const bool hex = text.substr(0, 2) == "0x" || text.substr(0, 2) == "0X";
        if (hex) text.remove_prefix(2);
        if (text.empty()) return false;
        const auto parsed = std::from_chars(text.data(), text.data() + text.size(), target, hex ? 16 : 10);
        return parsed.ec == std::errc{} && parsed.ptr == text.data() + text.size() &&
            (role == 3 || target <= UINT32_MAX);
    }
    double id;
    if (!Number(&value, 0, UINT32_MAX, true, id)) return false;
    target = static_cast<HfRef>(id);
    return true;
}

template<size_t N>
static size_t KeyIndex(const char* const (&keys)[N], const std::string& key)
{
    return std::find(keys, keys + N, key) - keys;
}

static bool ReadSamplePrice(const Value* input, const char* currency, unsigned& price, bool required)
{
    if (!input) return !required;
    if (!HasKeys(*input, {currency})) return false;
    const auto* entry = input->Find(currency);
    if (!entry) return !required;
    double amount;
    if (!Number(entry, 0, UINT32_MAX, true, amount)) return false;
    price = static_cast<unsigned>(amount);
    return true;
}

static const Value* FindId(const std::vector<Value>& entries, const std::string& id)
{
    const auto it = std::find_if(entries.begin(), entries.end(), [&](const Value& row) { return Text(row, "id") == id; });
    return it != entries.end() ? &*it : nullptr;
}

static const EquipmentTier* FindTier(const std::string& id)
{
    for (const auto& tier : kEquipmentTiers)
        if (id == tier.id) return &tier;
    return nullptr;
}

static uint64_t ProjectilePackage(uint32_t type)
{
    static constexpr struct { uint32_t type; uint64_t package; } projectiles[] = {
#include "smr_equipment_projectiles.inc"
    };
    for (const auto& row : projectiles)
        if (row.type == type) return row.package;
    return 0;
}

static bool ReadEdits(const Value& option, const HfRef (&targets)[4], std::vector<EquipmentEdit>& edits, std::string& why)
{
    const Value* list = option.Find("edits", Value::Array);
    if (!list || list->items.size() > SMR_MAX_EQUIPMENT_EDITS)
    {
        why = "expected an edits array with at most 32 entries";
        return false;
    }
    for (const auto& row : list->items)
    {
        const auto id = Text(row, "field");
        const auto* field = FindEquipmentPath(id);
        const auto operation = KeyIndex(kEquipmentOperations, Text(row, "operation"));
        if (!field || operation > SMR_EQUIPMENT_CAP || (field->projectile && operation != SMR_EQUIPMENT_SET) ||
            !HasKeys(row, {"field", "operation", "value"}))
        {
            why = "unknown or invalid field mapping: " + id;
            return false;
        }
        const auto& path = *field;
        const auto target = targets[path.target];
        const bool percent = operation == SMR_EQUIPMENT_PERCENT;
        const auto type = path.field.type;
        const double max = percent ? 1000 : type == HF_TYPE_F32 ? static_cast<double>(FLT_MAX) :
            type == HF_TYPE_I32 ? static_cast<double>(INT32_MAX) : static_cast<double>(UINT32_MAX);
        double value;
        if (!target || !Number(row.Find("value"), percent ? -100 : 0, max, !percent && type != HF_TYPE_F32, value))
        {
            why = "missing target or invalid value for " + id;
            return false;
        }
        const uint64_t package = path.projectile ? ProjectilePackage(static_cast<uint32_t>(value)) : 0;
        if (path.projectile && !package)
        {
            why = "unknown projectile ID for " + id + ": " + row.Find("value")->text;
            return false;
        }
        if (std::any_of(edits.begin(), edits.end(), [&](const auto& edit) {
            return edit.target == target && edit.field.offset == path.field.offset &&
                !strcmp(edit.field.component, path.field.component);
        }))
        {
            why = "repeated target field in one option: " + id;
            return false;
        }
        edits.push_back({target, path.field, path.path, value, static_cast<SmrEquipmentOp>(operation), package, path.projectile});
    }
    return true;
}

static bool ReadWeapon(const Value& weapon, const Value& prices, SmrEquipmentCatalogue& catalogue, std::string& why)
{
    double item;
    const auto name = Text(weapon, "name");
    const Value* bindings = weapon.Find("targets", Value::Object);
    const Value* applications = weapon.Find("tiers", Value::Array);
    // Keep the "primary" key for existing files, including secondary weapon entries.
    if (!HasKeys(weapon, {"primary", "name", "targets", "tiers"}) || name.empty() || !bindings || !applications ||
        !Number(weapon.Find("primary"), 1, UINT32_MAX, true, item) ||
        !HasKeys(*bindings, {"damage", "impact", "explosion", "entity"}))
    {
        why = "invalid equipment name, loadout item ID, targets or tiers: " + name;
        return false;
    }
    HfRef targets[4] = {};
    for (const auto& binding : bindings->members)
    {
        const auto role = KeyIndex(kEquipmentTargets, binding.first);
        if (!ParseEquipmentTarget(binding.second, static_cast<unsigned>(role), targets[role]))
        {
            why = "invalid " + binding.first + " target for " + name;
            return false;
        }
    }
    for (const auto& application : applications->items)
    {
        const auto id = Text(application, "id");
        const auto* options = application.Find("options", Value::Array);
        if (!FindTier(id) || FindId(applications->items, id) != &application ||
            !HasKeys(application, {"id", "price", "options"}) || !options)
        {
            why = "unknown, duplicate or invalid tier for " + name + ": " + id;
            return false;
        }
    }
    for (const auto& tier : kEquipmentTiers)
    {
        const std::string id = tier.id;
        const auto* application = FindId(applications->items, id);
        if (!application) continue;
        const auto& options = application->Find("options")->items;
        unsigned price = 0;
        const char* currency = kEquipmentCurrencies[tier.sample];
        if (!ReadSamplePrice(prices.Find(id), currency, price, true) ||
            !ReadSamplePrice(application->Find("price"), currency, price, false))
        {
            why = name + "." + id + " price must use only " + currency + " (a nonnegative integer)";
            return false;
        }
        auto& choices = catalogue.choices.emplace_back();
        for (const auto& option : options)
        {
            const auto key = Text(option, "id"), title = Text(option, "name");
            const auto* description = option.Find("description", Value::String);
            if (key.empty() || title.empty() || !description || description->text.find('\0') != std::string::npos ||
                FindId(options, key) != &option || !HasKeys(option, {"id", "name", "description", "sample_cost", "edits"}))
            {
                why = "invalid or duplicate option in " + name + "." + id + ": " + key;
                return false;
            }
            auto& edits = catalogue.edits.emplace_back();
            if (!ReadEdits(option, targets, edits, why))
            {
                why = name + "." + id + "." + key + ": " + why;
                return false;
            }
            SmrEquipmentChoice choice = {catalogue.Keep(key), catalogue.Keep(title), catalogue.Keep(description->text),
                edits.data(), edits.size(), {}};
            choice.price[tier.sample] = price;
            const auto* cost = option.Find("sample_cost");
            if (cost && !(cost->kind == Value::Number && cost->text == "-1"))
            {
                double amount;
                if (!Number(cost, 0, UINT32_MAX, true, amount))
                {
                    why = name + "." + id + "." + key + ".sample_cost must be -1 or a nonnegative integer";
                    return false;
                }
                choice.price[tier.sample] = static_cast<unsigned>(amount);
            }
            if (!edits.empty()) choices.push_back(choice);
        }
        if (choices.empty()) continue;
        if (catalogue.groups.size() >= SMR_MAX_EQUIPMENT_GROUPS)
        {
            why = "too many weapon tiers (maximum 256)";
            return false;
        }
        catalogue.groups.push_back({static_cast<uint32_t>(item), catalogue.Keep(name), tier.name,
            choices.data(), choices.size()});
    }
    return true;
}

static bool IsThrowableId(double id)
{
    static constexpr uint32_t ids[] = {
#include "smr_equipment_throwable_ids.inc"
    };
    for (const uint32_t throwable : ids)
        if (throwable == id) return true;
    return false;
}

static bool ReadEquipment(const Value& root, SmrEquipmentCatalogue& catalogue, std::string& why)
{
    const auto* prices = root.Find("tier_prices", Value::Object);
    const auto* weapons = root.Find("weapons", Value::Array);
    if (!HasKeys(root, {"tier_prices", "weapons"}) || !prices || !weapons || !HasKeys(*prices, {"plus", "elite", "super"}))
    {
        why = "expected prices for the fixed Plus, Elite and Super tiers and a weapons array";
        return false;
    }
    for (const auto& tier : kEquipmentTiers)
    {
        unsigned price;
        const char* currency = kEquipmentCurrencies[tier.sample];
        if (!ReadSamplePrice(prices->Find(tier.id), currency, price, true))
        {
            why = std::string(tier.id) + " price must contain only " + currency + " (a nonnegative integer)";
            return false;
        }
    }
    std::vector<double> seen;
    for (const auto& weapon : weapons->items)
    {
        const double id = weapon.GetNumber("primary");
        if (IsThrowableId(id))
        {
            why = "Equipment upgrades do not support throwables: " + Text(weapon, "name");
            return false;
        }
        if (std::find(seen.begin(), seen.end(), id) != seen.end())
        {
            why = "duplicate loadout item ID: " + Text(weapon, "name");
            return false;
        }
        if (!ReadWeapon(weapon, *prices, catalogue, why)) return false;
        seen.push_back(id);
    }
    return true;
}

static bool ReadEquipmentText(const std::string& text, SmrEquipmentCatalogue& catalogue, char* result, size_t size)
{
    Value root;
    std::string why;
    if (hfjson::Parse(text, &root, &why) && ReadEquipment(root, catalogue, why))
    {
        if (size) *result = '\0';
        return true;
    }
    snprintf(result, size, "Equipment: %s.", why.c_str());
    return false;
}

bool ValidateEquipmentText(const std::string& text, char* result, size_t size)
{
    SmrEquipmentCatalogue draft;
    return ReadEquipmentText(text, draft, result, size);
}

extern "C" int SmrLoadEquipmentConfig(SmrEquipmentCatalogue** catalogue, char* result, size_t size,
    const SmrConfigInput* input)
{
    auto draft = std::make_unique<SmrEquipmentCatalogue>();
    if (!LoadGameplayFile(L"equipment-upgrades.json", input, result, size, [&](const auto& text)
        { return ReadEquipmentText(text, *draft, result, size); }, true)) return 0;
    delete *catalogue;
    *catalogue = draft.release();
    return 1;
}

extern "C" const SmrEquipmentGroup* SmrEquipmentGroups(const SmrEquipmentCatalogue* catalogue, size_t* count)
{
    *count = catalogue ? catalogue->groups.size() : 0;
    return *count ? catalogue->groups.data() : nullptr;
}

static std::string LegacyField(const Value& edit)
{
    const auto path = Text(edit, "field");
    const auto op = Text(edit, "operation");
    if (path.rfind("damage.armor_penetration.", 0) == 0)
    {
        static const char* const armor[] = {"damage.ap_direct", "damage.ap_slight", "damage.ap_large", "damage.ap_extreme"};
        return op == "cap" ? armor[0] : armor[path.back() - '0'];
    }
    if (path.rfind("explosion.damage.armor_penetration.", 0) == 0)
    {
        static const char* const armor[] = {"", "explosion.damage.ap_slight", "explosion.damage.ap_large", "explosion.damage.ap_extreme"};
        return armor[path.back() - '0'];
    }
    if (path == "rounds.starting_rounds" || path == "rounds.spare_rounds") return "rounds.capacity_percent";
    if (path == "weapon.fire_rate.1") return "weapon.fire_rate_percent";
    return op == "percent" ? path + "_percent" : path;
}

static bool MigrateOption(Value& option, const Value& legacy, bool& removed)
{
    if (legacy.kind != Value::Object) return false;
    if (const auto* cost = legacy.Find("sample_cost")) option.At("sample_cost") = *cost;
    auto& edits = option.At("edits").items;
    for (auto& edit : edits)
        if (const auto* old = legacy.Find(LegacyField(edit))) edit.At("value") = *old;
    for (const auto& member : legacy.members)
        if (member.first != "sample_cost" && std::none_of(edits.begin(), edits.end(), [&](const Value& edit) {
            return LegacyField(edit) == member.first;
        })) removed = true;
    return true;
}

static bool MigrateCatalogue(Value& legacy, const Value& defaults, bool& removed)
{
    const auto* tiers = legacy.Find("tiers", Value::Array);
    const auto* fields = legacy.Find("fields", Value::Array);
    auto* weapons = legacy.Find("weapons");
    if (!tiers || !fields || !weapons || weapons->kind != Value::Array) return false;
    auto prices = *defaults.Find("tier_prices", Value::Object);
    for (const auto& old : tiers->items)
    {
        const auto id = Text(old, "id");
        const auto* tier = FindTier(id);
        if (!tier || Text(old, "name") != tier->name || Text(old, "sample") != kEquipmentCurrencies[tier->sample])
            removed = true;
        if (!tier) continue;
        auto price = old.Find("price") ? *old.Find("price") : Value{};
        if (price.IsNull()) price.kind = Value::Object;
        if (price.kind != Value::Object) return false;
        const char* sample = kEquipmentCurrencies[tier->sample];
        if (!price.Find(sample)) price.At(sample) = Value::MakeNumber(0, true);
        prices.At(id) = std::move(price);
    }
    for (auto& weapon : weapons->items)
    {
        auto* applications = weapon.Find("tiers");
        if (!applications || applications->kind != Value::Array) return false;
        auto& rows = applications->items;
        const auto end = std::remove_if(rows.begin(), rows.end(), [](const Value& row) {
            return !FindTier(Text(row, "id"));
        });
        if (end != rows.end()) { removed = true; rows.erase(end, rows.end()); }
        for (auto& application : rows)
        {
            auto* options = application.Find("options");
            if (!options || options->kind != Value::Array) return false;
            for (auto& option : options->items)
            {
                auto* edits = option.Find("edits");
                if (!edits || edits->kind != Value::Array) return false;
                for (auto& edit : edits->items)
                {
                    if (!HasKeys(edit, {"field", "value"})) return false;
                    const auto* mapping = FindId(fields->items, Text(edit, "field"));
                    if (!mapping) return false;
                    edit.At("field") = Value::MakeString(Text(*mapping, "path"));
                    edit.At("operation") = Value::MakeString(Text(*mapping, "operation"));
                }
            }
        }
    }
    if (!HasKeys(legacy, {"tiers", "fields", "weapons"})) removed = true;
    Value migrated;
    migrated.kind = Value::Object;
    migrated.At("tier_prices") = std::move(prices);
    migrated.At("weapons") = std::move(*weapons);
    legacy = std::move(migrated);
    return true;
}

static bool MigrateLegacyEquipment(Value& legacy, const Value& defaults, bool& removed)
{
    if (legacy.Find("tiers") || legacy.Find("fields") || legacy.Find("weapons"))
        return MigrateCatalogue(legacy, defaults, removed);
    auto current = defaults;
    auto& weapons = current.At("weapons").items;
    for (const auto& oldWeapon : legacy.members)
    {
        const auto weapon = std::find_if(weapons.begin(), weapons.end(), [&](const Value& row) {
            return Text(row, "name") == oldWeapon.first;
        });
        if (weapon == weapons.end()) { removed = true; continue; }
        if (oldWeapon.second.kind != Value::Object) return false;
        for (const auto& oldTier : oldWeapon.second.members)
        {
            auto& tiers = weapon->At("tiers").items;
            const auto tier = std::find_if(tiers.begin(), tiers.end(), [&](const Value& row) {
                return Text(row, "id") == oldTier.first;
            });
            if (tier == tiers.end()) { removed = true; continue; }
            if (oldTier.second.kind != Value::Object) return false;
            for (const auto& member : oldTier.second.members)
            {
                if (KeyIndex(kEquipmentCurrencies, member.first) < CURRENCY_COUNT)
                {
                    tier->At("price").At(member.first) = member.second;
                    continue;
                }
                auto& options = tier->At("options").items;
                const auto option = std::find_if(options.begin(), options.end(), [&](const Value& row) {
                    return Text(row, "id") == member.first;
                });
                if (option == options.end()) { removed = true; continue; }
                if (!MigrateOption(*option, member.second, removed)) return false;
            }
        }
    }
    legacy = std::move(current);
    return true;
}

static void RemoveOtherCurrencies(Value* price, const EquipmentTier& tier, bool& removed)
{
    if (!price || price->kind != Value::Object) return;
    for (size_t i = 0; i < CURRENCY_COUNT; ++i)
        if (i != tier.sample && price->Find(kEquipmentCurrencies[i]))
        {
            price->Erase(kEquipmentCurrencies[i]);
            removed = true;
        }
}

bool MigrateEquipment(Value& config, const Value& defaults, bool& removed)
{
    if (config.kind != Value::Object ||
        (!config.Find("tier_prices") && !MigrateLegacyEquipment(config, defaults, removed))) return false;
    if (auto* prices = config.Find("tier_prices"))
        for (const auto& tier : kEquipmentTiers)
            RemoveOtherCurrencies(prices->Find(tier.id), tier, removed);
    if (auto* weapons = config.Find("weapons"); weapons && weapons->kind == Value::Array)
    {
        auto& rows = weapons->items;
        const auto end = std::remove_if(rows.begin(), rows.end(), [](const Value& weapon) {
            return IsThrowableId(weapon.GetNumber("primary"));
        });
        if (end != rows.end())
        {
            removed = true;
            rows.erase(end, rows.end());
        }
        for (auto& weapon : weapons->items)
            if (auto* tiers = weapon.Find("tiers"))
                for (auto& application : tiers->items)
                    if (const auto* tier = FindTier(Text(application, "id")))
                        RemoveOtherCurrencies(application.Find("price"), *tier, removed);
    }
    return true;
}
