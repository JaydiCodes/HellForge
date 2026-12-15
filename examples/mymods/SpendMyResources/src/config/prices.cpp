#include "json.h"
#include "../text/diagnostics.h"
#include "config_path.h"
#include "price_catalogue.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include "../access/access_items.h"

static int QualifiedModContent(const std::string& name)
{
    return name.find(':') != std::string::npos || name.find('/') != std::string::npos;
}

bool IsOptionalVanillaPrice(const VanillaPriceChoice& choice)
{
    const auto kind = choice.category == SMR_PRICE_STRATAGEM ? PRICE_STRATAGEM : PRICE_WEAPON;
    return std::none_of(kLoadoutPrices, kLoadoutPrices + PRICE_COUNT, [&](const AccessItem& item) {
        return (item.kind == kind && item.id == choice.id) || !strcmp(item.name, choice.name);
    });
}

bool KnownPriceOverride(const std::string& name)
{
    if (QualifiedModContent(name)) return true;
    for (const auto& choice : kVanillaPriceChoices)
        if (name == choice.name) return IsOptionalVanillaPrice(choice);
    return false;
}

static bool ReadAmount(const hfjson::Value& value, unsigned maximum, unsigned& amount)
{
    if (value.kind != hfjson::Value::Number || value.text.empty() || value.text.size() > 10 ||
        value.text.find_first_not_of("0123456789") != std::string::npos)
        return false;
    const auto number = strtoull(value.text.c_str(), nullptr, 10);
    if (number > maximum) return false;
    amount = static_cast<unsigned>(number);
    return true;
}

static int ReadPrices(const std::string& text, const char* const* names, unsigned* prices,
    size_t count, char* result, size_t size, bool validateOverrides = false, size_t requiredCount = SIZE_MAX)
{
    using namespace hfjson;
    std::string why;
    Value document;
    if (!Parse(text, &document, &why))
    {
        snprintf(result, size, "%s", why.c_str());
        return 0;
    }
    if (document.kind != Value::Object || !count)
    {
        snprintf(result, size, SMR_TEXT_EXPECTED_ITEM_PRICES);
        return 0;
    }
    std::vector<unsigned> loaded(count);
    std::vector<bool> listed(count);
    for (size_t i = requiredCount; i < count; ++i) loaded[i] = prices[i];
    for (const auto& member : document.members)
    {
        size_t index = 0;
        while (index < count && member.first != names[index]) ++index;
        if (index == count)
        {
            if (KnownPriceOverride(member.first))
            {
                constexpr unsigned maxOverride = UINT32_MAX / SMR_MAX_RESTRICTED_ITEMS;
                unsigned amount;
                if (!validateOverrides || ReadAmount(member.second, maxOverride, amount)) continue;
                snprintf(result, size, SMR_TEXT_INVALID_ITEM_PRICE,
                    member.first.c_str(), maxOverride);
                return 0;
            }
            snprintf(result, size, SMR_TEXT_UNKNOWN_ITEM, member.first.c_str());
            return 0;
        }
        if (listed[index])
        {
            snprintf(result, size, SMR_TEXT_DUPLICATE_ITEM, names[index]);
            return 0;
        }
        const unsigned maximum = SmrMaxLoadoutPrice(index, std::min(count, requiredCount));
        if (!ReadAmount(member.second, maximum, loaded[index]))
        {
            snprintf(result, size, SMR_TEXT_INVALID_ITEM_PRICE, names[index], maximum);
            return 0;
        }
        listed[index] = true;
    }
    for (size_t i = 0; i < count; ++i)
        if (i < requiredCount && !listed[i])
        {
            snprintf(result, size, SMR_TEXT_MISSING_ITEM, names[i]);
            return 0;
        }
    for (size_t i = 0; i < count; ++i) prices[i] = loaded[i];
    return 1;
}

extern "C" int SmrLoadPrices(const char* const* names, unsigned* prices, size_t count, char* result, size_t size,
    const SmrConfigInput* input)
{
    return LoadGameplayFile(L"prices.json", input, result, size, [&](const auto& text)
        { return ReadPrices(text, names, prices, count, result, size); });
}

