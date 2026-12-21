#include <cmath>
#include "../text/diagnostics.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <array>
#include <cfloat>
#include "json.h"
#include "config_path.h"
#include "../shop/shop.h"
#include "equipment_config.h"
#include "../gameplay/stratagem_catalog.h"
#include "../gameplay/stratagem_fields.h"

static int ReadUpgradeConfig(const std::string& text, SmrUpgradeTuning tuning[SMR_UPGRADE_COUNT],
    char* result, size_t size)
{
    using namespace hfjson;
    Value document;
    std::string why;
    if (!Parse(text, &document, &why))
    {
        snprintf(result, size, "%s", why.c_str());
        return 0;
    }
    if (document.kind != Value::Object)
    {
        snprintf(result, size, SMR_TEXT_EXPECTED_UPGRADE_SECTIONS);
        return 0;
    }
    constexpr unsigned eagle = 1u << SMR_UPGRADE_EAGLE,
        percentCooldown = (1u << SMR_UPGRADE_ORBITAL) | (1u << SMR_UPGRADE_DEFENSIVE) | (1u << SMR_UPGRADE_SUPPORT),
        required = eagle | percentCooldown, all = required | (1u << SMR_UPGRADE_EXTRA_SLOT);
    constexpr unsigned defaultRequisition = 2000;
    constexpr const char* sections[] = {"", "orbital", "eagle", "defensive", "support", "extra_slot"};
    constexpr struct {
        const char* name;
        unsigned sections;
        double min, max;
        double SmrUpgradeTuning::* number; /* null for whole-number prices */
        size_t currency;
    } fields[] = {
        {"requisition", all, 0, UINT32_MAX, nullptr, REQUISITION_SLIPS},
        {"forge_credits", all, 1, UINT32_MAX, nullptr, FORGE_CREDITS},
        {"common_samples", all, 0, UINT32_MAX, nullptr, COMMON_SAMPLES},
        {"rare_samples", all, 0, UINT32_MAX, nullptr, RARE_SAMPLES},
        {"super_samples", all, 0, UINT32_MAX, nullptr, SUPER_SAMPLES},
        {"cooldown_percent", percentCooldown, -100, 10000, &SmrUpgradeTuning::cooldown_percent, 0},
        {"other_cooldown_percent", all, -100, 10000, &SmrUpgradeTuning::other_cooldown_percent, 0},
        {"cooldown_seconds", eagle, 0, 86400, &SmrUpgradeTuning::cooldown_seconds, 0},
        {"call_in_extra_seconds", eagle, 0, 86400, &SmrUpgradeTuning::call_in_extra_seconds, 0},
        {"rearm_seconds", eagle, 0, 86400, &SmrUpgradeTuning::rearm_seconds, 0},
    };
    SmrUpgradeTuning loaded[SMR_UPGRADE_COUNT] = {};
    unsigned seenSections = 0;
    bool usedDefaultRequisition = false;
    for (const auto& member : document.members)
    {
        unsigned index = 1;
        while (index < SMR_UPGRADE_COUNT && member.first != sections[index]) ++index;
        const unsigned bit = 1u << index;
        if (index == SMR_UPGRADE_COUNT || (seenSections & bit) || member.second.kind != Value::Object)
        {
            snprintf(result, size, SMR_TEXT_INVALID_UPGRADE_SECTION, member.first.c_str());
            return 0;
        }
        seenSections |= bit;
        unsigned seen = 0;
        for (const auto& entry : member.second.members)
        {
            size_t i = 0;
            while (i < sizeof fields / sizeof fields[0] && entry.first != fields[i].name) ++i;
            if (i == sizeof fields / sizeof fields[0] || !(fields[i].sections & bit) || (seen & (1u << i)))
            {
                snprintf(result, size, SMR_TEXT_UNKNOWN_OR_DUPLICATE_SETTING, sections[index], entry.first.c_str());
                return 0;
            }
            const auto& field = fields[i];
            const auto& value = entry.second;
            char* end = nullptr;
            const double number = strtod(value.text.c_str(), &end);
            if (value.kind != Value::Number || end == value.text.c_str() || *end ||
                !std::isfinite(number) || number < field.min || number > field.max ||
                (!field.number && value.text.find_first_not_of("0123456789") != std::string::npos))
            {
                snprintf(result, size, SMR_TEXT_SETTING_NUMBER_RANGE, sections[index], field.name,
                    field.number ? SMR_TEXT_NUMBER : SMR_TEXT_WHOLE_NUMBER, field.min, field.max);
                return 0;
            }
            if (field.number) loaded[index].*field.number = number;
            else loaded[index].price[field.currency] = static_cast<unsigned>(number);
            seen |= 1u << i;
        }
        for (size_t i = 0; i < sizeof fields / sizeof fields[0]; ++i)
            if ((fields[i].sections & bit) && !(seen & (1u << i)))
            {
                if (!fields[i].number && fields[i].currency == REQUISITION_SLIPS)
                {
                    loaded[index].price[REQUISITION_SLIPS] = defaultRequisition;
                    usedDefaultRequisition = true;
                    continue;
                }
                snprintf(result, size, SMR_TEXT_MISSING_SETTING, sections[index], fields[i].name);
                return 0;
            }
    }
    for (unsigned i = 1; i < SMR_UPGRADE_COUNT; ++i)
        if ((required & (1u << i)) && !(seenSections & (1u << i)))
        {
            snprintf(result, size, SMR_TEXT_MISSING_UPGRADE_SECTION, sections[i]);
            return 0;
        }
    for (unsigned i = 0; i < SMR_UPGRADE_COUNT; ++i) tuning[i] = loaded[i];
    if (usedDefaultRequisition) snprintf(result, size, SMR_TEXT_DEFAULT_UPGRADE_REQUISITION, defaultRequisition);
    else if (size) result[0] = '\0';
    return 1;
}

extern "C" int SmrLoadUpgradeConfig(SmrUpgradeTuning tuning[SMR_UPGRADE_COUNT], char* result, size_t size,
    const SmrConfigInput* input)
{
    return LoadGameplayFile(L"destroyer-upgrades.json", input, result, size, [&](const auto& text)
        { return ReadUpgradeConfig(text, tuning, result, size); });
}

