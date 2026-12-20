#include "json.cpp"
#include "../src/config/prices.cpp"
#include "../src/config/upgrade_config.cpp"
#include "../src/access/access_items.h"
#include <algorithm>

#define CHECK(test) do { if (!(test)) { printf("FAIL line %d: %s\n", __LINE__, #test); exit(1); } } while (0)

static int ReadExchangeRates(const std::wstring& path, unsigned* points, char* result, size_t size)
{
    return ReadConfigPath(path, result, size, [&](const auto& text) { return ReadExchangeRates(text, points, result, size); });
}

static int ReadUpgradeConfig(const std::wstring& path, SmrUpgradeTuning* tuning, char* result, size_t size)
{
    return ReadConfigPath(path, result, size, [&](const auto& text) { return ReadUpgradeConfig(text, tuning, result, size); });
}

static int ReadHelldiverConfig(const std::wstring& path, SmrHelldiverTuning* tuning, char* result, size_t size)
{
    return ReadConfigPath(path, result, size, [&](const auto& text) { return ReadHelldiverConfig(text, tuning, result, size); });
}

static int ReadKillRewards(const std::wstring& path, const char* const* names, unsigned* values,
    size_t count, char* result, size_t size)
{
    return ReadConfigPath(path, result, size, [&](const auto& text) { return ReadKillRewards(text, names, values, count, result, size); });
}

static int ReadPrices(const std::wstring& path, const char* const* names, unsigned* values,
    size_t count, char* result, size_t size)
{
    return ReadConfigPath(path, result, size, [&](const auto& text) { return ReadPrices(text, names, values, count, result, size); });
}

static void TestExchangeRates(const std::wstring& shippedPath, const std::wstring& path)
{
    using namespace hfjson;
    char result[256] = {};
    unsigned points[CURRENCY_COUNT] = {};
    CHECK(ReadExchangeRates(shippedPath, points, result, sizeof result));
    const unsigned defaults[] = {1, 50, 100, 200, 750};
    CHECK(!memcmp(points, defaults, sizeof points));

    Value valid;
    std::string why;
    CHECK(Parse(R"({"rare_samples":90,"forge_credits":4294967295,"super_samples":200,"common_samples":60,"requisition":2})",
        &valid, &why));
    CHECK(WriteAtomically(path, Write(valid)) && ReadExchangeRates(path, points, result, sizeof result));
    const unsigned custom[] = {2, 60, 90, 200, UINT32_MAX};
    CHECK(!memcmp(points, custom, sizeof points));
    for (const char* invalid : {"0", "-1", "2.5", "1e2", "\"10\"", "4294967296"})
    {
        Value document = valid, value;
        CHECK(Parse(invalid, &value, &why));
        document.At("common_samples") = Value::MakeNumber(25, true);
        document.At("forge_credits") = value;
        CHECK(WriteAtomically(path, Write(document)));
        CHECK(!ReadExchangeRates(path, points, result, sizeof result) && strstr(result, "forge_credits"));
        CHECK(!memcmp(points, custom, sizeof points));
    }
    valid.Erase("rare_samples");
    for (const char* replacement : {"", "forge_credits", "typo"})
    {
        Value document = valid;
        if (*replacement) document.members.emplace_back(replacement, Value::MakeNumber(1, true));
        CHECK(WriteAtomically(path, Write(document)));
        CHECK(!ReadExchangeRates(path, points, result, sizeof result) && result[0]);
    }
    CHECK(DeleteFileW(path.c_str()));
    CHECK(!ReadExchangeRates(path, points, result, sizeof result) && result[0]);
    CHECK(!memcmp(points, custom, sizeof points));
    puts("PASS exchange rates: shipped defaults, custom points, and no partial updates for invalid files.");
}

