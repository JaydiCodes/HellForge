#include "upgrade_loadouts.h"
#include "../config/config_path.h"
#include "../config/profile_storage.h"
#include "../text/loadouts.h"
#include "json.h"
#include <algorithm>
#include <limits>
#include <set>

namespace editorapp
{
using hfjson::Value;

static constexpr const char* kDestroyers[] = {
    "none", "orbital", "eagle", "defensive", "support", "extra_slot"
};
static constexpr const char* kPerks[] = {
    "none", "primary_tradeoff", "secondary_tradeoff", "grenade_kit", "armored", "sprinter", "endurance",
    "auto_stim", "field_medic", "hellnaut"
};
static constexpr const char* kTiers[] = {"plus", "elite", "super"};
static constexpr const char* kEffects[] = {
    "none", "ammo", "health", "eagle_use", "laser_damage", "laser_duration", "laser_tracking",
    "railcannon_repeat", "eagle_repeat", "exosuit_health", "patriot_bolt_gun",
    "gatling_slow", "gatling_fast", "gatling_cooldown", "gatling_steady",
    "jump_rapid", "jump_range", "jump_assault", "gatling_chaff", "gatling_heavy",
    "hover_heavy", "hover_light", "hover_engine"
};
static_assert(sizeof kDestroyers / sizeof *kDestroyers == SMR_UPGRADE_COUNT);
static_assert(sizeof kPerks / sizeof *kPerks == SMR_PERK_COUNT);
static_assert(sizeof kTiers / sizeof *kTiers == SMR_TIER_COUNT);
static_assert(sizeof kEffects / sizeof *kEffects == SMR_STRAT_EFFECT_COUNT);

bool ValidLoadoutName(const std::string& name)
{
    return !name.empty() && name.size() <= 128 && name.find('\0') == std::string::npos &&
        name.find_first_not_of(" \t\r\n") != std::string::npos;
}

static bool Shape(const Value& object, std::initializer_list<const char*> keys)
{
    if (object.kind != Value::Object || object.members.size() != keys.size()) return false;
    std::set<std::string> seen;
    for (const auto& member : object.members)
    {
        if (!seen.insert(member.first).second) return false;
        bool known = false;
        for (const char* key : keys) known |= member.first == key;
        if (!known) return false;
    }
    return true;
}

static bool Unsigned(const Value* value, uint32_t& result)
{
    if (!value || value->kind != Value::Number || value->text.empty()) return false;
    uint64_t number = 0;
    for (char c : value->text)
    {
        if (c < '0' || c > '9') return false;
        number = number * 10 + static_cast<unsigned>(c - '0');
        if (number > std::numeric_limits<uint32_t>::max()) return false;
    }
    result = static_cast<uint32_t>(number);
    return true;
}

template<size_t N>
static bool Enum(const Value* value, const char* const (&names)[N], size_t& result)
{
    if (!value || value->kind != Value::String) return false;
    for (size_t i = 0; i < N; ++i)
        if (value->text == names[i])
        {
            result = i;
            return true;
        }
    return false;
}

static bool ReadLoadout(const Value& document, UpgradeLoadout& loadout)
{
    if (!Shape(document, {"name", "destroyer", "extra", "extra_stable", "helldiver", "equipment", "stratagems"}))
        return false;
    const Value* name = document.Find("name", Value::String);
    size_t destroyer;
    if (!name || !ValidLoadoutName(name->text) ||
        !Enum(document.Find("destroyer"), kDestroyers, destroyer) ||
        !Unsigned(document.Find("extra"), loadout.extra) ||
        !Unsigned(document.Find("extra_stable"), loadout.extraStable))
        return false;
    loadout.name = name->text;
    loadout.destroyer = static_cast<SmrUpgrade>(destroyer);
    if (loadout.destroyer == SMR_UPGRADE_EXTRA_SLOT ?
        (!loadout.extra || (loadout.extra > SMR_VANILLA_STRATAGEM_MAX && !loadout.extraStable)) :
        (loadout.extra || loadout.extraStable))
        return false;
    const Value* helldiver = document.Find("helldiver", Value::Array);
    if (!helldiver || helldiver->items.size() != SMR_TIER_COUNT) return false;
    for (size_t tier = 0; tier < SMR_TIER_COUNT; ++tier)
    {
        size_t perk;
        if (!Enum(&helldiver->items[tier], kPerks, perk) ||
            (perk && SmrPerkTier(static_cast<SmrHelldiverPerk>(perk)) != tier))
            return false;
        loadout.helldiver[tier] = static_cast<SmrHelldiverPerk>(perk);
    }
    const Value* equipment = document.Find("equipment", Value::Array);
    if (!equipment || equipment->items.size() > SMR_MAX_EQUIPMENT_GROUPS) return false;
    std::set<std::pair<uint32_t, size_t>> equipmentKeys;
    for (const auto& row : equipment->items)
    {
        uint32_t item;
        size_t tier;
        const Value* choice = row.Find("choice", Value::String);
        if (!Shape(row, {"item", "tier", "choice"}) || !Unsigned(row.Find("item"), item) || !item ||
            !Enum(row.Find("tier"), kTiers, tier) || !choice || choice->text.empty() ||
            choice->text.find('\0') != std::string::npos || !equipmentKeys.emplace(item, tier).second)
            return false;
        loadout.equipment.push_back({item, static_cast<SmrHelldiverTier>(tier), choice->text});
    }
    const Value* stratagems = document.Find("stratagems", Value::Array);
    if (!stratagems || stratagems->items.size() > SMR_MAX_STRATAGEM_UPGRADE_ROWS * SMR_TIER_COUNT) return false;
    std::set<std::pair<uint32_t, size_t>> stratagemKeys;
    for (const auto& row : stratagems->items)
    {
        uint32_t type;
        size_t tier, effect;
        if (!Shape(row, {"type", "tier", "effect"}) || !Unsigned(row.Find("type"), type) || !type ||
            !Enum(row.Find("tier"), kTiers, tier) || !Enum(row.Find("effect"), kEffects, effect) || !effect ||
            !stratagemKeys.emplace(type, tier).second)
            return false;
        loadout.stratagems.push_back({type, static_cast<SmrHelldiverTier>(tier), static_cast<SmrStratagemEffect>(effect)});
    }
    return true;
}

static Value WriteLoadout(const UpgradeLoadout& loadout)
{
    Value document;
    document.kind = Value::Object;
    document.At("name") = Value::MakeString(loadout.name);
    document.At("destroyer") = Value::MakeString(kDestroyers[loadout.destroyer]);
    document.At("extra") = Value::MakeNumber(loadout.extra, true);
    document.At("extra_stable") = Value::MakeNumber(loadout.extraStable, true);
    Value& helldiver = document.At("helldiver");
    helldiver.kind = Value::Array;
    for (auto perk : loadout.helldiver) helldiver.items.push_back(Value::MakeString(kPerks[perk]));
    Value& equipment = document.At("equipment");
    equipment.kind = Value::Array;
    for (const auto& pick : loadout.equipment)
    {
        Value row;
        row.kind = Value::Object;
        row.At("item") = Value::MakeNumber(pick.item, true);
        row.At("tier") = Value::MakeString(kTiers[pick.tier]);
        row.At("choice") = Value::MakeString(pick.choice);
        equipment.items.push_back(std::move(row));
    }
    Value& stratagems = document.At("stratagems");
    stratagems.kind = Value::Array;
    for (const auto& pick : loadout.stratagems)
    {
        Value row;
        row.kind = Value::Object;
        row.At("type") = Value::MakeNumber(pick.type, true);
        row.At("tier") = Value::MakeString(kTiers[pick.tier]);
        row.At("effect") = Value::MakeString(kEffects[pick.effect]);
        stratagems.items.push_back(std::move(row));
    }
    return document;
}

static bool ReadStore(const Value& document, UpgradeLoadoutStore& store)
{
    uint32_t version;
    if (!Shape(document, {"version", "profile", "default", "loadouts"}) ||
        !Unsigned(document.Find("version"), version) || version != 1 ||
        document.GetString("profile") != store.profile)
        return false;
    const Value* defaultName = document.Find("default", Value::String);
    const Value* loadouts = document.Find("loadouts", Value::Array);
    if (!defaultName || !loadouts) return false;
    std::set<std::string> names;
    for (const auto& row : loadouts->items)
    {
        UpgradeLoadout loadout;
        if (!ReadLoadout(row, loadout) || !names.insert(loadout.name).second) return false;
        store.loadouts.push_back(std::move(loadout));
    }
    if (!defaultName->text.empty() && !names.count(defaultName->text)) return false;
    store.defaultName = defaultName->text;
    return true;
}

static Value WriteStore(const UpgradeLoadoutStore& store)
{
    Value document;
    document.kind = Value::Object;
    document.At("version") = Value::MakeNumber(1, true);
    document.At("profile") = Value::MakeString(store.profile);
    document.At("default") = Value::MakeString(store.defaultName);
    Value& loadouts = document.At("loadouts");
    loadouts.kind = Value::Array;
    for (const auto& loadout : store.loadouts) loadouts.items.push_back(WriteLoadout(loadout));
    return document;
}

static bool Serializable(const UpgradeLoadout& loadout)
{
    if (static_cast<unsigned>(loadout.destroyer) >= SMR_UPGRADE_COUNT) return false;
    for (auto perk : loadout.helldiver)
        if (static_cast<unsigned>(perk) >= SMR_PERK_COUNT) return false;
    for (const auto& pick : loadout.equipment)
        if (static_cast<unsigned>(pick.tier) >= SMR_TIER_COUNT) return false;
    for (const auto& pick : loadout.stratagems)
        if (static_cast<unsigned>(pick.tier) >= SMR_TIER_COUNT ||
            static_cast<unsigned>(pick.effect) >= SMR_STRAT_EFFECT_COUNT) return false;
    return true;
}

bool LoadUpgradeLoadouts(const char* logs, UpgradeLoadoutStore& store, std::string& error)
{
    UpgradeLoadoutStore loaded;
    loaded.profile = SmrActiveProfile(logs);
    if (loaded.profile.empty())
    {
        error = SMR_TEXT_LOADOUTS_NO_PROFILE;
        return false;
    }
    const std::wstring folder = SmrUserDataFolder();
    if (folder.empty())
    {
        error = SMR_TEXT_LOADOUTS_NO_FOLDER;
        return false;
    }
    loaded.path = SmrProfilePath(folder, loaded.profile, L"upgrade-loadouts");
    std::string text, why;
    if (hfjson::ReadFile(loaded.path, &text, &why))
    {
        Value document;
        if (!hfjson::Parse(text, &document, &why) || !ReadStore(document, loaded))
        {
            error = SMR_TEXT_LOADOUTS_INVALID;
            return false;
        }
    }
    else if (why != "is missing")
    {
        error = SMR_TEXT_LOADOUTS_READ_FAILED + why;
        return false;
    }
    store = std::move(loaded);
    error.clear();
    return true;
}

bool SaveUpgradeLoadouts(const UpgradeLoadoutStore& store, std::string& error)
{
    if (store.path.empty() || store.profile.empty())
    {
        error = SMR_TEXT_LOADOUTS_NO_PROFILE;
        return false;
    }
    if (!std::all_of(store.loadouts.begin(), store.loadouts.end(), Serializable))
    {
        error = SMR_TEXT_LOADOUTS_INVALID;
        return false;
    }
    Value document = WriteStore(store);
    UpgradeLoadoutStore check;
    check.profile = store.profile;
    if (!ReadStore(document, check))
    {
        error = SMR_TEXT_LOADOUTS_INVALID;
        return false;
    }
    const std::wstring folder = store.path.substr(0, store.path.find_last_of(L'\\'));
    if ((!CreateDirectoryW(folder.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS) ||
        !hfjson::WriteAtomically(store.path, hfjson::Write(document)))
    {
        error = SMR_TEXT_LOADOUTS_WRITE_FAILED;
        return false;
    }
    error.clear();
    return true;
}
}