static bool ReadConfigNumber(const hfjson::Value& value, double min, double max, bool whole, double* number)
{
    char* end = nullptr;
    *number = strtod(value.text.c_str(), &end);
    return value.kind == hfjson::Value::Number && end != value.text.c_str() && !*end && std::isfinite(*number) &&
        *number >= min && *number <= max && (!whole || value.text.find_first_not_of("0123456789") == std::string::npos);
}

static constexpr const char* kCurrencyKeys[CURRENCY_COUNT] = {
    "requisition", "common_samples", "rare_samples", "super_samples", "forge_credits"
};

static bool ReadSampleOverride(const hfjson::Value* value, SmrSampleOverride& cost)
{
    cost = {};
    if (!value || (value->kind == hfjson::Value::Number && value->text == "-1")) return true;
    double amount;
    if (!ReadConfigNumber(*value, 0, UINT32_MAX, true, &amount)) return false;
    cost = {static_cast<unsigned>(amount), 1};
    return true;
}

static constexpr const char* kSampleCostRange = SMR_TEXT_SAMPLE_COST_RANGE;

static int ReadExchangeRates(const std::string& text, unsigned points[CURRENCY_COUNT], char* result, size_t size)
{
    using namespace hfjson;
    Value document;
    std::string why;
    if (!Parse(text, &document, &why))
    {
        snprintf(result, size, "%s", why.c_str());
        return 0;
    }
    if (document.kind != Value::Object || document.members.size() != CURRENCY_COUNT)
    {
        snprintf(result, size, SMR_TEXT_EXPECTED_EXCHANGE_POINTS);
        return 0;
    }
    unsigned loaded[CURRENCY_COUNT];
    for (size_t i = 0; i < CURRENCY_COUNT; ++i)
    {
        const Value* value = document.Find(kCurrencyKeys[i]);
        double number;
        if (!value || !ReadConfigNumber(*value, 1, UINT32_MAX, true, &number))
        {
            snprintf(result, size, SMR_TEXT_EXCHANGE_POINT_RANGE, kCurrencyKeys[i], UINT32_MAX);
            return 0;
        }
        loaded[i] = static_cast<unsigned>(number);
    }
    memcpy(points, loaded, sizeof loaded);
    return 1;
}

extern "C" int SmrLoadExchangeRates(unsigned points[CURRENCY_COUNT], char* result, size_t size, const SmrConfigInput* input)
{
    return LoadGameplayFile(L"exchange-rates.json", input, result, size, [&](const auto& text)
        { return ReadExchangeRates(text, points, result, size); });
}

static int ReadMissionRewards(const std::string& text, unsigned* rate, char* result, size_t size)
{
    using namespace hfjson;
    Value document;
    std::string why;
    if (!Parse(text, &document, &why))
    {
        snprintf(result, size, "%s", why.c_str());
        return 0;
    }
    constexpr const char* key = "requisition_per_minute_remaining";
    if (document.kind != Value::Object || document.members.size() != 1 || document.members[0].first != key)
    {
        snprintf(result, size, SMR_TEXT_EXPECTED_MISSION_REWARD_RATE);
        return 0;
    }
    double number;
    if (!ReadConfigNumber(document.members[0].second, 0, SMR_TIME_REWARD_MAX_RATE, true, &number))
    {
        snprintf(result, size, SMR_TEXT_MISSION_REWARD_RATE_RANGE, key, (unsigned)SMR_TIME_REWARD_MAX_RATE);
        return 0;
    }
    *rate = static_cast<unsigned>(number);
    if (size) result[0] = '\0';
    return 1;
}

extern "C" int SmrLoadMissionRewards(unsigned* rate, char* result, size_t size, const SmrConfigInput* input)
{
    return LoadGameplayFile(L"mission-rewards.json", input, result, size, [&](const auto& text)
        { return ReadMissionRewards(text, rate, result, size); });
}