static void TestUpgradeConfig(const std::wstring& shippedPath, const std::wstring& tempPath)
{
    using namespace hfjson;
    char result[256] = {};
    SmrUpgradeTuning tuning[SMR_UPGRADE_COUNT] = {};
    CHECK(ReadUpgradeConfig(shippedPath, tuning, result, sizeof result));
    const unsigned shippedPrice[CURRENCY_COUNT] = {2000, 15, 10, 5, 50};
    for (int upgrade = SMR_UPGRADE_ORBITAL; upgrade < SMR_UPGRADE_COUNT; ++upgrade)
        CHECK(!memcmp(tuning[upgrade].price, shippedPrice, sizeof shippedPrice));
    CHECK(tuning[SMR_UPGRADE_ORBITAL].cooldown_percent == -66);
    CHECK(tuning[SMR_UPGRADE_EAGLE].rearm_seconds == 30 && tuning[SMR_UPGRADE_EAGLE].call_in_extra_seconds == 2 &&
        tuning[SMR_UPGRADE_EAGLE].cooldown_seconds == 20);
    CHECK(tuning[SMR_UPGRADE_DEFENSIVE].cooldown_percent == -66 && tuning[SMR_UPGRADE_SUPPORT].cooldown_percent == -66);
    CHECK(tuning[SMR_UPGRADE_DEFENSIVE].other_cooldown_percent == 50 && tuning[SMR_UPGRADE_SUPPORT].other_cooldown_percent == 50);
    CHECK(tuning[SMR_UPGRADE_EXTRA_SLOT].other_cooldown_percent == 10);
    std::string text, why;
    Value valid;
    CHECK(ReadFile(shippedPath, &text) && Parse(text, &valid, &why));
    valid.At("orbital").At("cooldown_percent") = Value::MakeNumber(-72.5, false);
    valid.At("eagle").At("requisition") = Value::MakeNumber(1375, true);
    valid.At("eagle").At("forge_credits") = Value::MakeNumber(7, true);
    valid.At("eagle").At("common_samples") = Value::MakeNumber(0, true);
    valid.At("eagle").At("super_samples") = Value::MakeNumber(3, true);
    valid.At("support").At("cooldown_percent") = Value::MakeNumber(-62.5, false);
    valid.At("support").At("requisition") = Value::MakeNumber(0, true);
    CHECK(WriteAtomically(tempPath, Write(valid)));
    CHECK(ReadUpgradeConfig(tempPath, tuning, result, sizeof result));
    const unsigned eaglePrice[CURRENCY_COUNT] = {1375, 0, 10, 3, 7};
    CHECK(tuning[SMR_UPGRADE_ORBITAL].cooldown_percent == -72.5 &&
        !memcmp(tuning[SMR_UPGRADE_EAGLE].price, eaglePrice, sizeof eaglePrice));
    CHECK(tuning[SMR_UPGRADE_SUPPORT].cooldown_percent == -62.5 && tuning[SMR_UPGRADE_DEFENSIVE].cooldown_percent == -66);
    CHECK(tuning[SMR_UPGRADE_SUPPORT].price[REQUISITION_SLIPS] == 0);
    const struct { const char* field; const char* value; } badPrices[] = {
        {"requisition", "-1"}, {"requisition", "1.5"}, {"requisition", "\"2000\""}, {"requisition", "4294967296"},
        {"forge_credits", "0"}, {"forge_credits", "-1"}, {"forge_credits", "1.5"}, {"forge_credits", "1e3"},
        {"forge_credits", "\"10\""}, {"forge_credits", "4294967296"}, {"forge_credits", "1e999"},
        {"common_samples", "-1"}, {"rare_samples", "2.5"}, {"super_samples", "\"1\""}, {"super_samples", "4294967296"},
    };
    for (const auto& bad : badPrices)
    {
        Value document = valid, value;
        CHECK(Parse(bad.value, &value, &why));
        document.At("support").At(bad.field) = value;
        CHECK(WriteAtomically(tempPath, Write(document)));
        CHECK(!ReadUpgradeConfig(tempPath, tuning, result, sizeof result) && result[0]);
        CHECK(tuning[SMR_UPGRADE_ORBITAL].cooldown_percent == -72.5 && tuning[SMR_UPGRADE_EAGLE].price[FORGE_CREDITS] == 7);
    }
    for (int i = 0; i < 12; ++i)
    {
        Value document = valid;
        if (i == 0) document.Erase("eagle");
        if (i == 1) document.At("support").Erase("cooldown_percent");
        if (i == 2) document.At("eagle").At("typo") = Value::MakeNumber(10, true);
        if (i == 3) document.At("eagle").members.emplace_back("forge_credits", Value::MakeNumber(10, true));
        if (i == 4) document.At("defensive").At("cooldown_percent") = Value::MakeNumber(-101, true);
        if (i == 5) document.At("defensive").At("uses") = Value::MakeNumber(10, true);
        if (i == 6) document.At("support").At("uses") = Value::MakeNumber(5, true);
        if (i == 7) document.At("defensive").At("cooldown_seconds") = Value::MakeNumber(30, true);
        if (i == 8) document.At("support").At("cooldown_seconds") = Value::MakeNumber(60, true);
        if (i == 9) document.At("extra_slot").Erase("forge_credits");
        if (i == 10) document.At("extra_slot").At("cooldown_percent") = Value::MakeNumber(-30, true);
        if (i == 11) document.At("orbital").Erase("rare_samples");
        CHECK(WriteAtomically(tempPath, Write(document)));
        CHECK(!ReadUpgradeConfig(tempPath, tuning, result, sizeof result) && result[0]);
        CHECK(tuning[SMR_UPGRADE_SUPPORT].cooldown_percent == -62.5 && tuning[SMR_UPGRADE_DEFENSIVE].cooldown_percent == -66);
    }
    valid.At("eagle").Erase("requisition");
    valid.Erase("extra_slot");
    CHECK(WriteAtomically(tempPath, Write(valid)));
    CHECK(ReadUpgradeConfig(tempPath, tuning, result, sizeof result) && strstr(result, "2000 Req"));
    CHECK(tuning[SMR_UPGRADE_EAGLE].price[REQUISITION_SLIPS] == 2000 &&
        tuning[SMR_UPGRADE_SUPPORT].price[REQUISITION_SLIPS] == 0);
    CHECK(tuning[SMR_UPGRADE_EXTRA_SLOT].price[FORGE_CREDITS] == 0 && tuning[SMR_UPGRADE_SUPPORT].cooldown_percent == -62.5);
    CHECK(DeleteFileW(tempPath.c_str()));
    CHECK(!ReadUpgradeConfig(tempPath, tuning, result, sizeof result) && result[0]);
    puts("PASS destroyer config: shipped defaults, custom values, strict validation, and atomic failure.");
}