/* Unlike prices.json, enemies may be left out: they keep the default value. */
static int ReadKillRewards(const std::string& text, const char* const* names, unsigned* values, size_t count,
    char* result, size_t size, bool validateOverrides = false, size_t builtinCount = SIZE_MAX,
    const char* const* moddedTitles = nullptr)
{
    using namespace hfjson;
    std::string why;
    Value document;
    if (!Parse(text, &document, &why))
    {
        snprintf(result, size, "%s", why.c_str());
        return 0;
    }
    if (document.kind != Value::Object)
    {
        snprintf(result, size, SMR_TEXT_EXPECTED_KILL_REWARDS);
        return 0;
    }
    unsigned defaultReward = SMR_KILL_DEFAULT_VALUE;
    bool defaultListed = false;
    std::vector<unsigned> loaded(count);
    std::vector<bool> listed(count);
    std::vector<bool> titleListed(moddedTitles ? count : 0);
    for (size_t i = builtinCount; i < count; ++i) loaded[i] = values[i];
    for (const auto& member : document.members)
    {
        if (member.first == kDefaultKillRewardKey)
        {
            if (defaultListed)
            {
                snprintf(result, size, SMR_TEXT_DUPLICATE_KILL_REWARD, kDefaultKillRewardKey);
                return 0;
            }
            if (!ReadAmount(member.second, SMR_KILL_MAX_VALUE, defaultReward))
            {
                snprintf(result, size, SMR_TEXT_INVALID_REWARD_VALUE,
                    kDefaultKillRewardKey, SMR_KILL_MAX_VALUE);
                return 0;
            }
            defaultListed = true;
            continue;
        }
        size_t index = 0;
        bool matchesTitle = false;
        for (; index < count; ++index)
        {
            if (member.first == names[index]) break;
            if (moddedTitles && index >= builtinCount && member.first == moddedTitles[index - builtinCount])
            {
                matchesTitle = true;
                break;
            }
        }
        if (index == count)
        {
            if (QualifiedModContent(member.first))
            {
                unsigned amount;
                if (!validateOverrides || ReadAmount(member.second, SMR_KILL_MAX_VALUE, amount)) continue;
                snprintf(result, size, SMR_TEXT_INVALID_REWARD_VALUE,
                    member.first.c_str(), SMR_KILL_MAX_VALUE);
                return 0;
            }
            snprintf(result, size, SMR_TEXT_UNKNOWN_ENEMY, member.first.c_str());
            return 0;
        }
        if (matchesTitle ? titleListed[index] : listed[index])
        {
            snprintf(result, size, SMR_TEXT_DUPLICATE_ENEMY, names[index]);
            return 0;
        }
        if (!ReadAmount(member.second, SMR_KILL_MAX_VALUE, loaded[index]))
        {
            snprintf(result, size, SMR_TEXT_INVALID_REWARD_VALUE, names[index],
                SMR_KILL_MAX_VALUE);
            return 0;
        }
        if (matchesTitle) titleListed[index] = true;
        else listed[index] = true;
    }
    for (size_t i = 0; i < count; ++i)
        values[i] = i < builtinCount && !listed[i] ? defaultReward : loaded[i];
    return 1;
}

extern "C" int SmrLoadKillRewards(const char* const* names, unsigned* values, size_t count, char* result, size_t size,
    const SmrConfigInput* input)
{
    return LoadGameplayFile(L"kill-rewards.json", input, result, size, [&](const auto& text)
        { return ReadKillRewards(text, names, values, count, result, size); });
}

extern "C" int SmrLoadLiveValues(int prices, const char* const* names, unsigned* values, size_t count,
    size_t builtin_count, const char* const* modded_enemy_titles, char* result, size_t size, const SmrConfigInput* input)
{
    return LoadGameplayFile(prices ? L"prices.json" : L"kill-rewards.json", input, result, size, [&](const auto& text)
    {
        return prices ? ReadPrices(text, names, values, count, result, size, true, builtin_count) :
            ReadKillRewards(text, names, values, count, result, size, true, builtin_count, modded_enemy_titles);
    });
}

static const struct { uint64_t resource; const char* name; } kConfigEnemies[] = {
#include "smr_enemies.inc"
};

bool KnownKillReward(const std::string& name)
{
    if (QualifiedModContent(name)) return true;
    for (const auto& enemy : kConfigEnemies)
        if (name == enemy.name) return true;
    return false;
}

bool ValidatePriceConfig(const char* name, const std::wstring& path, char* result, size_t size, bool validateOverrides)
{
    if (!strcmp(name, "prices.json"))
    {
        const char* names[PRICE_COUNT];
        unsigned values[PRICE_COUNT];
        for (size_t i = 0; i < PRICE_COUNT; ++i) names[i] = kLoadoutPrices[i].name;
        return ReadConfigPath(path, result, size, [&](const auto& text)
            { return ReadPrices(text, names, values, PRICE_COUNT, result, size, validateOverrides); }) != 0;
    }
    std::vector<const char*> names;
    for (const auto& enemy : kConfigEnemies) names.push_back(enemy.name);
    std::vector<unsigned> values(names.size());
    return ReadConfigPath(path, result, size, [&](const auto& text)
        { return ReadKillRewards(text, names.data(), values.data(), names.size(), result, size, validateOverrides); }) != 0;
}