static int ReadHelldiverConfig(const std::string& text, SmrHelldiverTuning tuning[SMR_PERK_COUNT],
    char* result, size_t size)
{
    using namespace hfjson;
    Value document;
    std::string why;
    if (!Parse(text, &document, &why))
    {
        snprintf(result, size, "%s", why.c_str());
        return 0;
    }
    if (document.kind != Value::Object)
    {
        snprintf(result, size, SMR_TEXT_EXPECTED_HELLDIVER_TIERS);
        return 0;
    }
    constexpr const char* tiers[SMR_TIER_COUNT] = {"plus", "elite", "super"};
    constexpr const char* perks[SMR_PERK_COUNT] = {"", "primary_tradeoff", "secondary_tradeoff", "grenade_kit",
        "armored", "sprinter", "endurance", "auto_stim", "field_medic", "hellnaut"};
    constexpr struct { const char* name; size_t currency; } currencies[] = {
        {"requisition", REQUISITION_SLIPS}, {"common_samples", COMMON_SAMPLES}, {"rare_samples", RARE_SAMPLES},
        {"super_samples", SUPER_SAMPLES}, {"forge_credits", FORGE_CREDITS},
    };
    using P = SmrHelldiverPerk;
    constexpr struct {
        const char* name;
        unsigned perks;
        double min, max;
        double SmrHelldiverTuning::* number;
        bool whole = false;
    } fields[] = {
        {"primary_ammo_percent", (1u << SMR_PERK_PRIMARY_TRADEOFF) | (1u << SMR_PERK_SECONDARY_TRADEOFF) |
            (1u << SMR_PERK_GRENADE_KIT),
            -100, 1000, &SmrHelldiverTuning::primary_ammo_percent},
        {"secondary_ammo_percent", (1u << SMR_PERK_PRIMARY_TRADEOFF) | (1u << SMR_PERK_SECONDARY_TRADEOFF) |
            (1u << SMR_PERK_GRENADE_KIT),
            -100, 1000, &SmrHelldiverTuning::secondary_ammo_percent},
        {"throwables_percent", 1u << SMR_PERK_GRENADE_KIT, -100, 1000, &SmrHelldiverTuning::throwables_percent},
        {"armor_percent", (1u << SMR_PERK_ARMORED) | (1u << SMR_PERK_HELLNAUT) |
            (1u << SMR_PERK_AUTO_STIM) | (1u << SMR_PERK_FIELD_MEDIC), -90, 1000,
            &SmrHelldiverTuning::armor_percent},
        {"armor_level", 1u << SMR_PERK_HELLNAUT, 0, 10, &SmrHelldiverTuning::armor_level, true},
        {"sprint_percent", (1u << SMR_PERK_ARMORED) | (1u << SMR_PERK_SPRINTER) |
            (1u << SMR_PERK_ENDURANCE) | (1u << SMR_PERK_HELLNAUT), -90, 1000,
            &SmrHelldiverTuning::sprint_percent},
        {"stamina_percent", (1u << SMR_PERK_ARMORED) | (1u << SMR_PERK_SPRINTER) |
            (1u << SMR_PERK_ENDURANCE) | (1u << SMR_PERK_HELLNAUT), -90, 1000,
            &SmrHelldiverTuning::stamina_percent},
        {"movement_percent", (1u << SMR_PERK_FIELD_MEDIC) | (1u << SMR_PERK_HELLNAUT), -90, 1000,
            &SmrHelldiverTuning::movement_percent},
        {"health_percent", 1u << SMR_PERK_AUTO_STIM, 1, 99, &SmrHelldiverTuning::health_percent},
        {"cooldown_seconds", 1u << SMR_PERK_AUTO_STIM, 0, 86400, &SmrHelldiverTuning::cooldown_seconds},
        {"heal_per_second", 1u << SMR_PERK_FIELD_MEDIC, 0, 1000, &SmrHelldiverTuning::heal_per_second},
    };
    SmrHelldiverTuning loaded[SMR_PERK_COUNT] = {};
    unsigned seenTiers = 0;
    bool usedDefaultSuperArmor = false, usedDefaultHealRate = false;
    for (const auto& section : document.members)
    {
        unsigned tier = 0;
        while (tier < SMR_TIER_COUNT && section.first != tiers[tier]) ++tier;
        if (tier == SMR_TIER_COUNT || (seenTiers & (1u << tier)) || section.second.kind != Value::Object)
        {
            snprintf(result, size, SMR_TEXT_INVALID_HELLDIVER_TIER, section.first.c_str());
            return 0;
        }
        seenTiers |= 1u << tier;
        unsigned price[CURRENCY_COUNT] = {}, seenCurrencies = 0, seenPerks = 0;
        SmrSampleOverride sampleCosts[SMR_PERK_COUNT] = {};
        for (const auto& entry : section.second.members)
        {
            size_t c = 0;
            while (c < sizeof currencies / sizeof currencies[0] && entry.first != currencies[c].name) ++c;
            if (c < sizeof currencies / sizeof currencies[0])
            {
                double number;
                if (seenCurrencies & (1u << c))
                {
                    snprintf(result, size, SMR_TEXT_DUPLICATE_SETTING, tiers[tier], entry.first.c_str());
                    return 0;
                }
                if (!ReadConfigNumber(entry.second, 0, UINT32_MAX, true, &number))
                {
                    snprintf(result, size, SMR_TEXT_TIER_PRICE_RANGE, tiers[tier],
                        entry.first.c_str(), UINT32_MAX);
                    return 0;
                }
                seenCurrencies |= 1u << c;
                price[currencies[c].currency] = static_cast<unsigned>(number);
                continue;
            }
            unsigned perk = 1;
            while (perk < SMR_PERK_COUNT && entry.first != perks[perk]) ++perk;
            if (perk == SMR_PERK_COUNT || static_cast<unsigned>(SmrPerkTier(static_cast<P>(perk))) != tier || (seenPerks & (1u << perk)) ||
                entry.second.kind != Value::Object)
            {
                snprintf(result, size, SMR_TEXT_INVALID_PERK_SETTING, tiers[tier],
                    entry.first.c_str());
                return 0;
            }
            seenPerks |= 1u << perk;
            unsigned seen = 0;
            bool seenSampleCost = false;
            for (const auto& setting : entry.second.members)
            {
                if (setting.first == "sample_cost")
                {
                    if (seenSampleCost)
                    {
                        snprintf(result, size, SMR_TEXT_DUPLICATE_PERK_SAMPLE_COST, tiers[tier], perks[perk]);
                        return 0;
                    }
                    if (!ReadSampleOverride(&setting.second, sampleCosts[perk]))
                    {
                        snprintf(result, size, SMR_TEXT_PERK_SAMPLE_COST, tiers[tier], perks[perk], kSampleCostRange);
                        return 0;
                    }
                    seenSampleCost = true;
                    continue;
                }
                size_t i = 0;
                while (i < sizeof fields / sizeof fields[0] && setting.first != fields[i].name) ++i;
                if (i == sizeof fields / sizeof fields[0] || !(fields[i].perks & (1u << perk)) || (seen & (1u << i)))
                {
                    snprintf(result, size, SMR_TEXT_UNKNOWN_OR_DUPLICATE_PERK_SETTING, tiers[tier], perks[perk],
                        setting.first.c_str());
                    return 0;
                }
                double number;
                if (!ReadConfigNumber(setting.second, fields[i].min, fields[i].max, fields[i].whole, &number))
                {
                    snprintf(result, size, fields[i].whole ? SMR_TEXT_PERK_WHOLE_NUMBER_RANGE :
                        SMR_TEXT_PERK_NUMBER_RANGE, tiers[tier], perks[perk], fields[i].name,
                        fields[i].min, fields[i].max);
                    return 0;
                }
                loaded[perk].*fields[i].number = number;
                if (fields[i].number == &SmrHelldiverTuning::armor_level) loaded[perk].has_armor_level = 1;
                seen |= 1u << i;
            }
            for (size_t i = 0; i < sizeof fields / sizeof fields[0]; ++i)
                if ((fields[i].perks & (1u << perk)) && !(seen & (1u << i)))
                {
                    if (fields[i].number == &SmrHelldiverTuning::armor_percent &&
                        (perk == SMR_PERK_AUTO_STIM || perk == SMR_PERK_FIELD_MEDIC))
                    {
                        loaded[perk].armor_percent = -10;
                        usedDefaultSuperArmor = true;
                        continue;
                    }
                    /* Configs written before heal_per_second existed keep the original 1 HP/s rate. */
                    if (fields[i].number == &SmrHelldiverTuning::heal_per_second)
                    {
                        loaded[perk].heal_per_second = 1;
                        usedDefaultHealRate = true;
                        continue;
                    }
                    snprintf(result, size, SMR_TEXT_MISSING_PERK_SETTING, tiers[tier], perks[perk], fields[i].name);
                    return 0;
                }
        }
        if (!seenCurrencies)
        {
            snprintf(result, size, SMR_TEXT_MISSING_HELLDIVER_PRICE, tiers[tier]);
            return 0;
        }
        for (unsigned perk = 1; perk < SMR_PERK_COUNT; ++perk)
        {
            if (static_cast<unsigned>(SmrPerkTier(static_cast<P>(perk))) != tier) continue;
            if (!(seenPerks & (1u << perk)))
            {
                snprintf(result, size, SMR_TEXT_MISSING_SETTING, tiers[tier], perks[perk]);
                return 0;
            }
            memcpy(loaded[perk].price, price, sizeof price);
            if (sampleCosts[perk].set) loaded[perk].price[SmrTierSample(tier)] = sampleCosts[perk].amount;
        }
    }
    for (unsigned tier = 0; tier < SMR_TIER_COUNT; ++tier)
        if (!(seenTiers & (1u << tier)))
        {
            snprintf(result, size, SMR_TEXT_MISSING_HELLDIVER_TIER, tiers[tier]);
            return 0;
        }
    for (unsigned i = 0; i < SMR_PERK_COUNT; ++i) tuning[i] = loaded[i];
        if (usedDefaultSuperArmor || usedDefaultHealRate)
            snprintf(result, size, "%s%s%s", usedDefaultSuperArmor ? SMR_TEXT_DEFAULT_SUPER_ARMOR : "",
                usedDefaultSuperArmor && usedDefaultHealRate ? " " : "",
                usedDefaultHealRate ? SMR_TEXT_DEFAULT_HEAL_RATE : "");
        else if (size) result[0] = '\0';
    return 1;
}