static void TestHelldiverConfig(const std::wstring& shippedPath, const std::wstring& tempPath)
{
    using namespace hfjson;
    char result[256] = {};
    SmrHelldiverTuning tuning[SMR_PERK_COUNT] = {};
    const int loaded = ReadHelldiverConfig(shippedPath, tuning, result, sizeof result);
    if (!loaded) printf("Helldiver configuration rejected: %s\n", result);
    CHECK(loaded);
    CHECK(tuning[SMR_PERK_PRIMARY_TRADEOFF].price[COMMON_SAMPLES] == 15 && tuning[SMR_PERK_GRENADE_KIT].price[COMMON_SAMPLES] == 15 &&
        tuning[SMR_PERK_ARMORED].price[RARE_SAMPLES] == 10 && tuning[SMR_PERK_FIELD_MEDIC].price[SUPER_SAMPLES] == 5 &&
        !tuning[SMR_PERK_ARMORED].price[COMMON_SAMPLES] && !tuning[SMR_PERK_NONE].price[COMMON_SAMPLES]);
    CHECK(tuning[SMR_PERK_PRIMARY_TRADEOFF].primary_ammo_percent == -50 &&
        tuning[SMR_PERK_PRIMARY_TRADEOFF].secondary_ammo_percent == 66);
    CHECK(tuning[SMR_PERK_SECONDARY_TRADEOFF].primary_ammo_percent == 50 &&
        tuning[SMR_PERK_SECONDARY_TRADEOFF].secondary_ammo_percent == -66);
    CHECK(tuning[SMR_PERK_GRENADE_KIT].throwables_percent == 66 && tuning[SMR_PERK_GRENADE_KIT].primary_ammo_percent == -33 &&
        tuning[SMR_PERK_GRENADE_KIT].secondary_ammo_percent == -33);
    CHECK(tuning[SMR_PERK_GRENADE_KIT].armor_percent == 0 && tuning[SMR_PERK_ARMORED].armor_percent == 15 &&
        tuning[SMR_PERK_ARMORED].sprint_percent == -5 && tuning[SMR_PERK_ARMORED].stamina_percent == -5);
    CHECK(tuning[SMR_PERK_SPRINTER].sprint_percent == 15 && tuning[SMR_PERK_SPRINTER].stamina_percent == -5 &&
        tuning[SMR_PERK_ENDURANCE].stamina_percent == 15 && tuning[SMR_PERK_ENDURANCE].sprint_percent == -5);
    CHECK(tuning[SMR_PERK_AUTO_STIM].health_percent == 20 && tuning[SMR_PERK_AUTO_STIM].cooldown_seconds == 30 &&
        tuning[SMR_PERK_AUTO_STIM].armor_percent == -5);
    CHECK(tuning[SMR_PERK_FIELD_MEDIC].movement_percent == -5 &&
        tuning[SMR_PERK_FIELD_MEDIC].armor_percent == -5 && tuning[SMR_PERK_FIELD_MEDIC].heal_per_second == 2.5);
    CHECK(tuning[SMR_PERK_HELLNAUT].armor_percent == 33 && tuning[SMR_PERK_HELLNAUT].has_armor_level &&
        tuning[SMR_PERK_HELLNAUT].armor_level == 3 && tuning[SMR_PERK_HELLNAUT].movement_percent == -5 &&
        tuning[SMR_PERK_HELLNAUT].sprint_percent == -5 && tuning[SMR_PERK_HELLNAUT].stamina_percent == -5);
    std::string text, why;
    Value valid;
    CHECK(ReadFile(shippedPath, &text) && Parse(text, &valid, &why));
    valid.At("elite").At("requisition") = Value::MakeNumber(1500, true);
    valid.At("super").At("auto_stim").At("health_percent") = Value::MakeNumber(12.5, false);
    valid.At("super").At("hellnaut").At("armor_level") = Value::MakeNumber(2, true);
    CHECK(WriteAtomically(tempPath, Write(valid)));
    CHECK(ReadHelldiverConfig(tempPath, tuning, result, sizeof result));
    CHECK(tuning[SMR_PERK_SPRINTER].price[REQUISITION_SLIPS] == 1500 && tuning[SMR_PERK_SPRINTER].price[RARE_SAMPLES] == 10 &&
        tuning[SMR_PERK_AUTO_STIM].health_percent == 12.5 &&
        tuning[SMR_PERK_HELLNAUT].has_armor_level && tuning[SMR_PERK_HELLNAUT].armor_level == 2);
    {
        Value document = valid;
        document.At("super").At("auto_stim").At("armor_percent") = Value::MakeNumber(-15.5, false);
        document.At("super").At("field_medic").At("armor_percent") = Value::MakeNumber(0, true);
        document.At("super").At("field_medic").At("heal_per_second") = Value::MakeNumber(2.5, false);
        CHECK(WriteAtomically(tempPath, Write(document)));
        CHECK(ReadHelldiverConfig(tempPath, tuning, result, sizeof result) && !result[0]);
        CHECK(tuning[SMR_PERK_AUTO_STIM].armor_percent == -15.5 && tuning[SMR_PERK_FIELD_MEDIC].armor_percent == 0);
        CHECK(tuning[SMR_PERK_FIELD_MEDIC].heal_per_second == 2.5);
    }
    for (const char* perk : {"auto_stim", "field_medic"})
    {
        Value document = valid;
        document.At("super").At(perk).Erase("armor_percent");
        CHECK(WriteAtomically(tempPath, Write(document)));
        CHECK(ReadHelldiverConfig(tempPath, tuning, result, sizeof result) && strstr(result, "-10%"));
        /* Only the erased perk falls back; the other keeps its shipped armor value. */
        CHECK(tuning[strcmp(perk, "auto_stim") ? SMR_PERK_FIELD_MEDIC : SMR_PERK_AUTO_STIM].armor_percent == -10);
    }
    {
        Value document = valid;
        document.At("super").At("field_medic").Erase("heal_per_second");
        CHECK(WriteAtomically(tempPath, Write(document)));
        CHECK(ReadHelldiverConfig(tempPath, tuning, result, sizeof result) && strstr(result, "heal_per_second"));
        CHECK(tuning[SMR_PERK_FIELD_MEDIC].heal_per_second == 1);
    }
    for (int i = 0; i < 24; ++i)
    {
        Value document = valid;
        if (i == 0) document.Erase("super");
        if (i == 1) document.At("plus").Erase("grenade_kit");
        if (i == 2) document.At("elite").At("armored").Erase("armor_percent");
        if (i == 3) document.At("elite").At("armored").At("armor_level") = Value::MakeNumber(2, true);
        if (i == 4) document.At("plus").At("armored") = document.At("elite").At("armored");
        if (i == 5) document.At("plus").Erase("common_samples");
        if (i == 6) document.At("super").At("super_samples") = Value::MakeNumber(1.5, false);
        if (i == 7) document.At("super").At("auto_stim").At("health_percent") = Value::MakeNumber(100, true);
        if (i == 8) document.At("elite").At("sprinter").At("sprint_percent") = Value::MakeNumber(-95, true);
        if (i == 9) document.At("typo") = document.At("plus");
        if (i == 10) document.At("elite").members.emplace_back("rare_samples", Value::MakeNumber(1, true));
        if (i == 11) document.At("super").At("field_medic") = Value::MakeNumber(2, true);
        if (i == 12) document.At("plus").At("primary_tradeoff").Erase("primary_ammo_percent");
        if (i == 13) document.At("plus").At("secondary_tradeoff").Erase("secondary_ammo_percent");
        if (i == 14) document.At("elite").At("armored").At("damage_taken_percent") = Value::MakeNumber(-20, true);
        if (i == 15) document.At("super").At("auto_stim").At("stim_heal_percent") = Value::MakeNumber(-33, true);
        if (i == 16) document.At("super").At("auto_stim").At("armor_percent") = Value::MakeNumber(-91, true);
        if (i == 17) document.At("super").At("field_medic").At("armor_percent") = Value::MakeNumber(-91, true);
        if (i == 18) document.At("super").At("field_medic").At("injury_seconds") = Value::MakeNumber(0.5, false);
        if (i == 19) document.At("super").At("field_medic").At("heal_per_second") = Value::MakeNumber(-1, true);
        if (i == 20) document.At("super").At("hellnaut").At("armor_level") = Value::MakeNumber(2.5, false);
        if (i == 21) document.At("super").At("hellnaut").At("armor_level") = Value::MakeNumber(11, true);
        if (i == 22) document.At("super").At("hellnaut").At("armor_level") = Value::MakeNumber(-1, true);
        if (i == 23) document.At("super").At("hellnaut").Erase("armor_level");
        CHECK(WriteAtomically(tempPath, Write(document)));
        CHECK(!ReadHelldiverConfig(tempPath, tuning, result, sizeof result) && result[0]);
        CHECK(tuning[SMR_PERK_AUTO_STIM].health_percent == 12.5 && tuning[SMR_PERK_SPRINTER].price[REQUISITION_SLIPS] == 1500);
    }
    CHECK(DeleteFileW(tempPath.c_str()));
    CHECK(!ReadHelldiverConfig(tempPath, tuning, result, sizeof result) && result[0]);
    puts("PASS helldiver config: shipped tiers and perks, custom values, strict validation, and atomic failure.");
}

static const struct { uint64_t resource; const char* name; } kEnemies[] = {
#include "smr_enemies.inc"
};
static constexpr size_t kEnemyCount = sizeof kEnemies / sizeof kEnemies[0];

static void TestKillRewards(const std::wstring& shippedPath, const std::wstring& tempPath)
{
    using namespace hfjson;
    const char* names[kEnemyCount];
    for (size_t i = 0; i < kEnemyCount; ++i) names[i] = kEnemies[i].name;
    std::vector<unsigned> values(kEnemyCount, 7);
    char result[256] = {};
    CHECK(ReadKillRewards(shippedPath, names, values.data(), kEnemyCount, result, sizeof result));
    Value shipped;
    std::string text, why;
    CHECK(ReadFile(shippedPath, &text) && Parse(text, &shipped, &why) && !shipped.members.empty());
    size_t listed = 0;
    for (size_t i = 0; i < kEnemyCount; ++i)
    {
        CHECK(!strstr(names[i], "SEAF"));
        const Value* value = shipped.Find(names[i]);
        listed += value != nullptr;
        CHECK(values[i] == (value ? shipped.GetNumber(names[i]) : SMR_KILL_DEFAULT_VALUE));
    }
    CHECK(listed + 1 == shipped.members.size() && shipped.GetNumber("default") == 1);

    Value valid;
    valid.kind = Value::Object;
    valid.At(names[0]) = Value::MakeNumber(0, true);
    valid.At(names[1]) = Value::MakeNumber(SMR_KILL_MAX_VALUE, true);
    CHECK(WriteAtomically(tempPath, Write(valid)));
    CHECK(ReadKillRewards(tempPath, names, values.data(), kEnemyCount, result, sizeof result));
    CHECK(values[0] == 0 && values[1] == SMR_KILL_MAX_VALUE && values[2] == SMR_KILL_DEFAULT_VALUE);
    for (int test = 0; test < 10; ++test)
    {
        Value document = valid, value;
        const char* invalid[] = {"-1", "1.5", "1e3", "\"5\"", "true", "1000001", "99999999999"};
        if (test < 7)
        {
            CHECK(Parse(invalid[test], &value, &why));
            document.At(names[2]) = value;
        }
        if (test == 7) document.At("Unknown enemy") = Value::MakeNumber(5, true);
        if (test == 8) document.members.emplace_back(names[0], Value::MakeNumber(5, true));
        if (test == 9) document.kind = Value::Array;
        CHECK(WriteAtomically(tempPath, Write(document)));
        CHECK(!ReadKillRewards(tempPath, names, values.data(), kEnemyCount, result, sizeof result) && result[0]);
        CHECK(values[0] == 0 && values[1] == SMR_KILL_MAX_VALUE && values[2] == SMR_KILL_DEFAULT_VALUE);
    }

    for (unsigned fallback : {static_cast<unsigned>(SMR_KILL_MAX_VALUE), 0u})
    {
        valid.At("default") = Value::MakeNumber(fallback, true);
        CHECK(WriteAtomically(tempPath, Write(valid)));
        CHECK(ReadKillRewards(tempPath, names, values.data(), kEnemyCount, result, sizeof result));
        CHECK(values[0] == 0 && values[1] == SMR_KILL_MAX_VALUE && values[2] == fallback);
    }
    for (const char* invalid : {R"({"default":-1})", R"({"default":"5"})", R"({"default":1000001})",
            R"({"default":2,"default":3})"})
    {
        CHECK(WriteAtomically(tempPath, invalid));
        CHECK(!ReadKillRewards(tempPath, names, values.data(), kEnemyCount, result, sizeof result) && strstr(result, "default"));
        CHECK(values[0] == 0 && values[1] == SMR_KILL_MAX_VALUE && values[2] == 0);
    }
    puts("PASS kill rewards config: legacy and custom fallbacks, per-enemy rewards, and strict validation.");
}