extern "C" int SmrLoadHelldiverConfig(SmrHelldiverTuning tuning[SMR_PERK_COUNT], char* result, size_t size,
    const SmrConfigInput* input)
{
    return LoadGameplayFile(L"helldiver-upgrades.json", input, result, size, [&](const auto& text)
        { return ReadHelldiverConfig(text, tuning, result, size); });
}

static bool StratagemObject(const hfjson::Value& value, const std::string& path, std::string& why)
{
    if (value.kind != hfjson::Value::Object || value.members.empty())
    {
        why = SMR_TEXT_EXPECTED_OBJECT + path;
        return false;
    }
    for (size_t i = 0; i < value.members.size(); ++i)
        for (size_t j = 0; j < i; ++j)
            if (value.members[i].first == value.members[j].first)
            {
                why = SMR_TEXT_DUPLICATE_SETTING_PREFIX + path + "." + value.members[i].first;
                return false;
            }
    return true;
}

struct StratagemEffectField
{
    const char* key;
    unsigned effects;
    SmrStratagemValue field;
    double min, max;
    bool whole = false;
};

static constexpr unsigned kLaserEffects = (1u << SMR_STRAT_LASER_DAMAGE) | (1u << SMR_STRAT_LASER_DURATION) |
    (1u << SMR_STRAT_LASER_TRACKING);
static constexpr StratagemEffectField kStratagemEffectFields[] = {
        {"ammo_percent", 1u << SMR_STRAT_AMMO, SMR_STRAT_VALUE_AMOUNT, 0, 1000},
        {"health_percent", (1u << SMR_STRAT_HEALTH) | (1u << SMR_STRAT_EXOSUIT_HEALTH),
            SMR_STRAT_VALUE_AMOUNT, 0, 1000},
        {"extra_uses", 1u << SMR_STRAT_EAGLE_USE, SMR_STRAT_VALUE_AMOUNT, 1, 100, true},
        {"damage_percent", kLaserEffects, SMR_STRAT_VALUE_AMOUNT, -99, 1000},
        {"duration_percent", kLaserEffects, SMR_STRAT_VALUE_DURATION, -99, 1000},
        {"tracking_percent", kLaserEffects, SMR_STRAT_VALUE_TRACKING, -99, 1000},
        {"delay_ms", 1u << SMR_STRAT_RAILCANNON_REPEAT, SMR_STRAT_VALUE_AMOUNT, 1, 86400000, true},
        {"call_in_extra_seconds", 1u << SMR_STRAT_EAGLE_REPEAT, SMR_STRAT_VALUE_AMOUNT, 0, 60},
        {"delay_ms", 1u << SMR_STRAT_EAGLE_REPEAT, SMR_STRAT_VALUE_DURATION, 1, 86400000, true},
        {"distance_min", 1u << SMR_STRAT_EAGLE_REPEAT, SMR_STRAT_VALUE_DISTANCE_MIN, 0, FLT_MAX},
        {"distance_max", 1u << SMR_STRAT_EAGLE_REPEAT, SMR_STRAT_VALUE_DISTANCE_MAX, 0, FLT_MAX},
        {"angle_min_degrees", 1u << SMR_STRAT_EAGLE_REPEAT, SMR_STRAT_VALUE_ANGLE_MIN, 0, 180},
        {"angle_max_degrees", 1u << SMR_STRAT_EAGLE_REPEAT, SMR_STRAT_VALUE_ANGLE_MAX, 0, 180},
        {"attack.primary.projectile", 1u << SMR_STRAT_PATRIOT_BOLT_GUN, SMR_STRAT_VALUE_PROJECTILE, 1, UINT16_MAX, true},
        {"weapon.fire_rate", 1u << SMR_STRAT_PATRIOT_BOLT_GUN, SMR_STRAT_VALUE_FIRE_RATE, 1, INT32_MAX},
        {"weapon.capacity", 1u << SMR_STRAT_PATRIOT_BOLT_GUN, SMR_STRAT_VALUE_CAPACITY, 1, 2047, true},
        {"shell_interval_percent", 1u << SMR_STRAT_GATLING_SLOW, SMR_STRAT_VALUE_AMOUNT, 0, 1000},
        {"shell_interval_percent", 1u << SMR_STRAT_GATLING_FAST, SMR_STRAT_VALUE_AMOUNT, -99, 0},
        {"salvos_percent", 1u << SMR_STRAT_GATLING_COOLDOWN, SMR_STRAT_VALUE_AMOUNT, -99, 0},
        {"cooldown_percent", 1u << SMR_STRAT_GATLING_COOLDOWN, SMR_STRAT_VALUE_COOLDOWN, -99, 0},
        {"orbital.aim_step_min", 1u << SMR_STRAT_GATLING_STEADY, SMR_STRAT_VALUE_AIM_STEP_MIN, 0, 100},
        {"orbital.aim_step_max", 1u << SMR_STRAT_GATLING_STEADY, SMR_STRAT_VALUE_AIM_STEP_MAX, 0, 100},
        {"orbital.salvo_scatter", 1u << SMR_STRAT_GATLING_STEADY, SMR_STRAT_VALUE_SALVO_SCATTER, 0, 100},
        {"orbital.scatter", 1u << SMR_STRAT_GATLING_STEADY, SMR_STRAT_VALUE_SHELL_SCATTER, 0, 100},
        {"search_radius", (1u << SMR_STRAT_GATLING_CHAFF) | (1u << SMR_STRAT_GATLING_HEAVY),
            SMR_STRAT_VALUE_AMOUNT, 1, 100, true},
        {"tracking_speed", (1u << SMR_STRAT_GATLING_CHAFF) | (1u << SMR_STRAT_GATLING_HEAVY),
            SMR_STRAT_VALUE_TRACKING_SPEED, 0.01, 1000},
        {"cooldown_percent", (1u << SMR_STRAT_GATLING_CHAFF) | (1u << SMR_STRAT_GATLING_HEAVY),
            SMR_STRAT_VALUE_COOLDOWN, 0, 1000},
        {"range_percent", 1u << SMR_STRAT_JUMP_RAPID, SMR_STRAT_VALUE_AMOUNT, -99, 0},
        {"cooldown_percent", 1u << SMR_STRAT_JUMP_RAPID, SMR_STRAT_VALUE_COOLDOWN, -99, 0},
        {"range_percent", 1u << SMR_STRAT_JUMP_RANGE, SMR_STRAT_VALUE_AMOUNT, 0, 1000},
        {"cooldown_percent", 1u << SMR_STRAT_JUMP_RANGE, SMR_STRAT_VALUE_COOLDOWN, 0, 1000},
        {"hover_duration_percent", 1u << SMR_STRAT_HOVER_HEAVY, SMR_STRAT_VALUE_AMOUNT, 0, 1000},
        {"recharge_percent", 1u << SMR_STRAT_HOVER_HEAVY, SMR_STRAT_VALUE_COOLDOWN, 0, 1000},
        {"hover_duration_percent", 1u << SMR_STRAT_HOVER_LIGHT, SMR_STRAT_VALUE_AMOUNT, -99, 0},
        {"recharge_percent", 1u << SMR_STRAT_HOVER_LIGHT, SMR_STRAT_VALUE_COOLDOWN, -99, 0},
        {"vertical_speed_range_end_percent", 1u << SMR_STRAT_HOVER_ENGINE, SMR_STRAT_VALUE_AMOUNT, 0, 1000},
        {"forward_speed_percent", 1u << SMR_STRAT_JUMP_ASSAULT, SMR_STRAT_VALUE_AMOUNT, 0, 1000},
        {"cooldown_seconds", 1u << SMR_STRAT_JUMP_ASSAULT, SMR_STRAT_VALUE_COOLDOWN, 0.1, 86400},
        {"vertical_launch_percent", 1u << SMR_STRAT_JUMP_ASSAULT, SMR_STRAT_VALUE_JUMP_VERTICAL, -99, 0},
        {"launch_duration_percent", 1u << SMR_STRAT_JUMP_ASSAULT, SMR_STRAT_VALUE_JUMP_LAUNCH, -99, 0},
        {"landing_delay_percent", 1u << SMR_STRAT_JUMP_ASSAULT, SMR_STRAT_VALUE_JUMP_DELAY, -99, 0},
        {"jump.vertical_launch_velocity", 1u << SMR_STRAT_JUMP_ASSAULT, SMR_STRAT_VALUE_JUMP_VERTICAL_SPEED, 0, FLT_MAX},
        {"jump.launch_forward_ratio", 1u << SMR_STRAT_JUMP_ASSAULT, SMR_STRAT_VALUE_JUMP_LAUNCH_RATIO, 0, 1},
        {"jump.launch_duration", 1u << SMR_STRAT_JUMP_ASSAULT, SMR_STRAT_VALUE_JUMP_LAUNCH_TIME, 0, FLT_MAX},
        {"jump.takeoff_forward_speed", 1u << SMR_STRAT_JUMP_ASSAULT, SMR_STRAT_VALUE_JUMP_FORWARD_SPEED, 0, 50},
        {"jump.takeoff_speed", 1u << SMR_STRAT_JUMP_ASSAULT, SMR_STRAT_VALUE_JUMP_TAKEOFF_SPEED, 0, 50},
        {"jump.sustain_duration", 1u << SMR_STRAT_JUMP_ASSAULT, SMR_STRAT_VALUE_JUMP_SUSTAIN_TIME, 0, FLT_MAX},
        {"jump.sustain_forward_ratio", 1u << SMR_STRAT_JUMP_ASSAULT, SMR_STRAT_VALUE_JUMP_SUSTAIN_RATIO, 0, 1},
        {"jump.sustain_thrust", 1u << SMR_STRAT_JUMP_ASSAULT, SMR_STRAT_VALUE_JUMP_SUSTAIN_THRUST, 0, FLT_MAX},
        {"jump.air_control_acceleration", 1u << SMR_STRAT_JUMP_ASSAULT, SMR_STRAT_VALUE_JUMP_AIR_ACCELERATION, 0, FLT_MAX},
        {"jump.air_control_max_speed", 1u << SMR_STRAT_JUMP_ASSAULT, SMR_STRAT_VALUE_JUMP_AIR_MAX_SPEED, 0, FLT_MAX},
        {"jump.sustain_start_speed", 1u << SMR_STRAT_JUMP_ASSAULT, SMR_STRAT_VALUE_JUMP_SUSTAIN_START, 0, FLT_MAX},
        {"jump.sustain_start_delay", 1u << SMR_STRAT_JUMP_ASSAULT, SMR_STRAT_VALUE_JUMP_SUSTAIN_DELAY, 0, FLT_MAX},
        {"jump.sustain_cutoff_speed", 1u << SMR_STRAT_JUMP_ASSAULT, SMR_STRAT_VALUE_JUMP_SUSTAIN_CUTOFF, 0, FLT_MAX},
};

static const StratagemEffectField* FindStratagemEffectField(SmrStratagemEffect effect, const std::string& key)
{
    if (effect <= SMR_STRAT_NONE || effect >= SMR_STRAT_EFFECT_COUNT) return nullptr;
    const auto* field = std::find_if(std::begin(kStratagemEffectFields), std::end(kStratagemEffectFields),
        [&](const auto& candidate) { return (candidate.effects & (1u << effect)) && key == candidate.key; });
    return field == std::end(kStratagemEffectFields) ? nullptr : field;
}