static void TestMissionRewards()
{
    hfjson::Value defaults;
    std::string error;
    char result[256] = {};
    unsigned rate = 0;
    const auto load = [&](const std::string& text) {
        const SmrConfigInput input = {text.c_str(), nullptr};
        return SmrLoadMissionRewards(&rate, result, sizeof result, &input);
    };
    CHECK(ReadDefaultConfig("mission-rewards.json", defaults, error));
    CHECK(load(hfjson::Write(defaults)) && rate == 100);
    for (unsigned value : {0u, 250u, static_cast<unsigned>(SMR_TIME_REWARD_MAX_RATE)})
    {
        const auto text = std::string(R"({"requisition_per_minute_remaining":)") + std::to_string(value) + "}";
        CHECK(load(text) && rate == value && ValidateGameplayText("mission-rewards.json", text, result, sizeof result));
    }
    for (const char* invalid : {
            R"({"requisition_per_minute_remaining":-1})", R"({"requisition_per_minute_remaining":1.5})",
            R"({"requisition_per_minute_remaining":1e2})", R"({"requisition_per_minute_remaining":"100"})",
            R"({"requisition_per_minute_remaining":1000001})", R"({"requisition_per_minute_remaining":null})",
            R"({"requisition_per_minute_remaining":1,"requisition_per_minute_remaining":2})",
            R"({"requisition_per_minute_remaining":100,"extra":1})", R"({"other":100})", "{}", "[]", "broken"})
    {
        CHECK(!load(invalid) && result[0] && rate == SMR_TIME_REWARD_MAX_RATE);
        CHECK(!ValidateGameplayText("mission-rewards.json", invalid, result, sizeof result));
    }
    puts("PASS mission rewards config: embedded default, custom rates, disabling and strict validation.");
}