bool StratagemValueField(SmrStratagemEffect effect, const std::string& key, SmrStratagemValue& field)
{
    const auto* found = FindStratagemEffectField(effect, key);
    if (!found) return false;
    field = found->field;
    return true;
}

static std::string StratagemBound(double value)
{
    char text[32];
    snprintf(text, sizeof text, "%.17g", value);
    return text;
}

static bool ReadStratagemEffectValues(const hfjson::Value& object, SmrStratagemEffect effect, const std::string& path,
    SmrStratagemOverrides& overrides, std::string& why)
{
    if (!StratagemObject(object, path, why)) return false;
    for (const auto& value : object.members)
    {
        const auto* field = FindStratagemEffectField(effect, value.first);
        if (!field)
        {
            why = SMR_TEXT_EFFECT_UNKNOWN_SETTING + path + "." + value.first + ".";
            return false;
        }
        if (value.second.IsNull()) continue;
        if (!ReadConfigNumber(value.second, field->min, field->max, field->whole, &overrides.values[field->field]))
        {
            why = SMR_TEXT_EFFECT_INVALID_VALUE + path + "." + value.first + SMR_TEXT_EFFECT_EXPECTED_VALUE +
                (field->whole ? SMR_TEXT_WHOLE_NUMBER : SMR_TEXT_NUMBER) + SMR_TEXT_RANGE_FROM +
                StratagemBound(field->min) + SMR_TEXT_RANGE_TO + StratagemBound(field->max) + ").";
            return false;
        }
        overrides.set |= 1u << field->field;
    }
    return true;
}

static bool ReadStratagemOptions(const hfjson::Value& object, size_t tier, const std::string& path,
    bool effectValues, SmrStratagemTuning& tuning, std::string& why)
{
    if (!StratagemObject(object, path, why)) return false;
    for (const auto& stratagem : object.members)
    {
        size_t i = 0;
        while (i < STRATAGEM_UPGRADE_COUNT && stratagem.first != kStratagemUpgrades[i].name) ++i;
        const auto name = path + "." + stratagem.first;
        if (i == STRATAGEM_UPGRADE_COUNT || !kStratagemUpgrades[i].first[tier])
        {
            why = SMR_TEXT_TIER_NO_UPGRADE + name + ".";
            return false;
        }
        if (!StratagemObject(stratagem.second, name, why)) return false;
        const auto& upgrade = kStratagemUpgrades[i];
        for (const auto& option : stratagem.second.members)
        {
            size_t effect = upgrade.first[tier];
            while (effect <= upgrade.last[tier] && option.first != kStratagemEffectKeys[effect]) ++effect;
            if (effect > upgrade.last[tier])
            {
                why = SMR_TEXT_UNKNOWN_OPTION_PREFIX + name + "." + option.first + ".";
                return false;
            }
            if (effectValues)
            {
                if (!ReadStratagemEffectValues(option.second, static_cast<SmrStratagemEffect>(effect),
                        name + "." + option.first, tuning.effects[i][effect], why)) return false;
            }
            else if (!ReadSampleOverride(&option.second, tuning.sample_costs[i][effect]))
            {
                why = name + "." + option.first + kSampleCostRange;
                return false;
            }
        }
    }
    return true;
}

static bool ReadStratagemFieldOverrides(const hfjson::Value& object, size_t tier, const std::string& path,
    SmrStratagemTuning& tuning, std::string& why)
{
    if (object.kind == hfjson::Value::Object && object.members.empty()) return true;
    if (!StratagemObject(object, path, why)) return false;
    for (const auto& stratagem : object.members)
    {
        size_t row = 0;
        while (row < STRATAGEM_UPGRADE_COUNT && stratagem.first != kStratagemUpgrades[row].name) ++row;
        const auto name = path + "." + stratagem.first;
        if (row == STRATAGEM_UPGRADE_COUNT || !kStratagemUpgrades[row].first[tier])
        {
            why = SMR_TEXT_TIER_NO_UPGRADE + name + ".";
            return false;
        }
        if (!StratagemObject(stratagem.second, name, why)) return false;
        const auto& upgrade = kStratagemUpgrades[row];
        for (const auto& option : stratagem.second.members)
        {
            size_t effect = upgrade.first[tier];
            while (effect <= upgrade.last[tier] && option.first != kStratagemEffectKeys[effect]) ++effect;
            const auto optionPath = name + "." + option.first;
            if (effect > upgrade.last[tier])
            {
                why = SMR_TEXT_UNKNOWN_OPTION_PREFIX + optionPath + ".";
                return false;
            }
            if (!StratagemObject(option.second, optionPath, why)) return false;
            SmrStratagemFieldEdit edits[SMR_STRATAGEM_EDIT_LIMIT];
            const auto selected = static_cast<SmrStratagemEffect>(effect);
            const auto count = SmrStratagemFieldEdits(&tuning, row, upgrade.type, selected, edits);
            for (const auto& entry : option.second.members)
            {
                size_t field = 0;
                while (field < count && entry.first != SmrStratagemFieldSpecAt(edits[field].field)->path) ++field;
                auto fieldId = field < count ? edits[field].field : SMR_STRATAGEM_FIELD_COUNT;
                for (int candidate = 0; fieldId == SMR_STRATAGEM_FIELD_COUNT && candidate < SMR_STRATAGEM_FIELD_COUNT;
                    ++candidate)
                {
                    const auto id = static_cast<SmrStratagemField>(candidate);
                    if (SmrOptionalJumpField(selected, id) && entry.first == SmrStratagemFieldSpecAt(id)->path)
                        fieldId = id;
                }
                const auto fieldPath = optionPath + "." + entry.first;
                if (fieldId == SMR_STRATAGEM_FIELD_COUNT)
                {
                    why = SMR_TEXT_STRATAGEM_UNKNOWN_NATIVE_FIELD + fieldPath + ".";
                    return false;
                }
                if (entry.second.IsNull()) continue;
                if (!StratagemObject(entry.second, fieldPath, why)) return false;
                const auto* operation = entry.second.Find("operation", hfjson::Value::String);
                const auto* value = entry.second.Find("value");
                unsigned op = 0;
                while (operation && op <= SMR_STRAT_OP_ADD &&
                    operation->text != SmrStratagemOpName(static_cast<SmrStratagemOp>(op))) ++op;
                const auto* spec = SmrStratagemFieldSpecAt(fieldId);
                double number;
                const double min = op == SMR_STRAT_OP_PERCENT ? -100 :
                    op == SMR_STRAT_OP_ADD ? -spec->max : spec->min;
                const double max = op == SMR_STRAT_OP_PERCENT ? 1000 : spec->max;
                if (entry.second.members.size() != 2 || !operation || op > SMR_STRAT_OP_ADD || !value ||
                    (spec->reference && op != SMR_STRAT_OP_SET) ||
                    !ReadConfigNumber(*value, min, max, false, &number) ||
                    (op != SMR_STRAT_OP_PERCENT && spec->field->type != HF_TYPE_F32 && number != std::floor(number)))
                {
                    why = SMR_TEXT_STRATAGEM_INVALID_NATIVE_EDIT + fieldPath + ".";
                    return false;
                }
                if (tuning.field_override_count == SMR_MAX_STRATAGEM_FIELD_OVERRIDES)
                {
                    why = SMR_TEXT_STRATAGEM_TOO_MANY_FIELD_EDITS;
                    return false;
                }
                auto& override = tuning.field_overrides[tuning.field_override_count++];
                override = {number, static_cast<uint8_t>(row), static_cast<uint8_t>(effect),
                    static_cast<uint8_t>(fieldId), static_cast<uint8_t>(op)};
            }
        }
    }
    return true;
}