static void TestEquipmentConfig(const std::wstring& shippedPath)
{
    using namespace hfjson;
    char result[256];
    SmrEquipmentCatalogue* catalogue = nullptr;
    const auto load = [&](const std::string& text) {
        const SmrConfigInput input = {text.c_str(), nullptr};
        return SmrLoadEquipmentConfig(&catalogue, result, sizeof result, &input);
    };
    Value valid, application;
    std::string text, why;
    CHECK(ReadFile(shippedPath, &text) && Parse(text, &valid, &why) && load(text));
    size_t count = 0;
    const auto* groups = SmrEquipmentGroups(catalogue, &count);
    CHECK(count == 3 && groups[0].item == HF_ITEM_R36_ERUPTOR && groups[1].item == HF_ITEM_R4_HYENA &&
        groups[2].item == HF_ITEM_SG8S_SLUGGER);
    CHECK(groups[0].choices[0].edits[0].value == 750 && groups[1].choices[1].edits[0].value == 450);
    const auto* bolt = groups[2].choices[0].edits;
    CHECK(bolt[0].projectile && bolt[1].projectile && bolt[0].value == HF_PROJECTILE_P40K_BOLT_PISTOL &&
        bolt[0].package == UINT64_C(0x9514615D563612F1) && bolt[1].package == bolt[0].package &&
        bolt[3].value == -20 && bolt[4].value == -20);
    CHECK(Parse(R"({"id":"elite","options":[{"id":"test","name":"Test","description":"Custom description.",
        "edits":[{"field":"weapon.heat_bleed_speed","operation":"percent","value":12.5}]}]})", &application, &why));
    valid.At("tier_prices").At("elite").At("rare_samples") = Value::MakeNumber(7, true);
    auto& weapons = valid.At("weapons").items;
    weapons[2].At("tiers").items.push_back(application);
    weapons.erase(weapons.begin()); // The Eruptor and its upgrades are no longer in the catalogue.
    CHECK(load(Write(valid)));
    groups = SmrEquipmentGroups(catalogue, &count);
    CHECK(count == 3 && groups[0].item == HF_ITEM_R4_HYENA && !strcmp(groups[1].tier, "Elite"));
    const auto& choice = groups[1].choices[0];
    CHECK(!strcmp(choice.description, "Custom description.") && choice.price[RARE_SAMPLES] == 7 &&
        choice.edits[0].target == HF_ENTITY_SG8S_SLUGGER &&
        choice.edits[0].op == SMR_EQUIPMENT_PERCENT && choice.edits[0].value == 12.5);
    auto& elite = weapons[1].At("tiers").items[1];
    elite.At("price").At("rare_samples") = Value::MakeNumber(4, true);
    CHECK(load(Write(valid)));
    groups = SmrEquipmentGroups(catalogue, &count);
    CHECK(groups[1].choices[0].price[RARE_SAMPLES] == 4);
    elite.At("options").items[0].At("sample_cost") = Value::MakeNumber(2, true);
    CHECK(load(Write(valid)));
    groups = SmrEquipmentGroups(catalogue, &count);
    const unsigned* finalPrice = groups[1].choices[0].price;
    for (size_t i = 0; i < CURRENCY_COUNT; ++i) CHECK(finalPrice[i] == (i == RARE_SAMPLES ? 2u : 0u));
    auto invalidTierPrice = valid;
    invalidTierPrice.At("tier_prices").At("elite").At("requisition") = Value::MakeNumber(250, true);
    CHECK(!load(Write(invalidTierPrice)) && strstr(result, "rare_samples"));
    auto invalidWeaponPrice = valid;
    invalidWeaponPrice.At("weapons").items[1].At("tiers").items[1].At("price").At("common_samples") =
        Value::MakeNumber(6, true);
    CHECK(!load(Write(invalidWeaponPrice)) && strstr(result, "Slugger.elite") && strstr(result, "rare_samples"));
    const auto* before = catalogue;
    for (int i = 0; i < 9; ++i)
    {
        auto invalid = valid;
        auto& applications = invalid.At("weapons").items[1].At("tiers").items;
        auto& options = applications[1].At("options").items;
        auto& edit = options[0].At("edits").items[0];
        if (i == 0) edit.At("field") = Value::MakeString("unknown");
        if (i == 1) edit.At("value") = Value::MakeNumber(-101, true);
        if (i == 2) applications[0].At("options").items[0].At("edits").items[0].At("value") = Value::MakeNumber(UINT32_MAX, true);
        if (i == 3) invalid.At("fields") = Value{};
        if (i == 4) invalid.At("weapons").items[1].At("targets").Erase("entity");
        if (i == 5) options[0].At("sample_cost") = Value::MakeNumber(1.5, false);
        if (i == 6) applications[1].At("id") = Value::MakeString("custom");
        if (i == 7) invalid.At("tier_prices").Erase("plus");
        if (i == 8) applications[0].At("options").items[0].At("edits").items[0].At("operation") = Value::MakeString("percent");
        CHECK(!load(Write(invalid)) && result[0] && catalogue == before);
    }
    auto repeated = valid;
    auto& repeatedEdits = repeated.At("weapons").items[1].At("tiers").items[1].At("options").items[0].At("edits").items;
    const auto sameEdit = repeatedEdits[0];
    repeatedEdits.push_back(sameEdit);
    CHECK(!load(Write(repeated)) && strstr(result, "repeated target field") && catalogue == before);
    auto aliases = valid;
    auto& aliasedWeapon = aliases.At("weapons").items[1];
    const auto damageTarget = *aliasedWeapon.At("targets").Find("damage");
    aliasedWeapon.At("targets").At("impact") = damageTarget;
    auto& aliasedEdits = aliasedWeapon.At("tiers").items[0].At("options").items[1].At("edits").items;
    auto alias = aliasedEdits[0];
    alias.At("field") = Value::MakeString("explosion.damage.durable_damage");
    aliasedEdits.push_back(alias);
    CHECK(!load(Write(aliases)) && strstr(result, "repeated target field") && catalogue == before);
    valid.At("weapons").items.clear();
    CHECK(load(Write(valid)) && !SmrEquipmentGroups(catalogue, &count) && count == 0);
    Value grenade;
    CHECK(Parse(R"({"primary":3191303848,"name":"G-12 High Explosive",
        "targets":{"entity":"0x6B11FC757618C57E"},"tiers":[{"id":"plus","options":[
        {"id":"capacity","name":"Capacity","description":"Carry more.","edits":[
        {"field":"explosion.outer_radius","operation":"set","value":8}]}]}]})", &grenade, &why));
    valid.At("weapons").items.push_back(grenade);
    CHECK(!load(Write(valid)) && strstr(result, "do not support throwables"));
    auto& weapon = valid.At("weapons").items[0];
    weapon.At("primary") = Value::MakeNumber(HF_ITEM_P2_PEACEMAKER, true);
    weapon.At("tiers").items[0].At("options").items[0].At("edits").items[0].At("field") =
        Value::MakeString("throwable.max_count");
    CHECK(!load(Write(valid)) && strstr(result, "unknown or invalid field mapping: throwable.max_count"));
    puts("PASS equipment config: fixed tiers and fields, adjustable prices, descriptions, projectiles and atomic rejection.");
}