static int ReadStratagemConfig(const std::string& text, SmrStratagemTuning* tuning, char* result, size_t size,
    bool validateRelations = true)
{
    using namespace hfjson;
    Value document;
    std::string why;
    constexpr const char* tiers[] = {"plus", "elite", "super"};
    constexpr struct {
        const char* key;
        SmrHelldiverTier tier;
        double min, max;
        double SmrStratagemTuning::* field;
        bool whole = false;
    } fields[] = {
        {"sentry_ammo_percent", SMR_TIER_PLUS, 0, 1000, &SmrStratagemTuning::ammo_percent},
        {"sentry_health_percent", SMR_TIER_ELITE, 0, 1000, &SmrStratagemTuning::health_percent},
        {"eagle_extra_uses", SMR_TIER_ELITE, 1, 100, nullptr, true},
        {"laser_bonus_percent", SMR_TIER_SUPER, 0, 1000, &SmrStratagemTuning::laser_bonus_percent},
        {"laser_penalty_percent", SMR_TIER_SUPER, 0, 99, &SmrStratagemTuning::laser_penalty_percent},
        {"eagle_call_in_extra_seconds", SMR_TIER_SUPER, 0, 60, &SmrStratagemTuning::eagle_call_in_extra_seconds},
        {"eagle_follow_up_delay_ms", SMR_TIER_SUPER, 1, 86400000, &SmrStratagemTuning::eagle_follow_up_delay_ms, true},
        {"eagle_follow_up_distance_min", SMR_TIER_SUPER, 0, FLT_MAX, &SmrStratagemTuning::eagle_follow_up_distance_min},
        {"eagle_follow_up_distance_max", SMR_TIER_SUPER, 0, FLT_MAX, &SmrStratagemTuning::eagle_follow_up_distance_max},
        {"eagle_follow_up_angle_min_degrees", SMR_TIER_SUPER, 0, 180,
            &SmrStratagemTuning::eagle_follow_up_angle_min_degrees},
        {"eagle_follow_up_angle_max_degrees", SMR_TIER_SUPER, 0, 180,
            &SmrStratagemTuning::eagle_follow_up_angle_max_degrees},
        {"railcannon_follow_up_delay_ms", SMR_TIER_SUPER, 1, 86400000,
            &SmrStratagemTuning::railcannon_follow_up_delay_ms, true},
    };
    SmrStratagemTuning loaded = {};
    if (!Parse(text, &document, &why) ||
        !StratagemObject(document, "stratagems", why))
    {
        snprintf(result, size, "%s", why.c_str());
        return 0;
    }
    if (document.members.size() != SMR_TIER_COUNT)
    {
        snprintf(result, size, SMR_TEXT_EXPECTED_STRATAGEM_TIERS);
        return 0;
    }
    for (size_t tier = 0; tier < SMR_TIER_COUNT; ++tier)
    {
        const auto* section = document.Find(tiers[tier]);
        if (!section || !StratagemObject(*section, tiers[tier], why))
        {
            snprintf(result, size, SMR_TEXT_INVALID_STRATAGEM_TIER, tiers[tier], why.c_str());
            return 0;
        }
        size_t read = 0;
        bool priced = false;
        for (size_t c = 0; c < CURRENCY_COUNT; ++c)
            if (const auto* value = section->Find(kCurrencyKeys[c]))
            {
                double number;
                if (!ReadConfigNumber(*value, 0, UINT32_MAX, true, &number))
                {
                    snprintf(result, size, SMR_TEXT_INVALID_STRATAGEM_PRICE, tiers[tier], kCurrencyKeys[c]);
                    return 0;
                }
                loaded.price[tier][c] = static_cast<unsigned>(number);
                priced |= number > 0;
                ++read;
            }
        for (const auto& field : fields)
        {
            if (field.tier != tier) continue;
            const auto* value = section->Find(field.key);
            double number;
            if (!value || !ReadConfigNumber(*value, field.min, field.max, field.whole, &number))
            {
                snprintf(result, size, SMR_TEXT_INVALID_STRATAGEM_SETTING, tiers[tier], field.key);
                return 0;
            }
            if (field.field) loaded.*field.field = number;
            else loaded.eagle_uses = static_cast<unsigned>(number);
            ++read;
        }
        for (const char* key : {"sample_costs", "effects"})
            if (const auto* options = section->Find(key))
            {
                if (!ReadStratagemOptions(*options, tier, std::string(tiers[tier]) + "." + key,
                        !strcmp(key, "effects"), loaded, why))
                {
                    snprintf(result, size, "%s", why.c_str());
                    return 0;
                }
                ++read;
            }
        if (const auto* overrides = section->Find("field_overrides"))
        {
            if (!ReadStratagemFieldOverrides(*overrides, tier, std::string(tiers[tier]) + ".field_overrides",
                    loaded, why))
            {
                snprintf(result, size, "%s", why.c_str());
                return 0;
            }
            ++read;
        }
        if (!priced || read != section->members.size())
        {
            snprintf(result, size, SMR_TEXT_INVALID_STRATAGEM_TIER_PRICE, tiers[tier]);
            return 0;
        }
    }
    if (!validateRelations)
    {
        *tuning = loaded;
        if (size) result[0] = '\0';
        return 1;
    }
    if (loaded.eagle_follow_up_distance_min > loaded.eagle_follow_up_distance_max)
    {
        snprintf(result, size, SMR_TEXT_FOLLOWUP_DISTANCE_BOUNDS);
        return 0;
    }
    if (loaded.eagle_follow_up_angle_min_degrees > loaded.eagle_follow_up_angle_max_degrees)
    {
        snprintf(result, size, SMR_TEXT_FOLLOWUP_ANGLE_BOUNDS);
        return 0;
    }
    for (size_t i = 0; i < STRATAGEM_UPGRADE_COUNT; ++i)
    {
        if (kStratagemUpgrades[i].first[SMR_TIER_PLUS] == SMR_STRAT_GATLING_STEADY)
        {
            SmrStratagemFieldEdit edits[SMR_STRATAGEM_EDIT_LIMIT];
            SmrStratagemFieldEdits(&loaded, i, kStratagemUpgrades[i].type, SMR_STRAT_GATLING_STEADY, edits);
            if (edits[0].operation == SMR_STRAT_OP_SET && edits[1].operation == SMR_STRAT_OP_SET &&
                edits[0].value > edits[1].value)
            {
                snprintf(result, size, SMR_TEXT_STEADY_SPREAD_AIM_BOUNDS, kStratagemUpgrades[i].name);
                return 0;
            }
        }
        if (kStratagemUpgrades[i].first[SMR_TIER_SUPER] != SMR_STRAT_EAGLE_REPEAT) continue;
        if (SmrStratagemEffectValue(&loaded, i, SMR_STRAT_EAGLE_REPEAT, SMR_STRAT_VALUE_DISTANCE_MIN) >
            SmrStratagemEffectValue(&loaded, i, SMR_STRAT_EAGLE_REPEAT, SMR_STRAT_VALUE_DISTANCE_MAX))
        {
            snprintf(result, size, SMR_TEXT_FOLLOWUP_OPTION_DISTANCE_BOUNDS, kStratagemUpgrades[i].name);
            return 0;
        }
        if (SmrStratagemEffectValue(&loaded, i, SMR_STRAT_EAGLE_REPEAT, SMR_STRAT_VALUE_ANGLE_MIN) >
            SmrStratagemEffectValue(&loaded, i, SMR_STRAT_EAGLE_REPEAT, SMR_STRAT_VALUE_ANGLE_MAX))
        {
            snprintf(result, size, SMR_TEXT_FOLLOWUP_OPTION_ANGLE_BOUNDS, kStratagemUpgrades[i].name);
            return 0;
        }
    }
    *tuning = loaded;
    if (size) result[0] = '\0';
    return 1;
}