int main(int argc, char** argv)
{
    using namespace hfjson;
    const bool missionOnly = argc == 2 && !strcmp(argv[1], "--mission-rewards");
    const bool pricesOnly = argc == 3 && !strcmp(argv[1], "--prices");
    const bool equipmentOnly = argc == 3 && !strcmp(argv[1], "--equipment");
    const bool exchangeOnly = argc == 3 && !strcmp(argv[1], "--exchange");
    CHECK(argc == 7 || missionOnly || pricesOnly || equipmentOnly || exchangeOnly);
    if (missionOnly)
    {
        TestMissionRewards();
        return 0;
    }
    if (equipmentOnly)
    {
        TestEquipmentConfig(Wide(argv[2]));
        return 0;
    }
    wchar_t temp[MAX_PATH], file[MAX_PATH];
    CHECK(GetTempPathW(MAX_PATH, temp) && GetTempFileNameW(temp, L"smr", 0, file));
    const std::wstring path = file;
    if (exchangeOnly || argc == 7)
    {
        TestExchangeRates(Wide(argv[exchangeOnly ? 2 : 6]), path);
        if (exchangeOnly) return 0;
    }
    if (!pricesOnly) TestMissionRewards();
    if (!pricesOnly) TestEquipmentConfig(Wide(argv[5]));
    const char* names[PRICE_COUNT];
    unsigned prices[PRICE_COUNT] = {};
    for (size_t i = 0; i < PRICE_COUNT; ++i)
    {
        CHECK(kLoadoutPrices[i].name);
        names[i] = kLoadoutPrices[i].name;
    }
    char result[256] = {};
    const std::wstring pricePath = Wide(argv[pricesOnly ? 2 : 1]);
    CHECK(ReadPrices(pricePath, names, prices, PRICE_COUNT, result, sizeof result));
    Value shipped;
    std::string shippedText, shippedError;
    CHECK(ReadFile(pricePath, &shippedText) && Parse(shippedText, &shipped, &shippedError));
    for (size_t i = 0; i < PRICE_COUNT; ++i) CHECK(prices[i] == shipped.GetNumber(names[i]));

    Value valid;
    valid.kind = Value::Object;
    for (size_t i = 0; i < PRICE_COUNT; ++i) valid.At(names[i]) = Value::MakeNumber(1375 + i, true);
    std::reverse(valid.members.begin(), valid.members.end());
    CHECK(WriteAtomically(path, Write(valid)));
    CHECK(ReadPrices(path, names, prices, PRICE_COUNT, result, sizeof result));
    for (size_t i = 0; i < PRICE_COUNT; ++i) CHECK(prices[i] == 1375 + i);
    valid.At(names[0]) = Value::MakeNumber(0, true);
    CHECK(WriteAtomically(path, Write(valid)));
    CHECK(ReadPrices(path, names, prices, PRICE_COUNT, result, sizeof result));
    CHECK(prices[0] == 0);
    Value duplicateZero = valid;
    duplicateZero.members.emplace_back(names[0], Value::MakeNumber(500, true));
    CHECK(WriteAtomically(path, Write(duplicateZero)));
    CHECK(!ReadPrices(path, names, prices, PRICE_COUNT, result, sizeof result));
    CHECK(strstr(result, "Duplicate item:") && prices[0] == 0);
    valid.At(names[0]) = Value::MakeNumber(1375, true);
    CHECK(WriteAtomically(path, Write(valid)));
    CHECK(ReadPrices(path, names, prices, PRICE_COUNT, result, sizeof result));
    const unsigned maximum = std::numeric_limits<unsigned>::max() / PRICE_COUNT;
    for (const char* invalid : {"-1", "1.5", "1e3", "\"500\"", "true", "null", "4294967296",
            "999999999999999999999999999999"})
    {
        Value document = valid, value;
        std::string why;
        CHECK(Parse(invalid, &value, &why));
        document.At(names[0]) = value;
        CHECK(WriteAtomically(path, Write(document)));
        CHECK(!ReadPrices(path, names, prices, PRICE_COUNT, result, sizeof result) && result[0]);
        for (size_t i = 0; i < PRICE_COUNT; ++i) CHECK(prices[i] == 1375 + i);
    }
    for (int test = 0; test < 6; ++test)
    {
        Value document = valid;
        if (test == 0) document.Erase(names[0]);
        if (test == 1) document.At("Unknown item") = Value::MakeNumber(500, true);
        if (test == 2) document.members.emplace_back(names[0], Value::MakeNumber(500, true));
        if (test == 3) document.At(names[0]) = Value::MakeNumber(maximum + 1, true);
        if (test == 4) document.kind = Value::Array;
        CHECK(WriteAtomically(path, test == 5 ? "broken json" : Write(document)));
        CHECK(!ReadPrices(path, names, prices, PRICE_COUNT, result, sizeof result) && result[0]);
        for (size_t i = 0; i < PRICE_COUNT; ++i) CHECK(prices[i] == 1375 + i);
    }
    for (size_t i = 0; i < PRICE_COUNT; ++i) valid.At(names[i]) = Value::MakeNumber(maximum, true);
    CHECK(WriteAtomically(path, Write(valid)));
    CHECK(ReadPrices(path, names, prices, PRICE_COUNT, result, sizeof result));
    unsigned long long total = 0;
    for (unsigned price : prices) total += price;
    CHECK(total <= std::numeric_limits<unsigned>::max());
    CHECK(DeleteFileW(path.c_str()));
    CHECK(!ReadPrices(path, names, prices, PRICE_COUNT, result, sizeof result) && result[0]);
    puts("PASS price list: shipped roster, custom and reordered prices, overflow limits, atomic validation, missing/invalid files and entries.");
    if (pricesOnly) return 0;
    TestUpgradeConfig(Wide(argv[2]), path);
    TestKillRewards(Wide(argv[4]), path);
    TestHelldiverConfig(Wide(argv[3]), path);
}