bool ReadStratagemInheritedConfig(const std::string& text, SmrStratagemTuning* tuning, char* result, size_t size)
{
    // Overrides can make inherited pairs valid; the editor still needs the individual inherited values.
    return ReadStratagemConfig(text, tuning, result, size, false) != 0;
}

extern "C" int SmrLoadStratagemConfig(SmrStratagemTuning* tuning, char* result, size_t size, const SmrConfigInput* input)
{
    return LoadGameplayFile(L"stratagem-upgrades.json", input, result, size, [&](const auto& text)
        { return ReadStratagemConfig(text, tuning, result, size); }, true);
}

static bool ValidateGameplayText(const char* name, const std::string& text, char* result, size_t size)
{
    if (!strcmp(name, "destroyer-upgrades.json"))
    {
        SmrUpgradeTuning tuning[SMR_UPGRADE_COUNT];
        return ReadUpgradeConfig(text, tuning, result, size) != 0;
    }
    if (!strcmp(name, "helldiver-upgrades.json"))
    {
        SmrHelldiverTuning tuning[SMR_PERK_COUNT];
        return ReadHelldiverConfig(text, tuning, result, size) != 0;
    }
    if (!strcmp(name, kEquipmentFile))
        return ValidateEquipmentText(text, result, size);
    if (!strcmp(name, "stratagem-upgrades.json"))
    {
        SmrStratagemTuning tuning;
        return ReadStratagemConfig(text, &tuning, result, size) != 0;
    }
    if (!strcmp(name, "exchange-rates.json"))
    {
        unsigned points[CURRENCY_COUNT];
        return ReadExchangeRates(text, points, result, size) != 0;
    }
    if (!strcmp(name, "mission-rewards.json"))
    {
        unsigned rate;
        return ReadMissionRewards(text, &rate, result, size) != 0;
    }
    hfjson::Value document;
    std::string why;
    if (!hfjson::Parse(text, &document, &why) || document.kind != hfjson::Value::Object)
    {
        snprintf(result, size, SMR_TEXT_EXPECTED_MODDED_CONTENT, why.c_str());
        return false;
    }

    for (const auto& mod : document.members)
    {
        if (mod.second.kind != hfjson::Value::Object) goto invalid;
        for (const auto& category : mod.second.members)
        {
            const bool enemy = category.first == "enemies";
            if ((!enemy && category.first != "weapons" && category.first != "stratagems") ||
                category.second.kind != hfjson::Value::Object) goto invalid;
            for (const auto& entry : category.second.members)
            {
                double number;
                if (!ReadConfigNumber(entry.second, enemy ? 0 : 1,
                        enemy ? SMR_KILL_MAX_VALUE : UINT32_MAX / SMR_MAX_RESTRICTED_ITEMS, true, &number))
                    goto invalid;
            }
        }
    }
    return true;
invalid:
    snprintf(result, size, SMR_TEXT_INVALID_MODDED_CONTENT);
    return false;
}

bool ValidateConfigFile(const char* name, const std::wstring& path, char* result, size_t size, bool validateOverrides)
{
    if (!strcmp(name, "prices.json") || !strcmp(name, "kill-rewards.json"))
        return ValidatePriceConfig(name, path, result, size, validateOverrides);
    return ReadConfigPath(path, result, size, [&](const auto& text)
        { return ValidateGameplayText(name, text, result, size); }) != 0;
}
