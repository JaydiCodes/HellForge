#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <algorithm>
#include <cstdio>
#include <cstdarg>
#include <cstdlib>
#include <cstring>
#include <string>
#include "../src/shop/shop.h"
#include "../src/config/config_path.h"
#include "../src/gameplay/stratagem_catalog.h"
#include "../src/gameplay/stratagem_fields.h"
#include "json.h"

struct HfMod { const HfApi* api; };
static const char kOwner[] = "author.test-pack";
static const char kEnemy[] = "author.test-pack:brute";
static const char kWeapon[] = "author.test-pack:rifle";
static const char kStratagem[] = "author.test-pack:gunship";
static std::string kFolderPath;

static HfContent MakeContent(uint32_t kind, uint64_t id, const char* name, const char* title, uint64_t entity = 0)
{
    HfContent content = {};
    content.size = sizeof content;
    content.kind = kind;
    content.id = id;
    content.mod = kOwner;
    content.name = name;
    content.title = title;
    content.entity = entity;
    return content;
}

static HfContent kContent[] = {
    MakeContent(HF_KIND_ENTITY, UINT64_C(0x12345678), kEnemy, "author.test-pack:brute-title"),
    MakeContent(HF_KIND_ITEM, UINT64_C(0xF0000001), kWeapon, "Rail Rifle", UINT64_C(0x87654321)),
    MakeContent(HF_KIND_STRATAGEM, 150, kStratagem, "Pelican Gunship")
};

#define CHECK(test) do { if (!(test)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #test); exit(1); } } while (0)

static std::string logText;
static void Log(HfMod*, const char* format, ...)
{
    char line[512];
    va_list args;
    va_start(args, format);
    vsnprintf(line, sizeof line, format, args);
    va_end(args);
    logText += line;
    logText += '\n';
}
static const char* ModFolder(HfMod*) { return kFolderPath.c_str(); }
static int Mods(HfMod*, uint32_t index, HfModInfo* out)
{
    if (index) return 0;
    *out = {sizeof(HfModInfo), HF_MOD_CODE, kOwner, kFolderPath.c_str(), "", 1};
    return 1;
}
static int Content(HfMod*, uint32_t index, HfContent* out)
{
    if (index >= sizeof kContent / sizeof kContent[0]) return 0;
    *out = kContent[index];
    return 1;
}
static uint64_t Find(uint32_t kind, const char* name)
{
    for (const HfContent& entry : kContent)
        if (entry.kind == kind && !strcmp(entry.name, name)) return entry.id;
    return 0;
}

static std::wstring TestFolder()
{
    wchar_t path[32768];
    DWORD length = GetModuleFileNameW(nullptr, path, sizeof path / sizeof path[0]);
    CHECK(length && length < sizeof path / sizeof path[0]);
    std::wstring result(path, length);
    result.resize(result.find_last_of(L'\\'));
    result += L"\\";
    result += L"smr-mod-content-test-" + std::to_wstring(GetCurrentProcessId());
    CHECK(CreateDirectoryW(result.c_str(), nullptr));
    const int bytes = WideCharToMultiByte(CP_UTF8, 0, result.c_str(), -1, nullptr, 0, nullptr, nullptr);
    CHECK(bytes > 1);
    kFolderPath.resize(bytes);
    CHECK(WideCharToMultiByte(CP_UTF8, 0, result.c_str(), -1, &kFolderPath[0], bytes, nullptr, nullptr) == bytes);
    kFolderPath.resize(bytes - 1);
    return result;
}

static void WriteFile(const std::wstring& path, const char* text)
{
    CHECK(hfjson::WriteAtomically(path, text));
}

static void CheckSeeding(HfMod* mod, const std::wstring& legacy, const std::wstring& userData,
    const std::vector<std::wstring>& blueprints)
{
    const auto oldPrices = legacy + L"\\prices.json";
    WriteFile(oldPrices, "installation files must be ignored");
    SmrEnsureConfigFiles(mod);
    std::string actual, expected;
    for (const auto& source : blueprints)
    {
        const auto name = source.substr(source.find_last_of(L'\\') + 1);
        const auto path = userData + L"\\" + name;
        CHECK(hfjson::ReadFile(source, &expected) && hfjson::ReadFile(path, &actual) && actual == expected);
        if (name != L"prices.json")
            CHECK(GetFileAttributesW((legacy + L"\\" + name).c_str()) == INVALID_FILE_ATTRIBUTES);
    }
    CHECK(hfjson::ReadFile(oldPrices, &actual) && actual == "installation files must be ignored");
    const auto catalog = userData + L"\\modded-content.json";
    const auto rates = userData + L"\\exchange-rates.json";
    CHECK(DeleteFileW(catalog.c_str()));
    WriteFile(rates, "{\"requisition\":2}");
    SmrEnsureConfigFiles(mod);
    hfjson::Value merged;
    std::string why;
    CHECK(hfjson::ReadFile(rates, &actual) && hfjson::Parse(actual, &merged, &why));
    CHECK(merged.GetNumber("requisition") == 2 && merged.GetNumber("common_samples") == 50);
    CHECK(!SmrConfigAttention()[0] && logText.empty());

    const auto stratagems = userData + L"\\stratagem-upgrades.json";
    CHECK(hfjson::ReadFile(stratagems, &actual) && hfjson::Parse(actual, &merged, &why));
    auto& oldChaff = merged.At("super").At("effects").At("Orbital Gatling Barrage").At("chaff_targeting");
    oldChaff.Erase("cooldown_percent");
    oldChaff.At("search_radius") = hfjson::Value::MakeNumber(42, true);
    CHECK(hfjson::WriteAtomically(stratagems, hfjson::Write(merged)));
    SmrEnsureConfigFiles(mod);
    CHECK(hfjson::ReadFile(stratagems, &actual) && hfjson::Parse(actual, &merged, &why));
    auto& migratedChaff = merged.At("super").At("effects").At("Orbital Gatling Barrage").At("chaff_targeting");
    CHECK(migratedChaff.GetNumber("search_radius") == 42 && migratedChaff.GetNumber("cooldown_percent") == 20 &&
        !SmrConfigAttention()[0]);
    CHECK(merged.At("super").At("effects").At("Orbital Gatling Barrage").At("heavy_targeting")
        .GetNumber("search_radius") == 35);
    migratedChaff.At("search_radius") = hfjson::Value::MakeNumber(35, true);
    CHECK(hfjson::WriteAtomically(stratagems, hfjson::Write(merged)));

    const auto destroyer = userData + L"\\destroyer-upgrades.json";
    WriteFile(destroyer, "{\"eagle\":{\"rearm_seconds\":42}}");
    SmrEnsureConfigFiles(mod);
    CHECK(hfjson::ReadFile(destroyer, &actual) && hfjson::Parse(actual, &merged, &why));
    CHECK(merged.Find("eagle")->GetNumber("rearm_seconds") == 42 &&
        merged.Find("eagle")->GetNumber("forge_credits") == 50 && merged.Find("orbital"));
    CHECK(!SmrConfigAttention()[0]);
    const auto prices = userData + L"\\prices.json";
    CHECK(hfjson::ReadFile(prices, &actual) && hfjson::Parse(actual, &merged, &why));
    merged.At("R-36 Eruptor") = hfjson::Value::MakeNumber(123, true);
    merged.At(kWeapon) = hfjson::Value::MakeNumber(456, true);
    CHECK(hfjson::WriteAtomically(prices, hfjson::Write(merged)));
    WriteFile(catalog, "{\"author.test-pack\":{\"weapons\":{\"rifle\":750}}}");
    const auto rewards = userData + L"\\kill-rewards.json";
    WriteFile(rewards, "{\"default\":9,\"author.test-pack:brute\":12,\"retired_enemy\":99}");
    SmrEnsureConfigFiles(mod);
    CHECK(hfjson::ReadFile(prices, &actual) && hfjson::Parse(actual, &merged, &why));
    CHECK(merged.GetNumber("R-36 Eruptor") == 123 && merged.GetNumber(kWeapon) == 456);
    CHECK(hfjson::ReadFile(catalog, &actual) && actual.find("\"rifle\"") != std::string::npos);
    CHECK(hfjson::ReadFile(rewards, &actual) && hfjson::Parse(actual, &merged, &why));
    CHECK(merged.GetNumber("default") == 9 && merged.GetNumber(kEnemy) == 12 && !merged.Find("retired_enemy"));
    CHECK(DeleteFileW((rewards + L".backup").c_str()));
    WriteFile(rewards, "{\"author.test-pack:brute\":-1}");
    SmrEnsureConfigFiles(mod);
    CHECK(strstr(SmrConfigAttention(), "kill-rewards.json: Could not merge"));
    CHECK(hfjson::ReadFile(rewards + L".backup", &actual) && actual == "{\"author.test-pack:brute\":-1}");
    CHECK(hfjson::ReadFile(rewards, &actual) && hfjson::Parse(actual, &merged, &why) && !merged.Find(kEnemy));
    CHECK(DeleteFileW((rewards + L".backup").c_str()));

    const char obsolete[] = "{\"requisition\":3,\"retired_rate\":77}";
    WriteFile(rates, obsolete);
    WriteFile(rates + L".backup", "older backup");
    SmrEnsureConfigFiles(mod);
    CHECK(hfjson::ReadFile(rates + L".backup", &actual) && actual == "older backup");
    CHECK(hfjson::ReadFile(rates + L".backup.1", &actual) && actual == obsolete);
    CHECK(hfjson::ReadFile(rates, &actual) && hfjson::Parse(actual, &merged, &why));
    CHECK(merged.GetNumber("requisition") == 3 && !merged.Find("retired_rate"));
    CHECK(strstr(SmrConfigAttention(), "Obsolete fields") && strstr(SmrConfigAttention(), ".backup.1"));
    SmrAcknowledgeConfigAttention();
    CHECK(!SmrConfigAttention()[0]);
    const auto unchanged = actual;
    SmrEnsureConfigFiles(mod);
    CHECK(hfjson::ReadFile(rates, &actual) && actual == unchanged && !SmrConfigAttention()[0]);

    unsigned backupIndex = 2;
    for (const char* invalid : {"{\"requisition\":0}", "{\"requisition\":\"wrong type\"}",
            "{\"requisition\":2,\"requisition\":4}", "{broken"})
    {
        WriteFile(rates, invalid);
        SmrEnsureConfigFiles(mod);
        CHECK(strstr(SmrConfigAttention(), "Could not merge"));
        CHECK(hfjson::ReadFile(rates + L".backup." + std::to_wstring(backupIndex++), &actual) && actual == invalid);
        CHECK(hfjson::ReadFile(rates, &actual) && hfjson::Parse(actual, &merged, &why));
        CHECK(merged.GetNumber("requisition") == 1 && merged.GetNumber("super_samples") == 200);
    }
    for (unsigned i = 0; i < 6; ++i)
        CHECK(DeleteFileW((rates + L".backup" + (i ? L"." + std::to_wstring(i) : std::wstring())).c_str()));
    HANDLE locked = CreateFileW(rates.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    CHECK(locked != INVALID_HANDLE_VALUE);
    SmrEnsureConfigFiles(mod);
    CHECK(!SmrConfigAttention()[0]);
    CHECK(CloseHandle(locked));
    WriteFile(rates, "{broken");
    CHECK(CreateDirectoryW((rates + L".backup").c_str(), nullptr));
    SmrEnsureConfigFiles(mod);
    CHECK(strstr(SmrConfigAttention(), "Backup failed"));
    CHECK(hfjson::ReadFile(rates, &actual) && actual == "{broken");
    CHECK(RemoveDirectoryW((rates + L".backup").c_str()));
    SmrEnsureConfigFiles(mod);
    CHECK(DeleteFileW((rates + L".backup").c_str()));
    WriteFile(rates, "{\"requisition\":2}");
    locked = CreateFileW(rates.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    CHECK(locked != INVALID_HANDLE_VALUE);
    SmrEnsureConfigFiles(mod);
    CHECK(strstr(SmrConfigAttention(), "Cannot install the working configuration"));
    CHECK(CloseHandle(locked));
    CHECK(hfjson::ReadFile(rates, &actual) && actual == "{\"requisition\":2}");
    SmrEnsureConfigFiles(mod);
    CHECK(!SmrConfigAttention()[0]);
    CHECK(DeleteFileW(oldPrices.c_str()));
}

static void CheckEditorSaves(const std::wstring& userData)
{
    hfjson::Value draft;
    std::string error, original, actual;
    constexpr const char* name = "kill-rewards.json";
    const auto path = userData + L"\\" + hfjson::Wide(name);
    CHECK(hfjson::ReadFile(path, &original) && ReadEditableConfig(name, draft, error));
    draft.At(kEnemy) = hfjson::Value::MakeNumber(-1, true);
    CHECK(!SaveEditableConfig(name, draft, error) && error.find(kEnemy) != std::string::npos);
    CHECK(hfjson::ReadFile(path, &actual) && actual == original);

    draft.At(kEnemy) = hfjson::Value::MakeNumber(25, true);
    draft.At("default") = hfjson::Value::MakeNumber(8, true);
    HANDLE locked = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    CHECK(locked != INVALID_HANDLE_VALUE);
    CHECK(!SaveEditableConfig(name, draft, error) && error.find("Cannot replace") != std::string::npos);
    CHECK(CloseHandle(locked));
    CHECK(hfjson::ReadFile(path, &actual) && actual == original);
    CHECK(SaveEditableConfig(name, draft, error) && ReadEditableConfig(name, draft, error));
    CHECK(draft.GetNumber(kEnemy) == 25 && draft.GetNumber("default") == 8);

    constexpr const char* mission = "mission-rewards.json";
    CHECK(ReadEditableConfig(mission, draft, error));
    const hfjson::Value defaults = draft;
    draft.At("requisition_per_minute_remaining") = hfjson::Value::MakeNumber(250, true);
    char detail[256];
    unsigned rate;
    CHECK(SaveEditableConfig(mission, draft, error) && SmrLoadMissionRewards(&rate, detail, sizeof detail) && rate == 250);
    draft.At("requisition_per_minute_remaining") = hfjson::Value::MakeNumber(-1, true);
    CHECK(!SaveEditableConfig(mission, draft, error) && SmrLoadMissionRewards(&rate, detail, sizeof detail) && rate == 250);
    CHECK(SaveEditableConfig(mission, defaults, error));
}

static void CheckOptionPrices(HfMod* mod, const std::wstring& userData)
{
    using namespace hfjson;
    Value draft;
    std::string error;
    char detail[256];

    const char* helldiver = "helldiver-upgrades.json";
    CHECK(ReadEditableConfig(helldiver, draft, error));
    auto& plus = draft.At("plus");
    plus.At("common_samples") = Value::MakeNumber(22, true);
    plus.At("primary_tradeoff").At("sample_cost") = Value::MakeNumber(3, true);
    plus.At("secondary_tradeoff").Erase("sample_cost");
    const auto path = userData + L"\\helldiver-upgrades.json";
    CHECK(WriteAtomically(path, Write(draft)));
    SmrEnsureConfigFiles(mod);
    CHECK(!SmrConfigAttention()[0]);
    CHECK(ReadEditableConfig(helldiver, draft, error) &&
        draft.At("plus").At("secondary_tradeoff").GetNumber("sample_cost") == -1);
    SmrHelldiverTuning perks[SMR_PERK_COUNT] = {};
    CHECK(SmrLoadHelldiverConfig(perks, detail, sizeof detail));
    CHECK(perks[SMR_PERK_PRIMARY_TRADEOFF].price[COMMON_SAMPLES] == 3 &&
        perks[SMR_PERK_SECONDARY_TRADEOFF].price[COMMON_SAMPLES] == 22);
    draft.At("plus").At("primary_tradeoff").At("sample_cost") = Value::MakeNumber(-2, true);
    CHECK(!SaveEditableConfig(helldiver, draft, error) && error.find("primary_tradeoff.sample_cost") != std::string::npos);

    const char* equipment = "equipment-upgrades.json";
    const auto equipmentPath = userData + L"\\equipment-upgrades.json";
    CHECK(WriteAtomically(equipmentPath, R"({
        "R-4 Hyena":{"super":{"super_samples":6,"FDI":{"sample_cost":0}}},
        "SG-8S Slugger":{"super":{"Bolt rounds":{"rounds.capacity_percent":-40},"AP rounds":{"damage.ap_direct":3}}}
    })"));
    SmrEnsureConfigFiles(mod);
    SmrEquipmentCatalogue* catalogue = nullptr;
    CHECK(!SmrConfigAttention()[0] && SmrLoadEquipmentConfig(&catalogue, detail, sizeof detail));
    size_t count = 0;
    const auto* groups = SmrEquipmentGroups(catalogue, &count);
    CHECK(count == 3 && groups[1].choices[0].price[SUPER_SAMPLES] == 0 &&
        groups[1].choices[1].price[SUPER_SAMPLES] == 6 && groups[0].choices[0].price[SUPER_SAMPLES] == 5);
    const auto& slugger = groups[2];
    CHECK(slugger.choices[0].edits[2].value == -15 && slugger.choices[0].edits[3].value == -40 &&
        slugger.choices[0].edits[4].value == -40 && slugger.choices[1].edits[1].value == 3 &&
        slugger.choices[1].edits[4].value == 3);

    CHECK(ReadEditableConfig(equipment, draft, error) && draft.Find("weapons", Value::Array));
    auto& weapons = draft.At("weapons").items;
    auto& options = weapons[1].At("tiers").items[0].At("options").items;
    options[1].At("sample_cost") = Value::MakeNumber(2.5, false);
    CHECK(!SaveEditableConfig(equipment, draft, error) && error.find("API.sample_cost") != std::string::npos);
    options[1].Erase("sample_cost");
    options[1].At("description") = Value::MakeString("Edited \"API\" description.\nSecond line.");
    options.erase(options.begin());
    weapons.erase(weapons.begin());
    CHECK(SaveEditableConfig(equipment, draft, error));
    auto obsolete = draft;
    obsolete.At("tier_prices").At("super").At("forge_credits") = Value::MakeNumber(20, true);
    obsolete.At("weapons").items[0].At("tiers").items[0].At("price").At("common_samples") =
        Value::MakeNumber(10, true);
    Value grenade;
    CHECK(Parse(R"({"primary":3191303848,"name":"G-12 High Explosive",
        "targets":{"entity":"0x6B11FC757618C57E"},"tiers":[{"id":"plus","options":[
        {"id":"capacity","name":"Capacity","description":"Carry more.","edits":[
        {"field":"throwable.max_count","operation":"set","value":8}]}]}]})", &grenade, &error));
    obsolete.At("weapons").items.push_back(std::move(grenade));
    const auto obsoleteText = Write(obsolete);
    CHECK(WriteAtomically(equipmentPath, obsoleteText));
    SmrEnsureConfigFiles(mod);
    char captured[SMR_CONFIG_SHARE_BYTES + 1] = {};
    const SmrConfigInput capture = {nullptr, captured};
    const auto backup = equipmentPath + L".backup";
    std::string backupText;
    CHECK(strstr(SmrConfigAttention(), equipment) && ReadFile(backup, &backupText) && backupText == obsoleteText &&
        SmrLoadEquipmentConfig(&catalogue, detail, sizeof detail, &capture));
    groups = SmrEquipmentGroups(catalogue, &count);
    CHECK(count == 2 && groups[0].item == HF_ITEM_R4_HYENA && groups[0].count == 1 &&
        groups[0].choices[0].price[SUPER_SAMPLES] == 6 && groups[0].choices[0].price[COMMON_SAMPLES] == 0 &&
        groups[0].choices[0].price[FORGE_CREDITS] == 0 &&
        !strcmp(groups[0].choices[0].title, "API") &&
        !strcmp(groups[0].choices[0].description, "Edited \"API\" description.\nSecond line."));
    Value snapshot;
    CHECK(strlen(captured) < Write(draft).size() && Parse(captured, &snapshot, &error) &&
        Write(snapshot) == Write(draft));
    CHECK(DeleteFileW(backup.c_str()));

    CHECK(WriteAtomically(equipmentPath, R"({
        "tiers":[{"id":"elite","name":"Elite","sample":"rare_samples","price":{"rare_samples":9}},
                 {"id":"custom","name":"Custom","sample":"common_samples"}],
        "fields":[{"id":"heat","path":"weapon.heat_bleed_speed","operation":"percent"}],
        "weapons":[{"primary":2246547985,"name":"Slugger","targets":{"entity":"0x4F749E2EE26F532D"},
            "tiers":[{"id":"elite","options":[{"id":"keep","name":"Keep","description":"Custom heat.",
                "edits":[{"field":"heat","value":12.5}]}]},
                {"id":"custom","options":[]}]}]
    })"));
    SmrEnsureConfigFiles(mod);
    CHECK(strstr(SmrConfigAttention(), "equipment-upgrades.json") &&
        SmrLoadEquipmentConfig(&catalogue, detail, sizeof detail));
    groups = SmrEquipmentGroups(catalogue, &count);
    CHECK(count == 1 && groups[0].count == 1 && groups[0].choices[0].price[RARE_SAMPLES] == 9 &&
        !strcmp(groups[0].choices[0].description, "Custom heat.") &&
        !strcmp(groups[0].choices[0].edits[0].path, "weapon.heat_bleed_speed") &&
        groups[0].choices[0].edits[0].op == SMR_EQUIPMENT_PERCENT && groups[0].choices[0].edits[0].value == 12.5);
    CHECK(ReadEditableConfig(equipment, draft, error) && !draft.Find("fields") && !draft.Find("tiers"));
    CHECK(draft.At("tier_prices").At("plus").GetNumber("common_samples") == 5 &&
        draft.At("weapons").items[0].At("tiers").items.size() == 1);
    CHECK(DeleteFileW(backup.c_str()));
}

static void CheckStratagemSettings(HfMod* mod, const std::wstring& userData)
{
    constexpr const char* name = "stratagem-upgrades.json";
    hfjson::Value draft;
    std::string error;
    char detail[256];
    SmrStratagemTuning tuning;
    CHECK(ReadEditableConfig(name, draft, error));
    draft.At("super").At("sample_costs").At("Eagle Airstrike").At("follow_up_run") = hfjson::Value::MakeNumber(3, true);
    draft.At("super").At("effects").At("Eagle Airstrike").At("follow_up_run").At("call_in_extra_seconds") =
        hfjson::Value::MakeNumber(6.5, false);
    auto& legacyEagle = draft.At("super").At("effects").At("Eagle Airstrike").At("follow_up_run");
    for (const char* key : {"distance_min", "distance_max", "angle_min_degrees", "angle_max_degrees"})
        legacyEagle.Erase(key);
    draft.At("super").At("effects").At("Eagle 110mm Rocket Pods").At("follow_up_run").At("delay_ms") = hfjson::Value{};
    draft.At("super").At("sample_costs").At("Eagle 110mm Rocket Pods").At("follow_up_run") = hfjson::Value::MakeNumber(-1, true);
    constexpr const char* patriot = "EXO-45 Patriot Exosuit";
    constexpr const char* gatling = "Orbital Gatling Barrage";
    draft.At("plus").At("effects").Erase(gatling);
    draft.At("plus").At("sample_costs").Erase(gatling);
    draft.At("super").At("effects").Erase(patriot);
    draft.At("super").At("effects").Erase(gatling);
    draft.At("super").At("sample_costs").Erase(gatling);
    draft.At("elite").At("effects").Erase(patriot);
    draft.At("elite").At("effects").Erase(gatling);
    draft.At("elite").At("sample_costs").Erase(gatling);
    for (const char* key : {"eagle_call_in_extra_seconds", "eagle_follow_up_delay_ms", "railcannon_follow_up_delay_ms",
            "eagle_follow_up_distance_min", "eagle_follow_up_distance_max", "eagle_follow_up_angle_min_degrees",
            "eagle_follow_up_angle_max_degrees"})
        draft.At("super").Erase(key);
    CHECK(hfjson::WriteAtomically(userData + L"\\stratagem-upgrades.json", hfjson::Write(draft)));
    SmrEnsureConfigFiles(mod);
    CHECK(!SmrConfigAttention()[0] && ReadEditableConfig(name, draft, error));
    auto& oldChaff = draft.At("super").At("effects").At(gatling).At("chaff_targeting");
    oldChaff.At("search_radius") = hfjson::Value::MakeNumber(42, true);
    oldChaff.Erase("tracking_speed");
    CHECK(hfjson::WriteAtomically(userData + L"\\stratagem-upgrades.json", hfjson::Write(draft)));
    SmrEnsureConfigFiles(mod);
    CHECK(!SmrConfigAttention()[0] && ReadEditableConfig(name, draft, error));
    CHECK(draft.At("super").At("effects").At(gatling).At("chaff_targeting").GetNumber("search_radius") == 42 &&
        draft.At("super").At("effects").At(gatling).At("chaff_targeting").GetNumber("tracking_speed") == 20);
    draft.At("super").At("effects").At(gatling).At("chaff_targeting").At("search_radius") =
        hfjson::Value::MakeNumber(35, true);
    auto& super = draft.At("super");
    CHECK(super.GetNumber("eagle_call_in_extra_seconds") == 3 &&
        super.GetNumber("eagle_follow_up_delay_ms") == 750 && super.GetNumber("railcannon_follow_up_delay_ms") == 2000);
    CHECK(super.GetNumber("eagle_follow_up_distance_min") == 5 && super.GetNumber("eagle_follow_up_distance_max") == 10 &&
        super.GetNumber("eagle_follow_up_angle_min_degrees") == 6 && super.GetNumber("eagle_follow_up_angle_max_degrees") == 12);
    for (const char* key : {"distance_min", "distance_max", "angle_min_degrees", "angle_max_degrees"})
    {
        const auto* field = super.At("effects").At("Eagle Airstrike").At("follow_up_run").Find(key);
        CHECK(field && field->IsNull());
    }
    auto& steady = draft.At("plus").At("effects").At(gatling).At("steady_spread");
    CHECK(steady.GetNumber("orbital.aim_step_min", -1) == 0 &&
        steady.GetNumber("orbital.aim_step_max", -1) == 0 &&
        steady.GetNumber("orbital.salvo_scatter", -1) == 2 && steady.GetNumber("orbital.scatter", -1) == 10);
    CHECK(draft.At("plus").At("sample_costs").At(gatling).GetNumber("steady_spread", -2) == -1);
    auto& chaff = super.At("effects").At(gatling).At("chaff_targeting");
    auto& chaffRadius = chaff.At("search_radius");
    auto& chaffSpeed = chaff.At("tracking_speed");
    auto& chaffCooldown = chaff.At("cooldown_percent");
    auto& chaffCost = super.At("sample_costs").At(gatling).At("chaff_targeting");
    CHECK(chaff.GetNumber("search_radius") == 35 && chaff.GetNumber("tracking_speed") == 20 &&
        chaff.GetNumber("cooldown_percent") == 20 && chaffCost.AsNumber(-2) == -1);
    auto& heavy = super.At("effects").At(gatling).At("heavy_targeting");
    auto& heavyRadius = heavy.At("search_radius");
    auto& heavySpeed = heavy.At("tracking_speed");
    auto& heavyCooldown = heavy.At("cooldown_percent");
    auto& heavyCost = super.At("sample_costs").At(gatling).At("heavy_targeting");
    CHECK(heavy.GetNumber("search_radius") == 35 && heavy.GetNumber("tracking_speed") == 20 &&
        heavy.GetNumber("cooldown_percent") == 20 && heavyCost.AsNumber(-2) == -1);
    for (double invalid : {0.0, 100.5, 101.0})
    {
        chaffRadius = hfjson::Value::MakeNumber(invalid, invalid != 100.5);
        CHECK(!SaveEditableConfig(name, draft, error) && error.find("chaff_targeting.search_radius") != std::string::npos);
    }
    chaffRadius = hfjson::Value::MakeNumber(35, true);
    for (double invalid : {0.0, -1.0, 1000.1})
    {
        chaffSpeed = hfjson::Value::MakeNumber(invalid, false);
        CHECK(!SaveEditableConfig(name, draft, error) && error.find("chaff_targeting.tracking_speed") != std::string::npos);
    }
    for (double valid : {0.01, 1000.0})
    {
        chaffSpeed = hfjson::Value::MakeNumber(valid, false);
        CHECK(SaveEditableConfig(name, draft, error));
    }
    for (double invalid : {-1.0, 1000.1})
    {
        chaffCooldown = hfjson::Value::MakeNumber(invalid, false);
        CHECK(!SaveEditableConfig(name, draft, error) && error.find("chaff_targeting.cooldown_percent") != std::string::npos);
    }
    chaffRadius = hfjson::Value::MakeNumber(42, true);
    chaffSpeed = hfjson::Value::MakeNumber(12.5, false);
    chaffCooldown = hfjson::Value::MakeNumber(37.5, false);
    chaffCost = hfjson::Value::MakeNumber(7, true);
    heavyRadius = hfjson::Value::MakeNumber(45, true);
    heavySpeed = hfjson::Value::MakeNumber(16.5, false);
    heavyCooldown = hfjson::Value::MakeNumber(30, true);
    heavyCost = hfjson::Value::MakeNumber(8, true);
    steady.At("orbital.scatter") = hfjson::Value::MakeNumber(-1, true);
    CHECK(!SaveEditableConfig(name, draft, error) && error.find("steady_spread.orbital.scatter") != std::string::npos);
    steady.At("orbital.scatter") = hfjson::Value::MakeNumber(11.5, false);
    steady.At("orbital.aim_step_min") = hfjson::Value::MakeNumber(2, true);
    CHECK(!SaveEditableConfig(name, draft, error) && error.find("aim_step_min must not exceed") != std::string::npos);
    steady.At("orbital.aim_step_max") = hfjson::Value::MakeNumber(4, true);
    steady.At("orbital.salvo_scatter") = hfjson::Value::MakeNumber(1.25, false);
    auto& steadyCost = draft.At("plus").At("sample_costs").At(gatling).At("steady_spread");
    steadyCost = hfjson::Value::MakeNumber(7, true);
    CHECK(SaveEditableConfig(name, draft, error) && SmrLoadStratagemConfig(&tuning, detail, sizeof detail));
    size_t gatlingIndex = 0;
    while (gatlingIndex < STRATAGEM_UPGRADE_COUNT &&
        kStratagemUpgrades[gatlingIndex].type != HF_STRATAGEM_ORBITAL_GATLING_BARRAGE) ++gatlingIndex;
    CHECK(gatlingIndex < STRATAGEM_UPGRADE_COUNT);
    CHECK(SmrStratagemPrice(&tuning, gatlingIndex, SMR_TIER_PLUS, SMR_STRAT_GATLING_STEADY, COMMON_SAMPLES) == 7);
    CHECK(SmrStratagemPrice(&tuning, gatlingIndex, SMR_TIER_SUPER, SMR_STRAT_GATLING_CHAFF, SUPER_SAMPLES) == 7 &&
        SmrStratagemEffectValue(&tuning, gatlingIndex, SMR_STRAT_GATLING_CHAFF, SMR_STRAT_VALUE_AMOUNT) == 42 &&
        SmrStratagemEffectValue(&tuning, gatlingIndex, SMR_STRAT_GATLING_CHAFF, SMR_STRAT_VALUE_TRACKING_SPEED) == 12.5 &&
        SmrStratagemEffectValue(&tuning, gatlingIndex, SMR_STRAT_GATLING_CHAFF, SMR_STRAT_VALUE_COOLDOWN) == 37.5);
    CHECK(SmrStratagemPrice(&tuning, gatlingIndex, SMR_TIER_SUPER, SMR_STRAT_GATLING_HEAVY, SUPER_SAMPLES) == 8 &&
        SmrStratagemEffectValue(&tuning, gatlingIndex, SMR_STRAT_GATLING_HEAVY, SMR_STRAT_VALUE_AMOUNT) == 45 &&
        SmrStratagemEffectValue(&tuning, gatlingIndex, SMR_STRAT_GATLING_HEAVY, SMR_STRAT_VALUE_TRACKING_SPEED) == 16.5 &&
        SmrStratagemEffectValue(&tuning, gatlingIndex, SMR_STRAT_GATLING_HEAVY, SMR_STRAT_VALUE_COOLDOWN) == 30);
    chaffSpeed = hfjson::Value{};
    chaffCooldown = hfjson::Value{};
    CHECK(SaveEditableConfig(name, draft, error) && SmrLoadStratagemConfig(&tuning, detail, sizeof detail) &&
        SmrStratagemEffectValue(&tuning, gatlingIndex, SMR_STRAT_GATLING_CHAFF, SMR_STRAT_VALUE_TRACKING_SPEED) == 20 &&
        SmrStratagemEffectValue(&tuning, gatlingIndex, SMR_STRAT_GATLING_CHAFF, SMR_STRAT_VALUE_COOLDOWN) == 20);
    CHECK(SmrStratagemEffectValue(&tuning, gatlingIndex, SMR_STRAT_GATLING_STEADY, SMR_STRAT_VALUE_AIM_STEP_MIN) == 2 &&
        SmrStratagemEffectValue(&tuning, gatlingIndex, SMR_STRAT_GATLING_STEADY, SMR_STRAT_VALUE_AIM_STEP_MAX) == 4 &&
        SmrStratagemEffectValue(&tuning, gatlingIndex, SMR_STRAT_GATLING_STEADY, SMR_STRAT_VALUE_SALVO_SCATTER) == 1.25 &&
        SmrStratagemEffectValue(&tuning, gatlingIndex, SMR_STRAT_GATLING_STEADY, SMR_STRAT_VALUE_SHELL_SCATTER) == 11.5);
    steadyCost = hfjson::Value::MakeNumber(-1, true);
    chaffRadius = hfjson::Value::MakeNumber(35, true);
    chaffSpeed = hfjson::Value::MakeNumber(20, true);
    chaffCooldown = hfjson::Value::MakeNumber(20, true);
    chaffCost = hfjson::Value::MakeNumber(-1, true);
    heavyRadius = hfjson::Value::MakeNumber(35, true);
    heavySpeed = hfjson::Value::MakeNumber(20, true);
    heavyCooldown = hfjson::Value::MakeNumber(20, true);
    heavyCost = hfjson::Value::MakeNumber(-1, true);
    super.At("eagle_follow_up_distance_min") = hfjson::Value::MakeNumber(-1, true);
    CHECK(!SaveEditableConfig(name, draft, error) && error.find("super.eagle_follow_up_distance_min") != std::string::npos);
    super.At("eagle_follow_up_distance_min") = hfjson::Value::MakeNumber(10.25, false);
    CHECK(!SaveEditableConfig(name, draft, error) && error.find("must not exceed eagle_follow_up_distance_max") != std::string::npos);
    super.At("eagle_follow_up_distance_max") = hfjson::Value::MakeNumber(10.5, false);
    super.At("eagle_follow_up_angle_max_degrees") = hfjson::Value::MakeNumber(181, true);
    CHECK(!SaveEditableConfig(name, draft, error) && error.find("super.eagle_follow_up_angle_max_degrees") != std::string::npos);
    super.At("eagle_follow_up_angle_max_degrees") = hfjson::Value::MakeNumber(5, true);
    CHECK(!SaveEditableConfig(name, draft, error) && error.find("must not exceed eagle_follow_up_angle_max_degrees") != std::string::npos);
    super.At("eagle_follow_up_angle_min_degrees") = super.At("eagle_follow_up_angle_max_degrees") =
        hfjson::Value::MakeNumber(14.5, false);
    super.At("eagle_call_in_extra_seconds") = hfjson::Value::MakeNumber(3.5, false);
    super.At("eagle_follow_up_delay_ms") = hfjson::Value::MakeNumber(850.5, false);
    CHECK(!SaveEditableConfig(name, draft, error) && error.find("super.eagle_follow_up_delay_ms") != std::string::npos);
    super.At("eagle_follow_up_delay_ms") = hfjson::Value::MakeNumber(850, true);
    super.At("railcannon_follow_up_delay_ms") = hfjson::Value::MakeNumber(2500, true);
    draft.At("elite").At("eagle_extra_uses") = hfjson::Value::MakeNumber(1.5, false);
    CHECK(!SaveEditableConfig(name, draft, error) && error.find("eagle_extra_uses") != std::string::npos);
    draft.At("elite").At("eagle_extra_uses") = hfjson::Value::MakeNumber(2, true);
    draft.At("elite").At("requisition") = hfjson::Value::MakeNumber(50, true);
    auto& gatlingEffects = draft.At("elite").At("effects").At(gatling);
    auto& gatlingCooldown = gatlingEffects.At("reduce_cooldown");
    gatlingCooldown.At("cooldown_percent") = hfjson::Value::MakeNumber(-100, true);
    CHECK(!SaveEditableConfig(name, draft, error) && error.find("reduce_cooldown.cooldown_percent") != std::string::npos);
    gatlingCooldown.At("cooldown_percent") = hfjson::Value::MakeNumber(-35, true);
    auto& costs = super.At("sample_costs");
    costs.At("Orbital Railcannon Strike").At("follow_up_strike") = hfjson::Value::MakeNumber(9, true);
    costs.At("Orbital Laser").At("tracking") = hfjson::Value::MakeNumber(0, true);
    costs.At("Orbital Laser").At("damage") = hfjson::Value::MakeNumber(12, true);
    draft.At("plus").Erase("effects");
    auto& effects = super.At("effects");
    auto& bolt_gun = effects.At(patriot).At("bolt_gun");
    CHECK(bolt_gun.GetNumber("attack.primary.projectile") == 202 && bolt_gun.GetNumber("weapon.fire_rate") == 500 &&
        bolt_gun.GetNumber("weapon.capacity") == 750);
    bolt_gun.At("weapon.fire_rate") = hfjson::Value::MakeNumber(2147483648.0, true);
    CHECK(!SaveEditableConfig(name, draft, error) && error.find("2147483647") != std::string::npos);
    bolt_gun.At("weapon.fire_rate") = hfjson::Value::MakeNumber(500, true);
    bolt_gun.At("weapon.capacity") = hfjson::Value::MakeNumber(2048, true);
    CHECK(!SaveEditableConfig(name, draft, error) && error.find("bolt_gun.weapon.capacity") != std::string::npos);
    bolt_gun.At("weapon.capacity") = hfjson::Value::MakeNumber(750, true);
    auto& delay = effects.At("Orbital Railcannon Strike").At("follow_up_strike").At("delay_ms");
    delay = hfjson::Value::MakeNumber(0, true);
    CHECK(!SaveEditableConfig(name, draft, error) && error.find("follow_up_strike.delay_ms") != std::string::npos);
    delay = hfjson::Value{};
    auto& eagle = effects.At("Eagle Airstrike").At("follow_up_run");
    eagle.At("delay_ms") = hfjson::Value::MakeNumber(750.5, false);
    CHECK(!SaveEditableConfig(name, draft, error) && error.find("Eagle Airstrike.follow_up_run.delay_ms") != std::string::npos);
    eagle.At("delay_ms") = hfjson::Value::MakeNumber(925, true);
    eagle.At("eagle_follow_up_distance_min") = hfjson::Value::MakeNumber(2, true);
    CHECK(!SaveEditableConfig(name, draft, error) &&
        error.find("Eagle Airstrike.follow_up_run.eagle_follow_up_distance_min") != std::string::npos);
    eagle.Erase("eagle_follow_up_distance_min");
    eagle.At("distance_min") = hfjson::Value::MakeNumber(11, true);
    CHECK(!SaveEditableConfig(name, draft, error) &&
        error.find("Eagle Airstrike.follow_up_run.distance_min must not exceed distance_max") != std::string::npos);
    eagle.At("distance_min") = hfjson::Value::MakeNumber(-1, true);
    CHECK(!SaveEditableConfig(name, draft, error) &&
        error.find("Eagle Airstrike.follow_up_run.distance_min") != std::string::npos);
    eagle.At("distance_min") = hfjson::Value::MakeNumber(2, true);
    eagle.At("distance_max") = hfjson::Value::MakeNumber(3, true);
    eagle.At("angle_min_degrees") = hfjson::Value::MakeNumber(15, true);
    CHECK(!SaveEditableConfig(name, draft, error) &&
        error.find("Eagle Airstrike.follow_up_run.angle_min_degrees must not exceed angle_max_degrees") != std::string::npos);
    eagle.At("angle_min_degrees") = hfjson::Value::MakeNumber(2, true);
    eagle.At("angle_max_degrees") = hfjson::Value::MakeNumber(181, true);
    CHECK(!SaveEditableConfig(name, draft, error) &&
        error.find("Eagle Airstrike.follow_up_run.angle_max_degrees") != std::string::npos);
    eagle.At("angle_max_degrees") = hfjson::Value::MakeNumber(4, true);
    auto& laser = effects.At("Orbital Laser").At("tracking");
    laser.At("duration_percent") = hfjson::Value::MakeNumber(-1, true);
    laser.At("damage_percent") = hfjson::Value::MakeNumber(0, true);
    CHECK(SaveEditableConfig(name, draft, error));
    SmrEnsureConfigFiles(mod);
    CHECK(!SmrConfigAttention()[0] && SmrLoadStratagemConfig(&tuning, detail, sizeof detail));
    hfjson::Value seeded;
    CHECK(ReadEditableConfig(name, seeded, error) && seeded.At("plus").Find("effects"));
    CHECK(tuning.eagle_uses == 2 && tuning.price[SMR_TIER_ELITE][REQUISITION_SLIPS] == 50 &&
        tuning.price[SMR_TIER_ELITE][RARE_SAMPLES] == 10);
    CHECK(tuning.eagle_follow_up_distance_min == 10.25 && tuning.eagle_follow_up_distance_max == 10.5 &&
        tuning.eagle_follow_up_angle_min_degrees == 14.5 && tuning.eagle_follow_up_angle_max_degrees == 14.5);
    CHECK(seeded.At("super").At("effects").At("Eagle Airstrike").At("follow_up_run").GetNumber("distance_min") == 2);
    for (size_t i = 0; i < STRATAGEM_UPGRADE_COUNT; ++i)
    {
        if (kStratagemUpgrades[i].first[SMR_TIER_ELITE] == SMR_STRAT_EXOSUIT_HEALTH)
            CHECK(SmrStratagemEffectValue(&tuning, i, SMR_STRAT_EXOSUIT_HEALTH, SMR_STRAT_VALUE_AMOUNT) == 25);
        if (kStratagemUpgrades[i].type == HF_STRATAGEM_EXO45_PATRIOT)
        {
            CHECK(SmrStratagemEffectValue(&tuning, i, SMR_STRAT_PATRIOT_BOLT_GUN, SMR_STRAT_VALUE_PROJECTILE) == 202);
            CHECK(SmrStratagemEffectValue(&tuning, i, SMR_STRAT_PATRIOT_BOLT_GUN, SMR_STRAT_VALUE_FIRE_RATE) == 500);
            CHECK(SmrStratagemEffectValue(&tuning, i, SMR_STRAT_PATRIOT_BOLT_GUN, SMR_STRAT_VALUE_CAPACITY) == 750);
        }
        if (kStratagemUpgrades[i].type == HF_STRATAGEM_EAGLE_AIRSTRIKE)
        {
            CHECK(SmrStratagemPrice(&tuning, i, SMR_TIER_SUPER, SMR_STRAT_EAGLE_REPEAT, SUPER_SAMPLES) == 3);
            CHECK(SmrStratagemEffectValue(&tuning, i, SMR_STRAT_EAGLE_REPEAT, SMR_STRAT_VALUE_AMOUNT) == 6.5);
            CHECK(SmrStratagemEffectValue(&tuning, i, SMR_STRAT_EAGLE_REPEAT, SMR_STRAT_VALUE_DURATION) == 925);
            CHECK(SmrStratagemEffectValue(&tuning, i, SMR_STRAT_EAGLE_REPEAT, SMR_STRAT_VALUE_DISTANCE_MIN) == 2);
            CHECK(SmrStratagemEffectValue(&tuning, i, SMR_STRAT_EAGLE_REPEAT, SMR_STRAT_VALUE_DISTANCE_MAX) == 3);
            CHECK(SmrStratagemEffectValue(&tuning, i, SMR_STRAT_EAGLE_REPEAT, SMR_STRAT_VALUE_ANGLE_MIN) == 2);
            CHECK(SmrStratagemEffectValue(&tuning, i, SMR_STRAT_EAGLE_REPEAT, SMR_STRAT_VALUE_ANGLE_MAX) == 4);
        }
        if (kStratagemUpgrades[i].type == HF_STRATAGEM_EAGLE_110MM_ROCKET_PODS)
        {
            CHECK(SmrStratagemPrice(&tuning, i, SMR_TIER_SUPER, SMR_STRAT_EAGLE_REPEAT, SUPER_SAMPLES) == 5);
            CHECK(SmrStratagemEffectValue(&tuning, i, SMR_STRAT_EAGLE_REPEAT, SMR_STRAT_VALUE_AMOUNT) == 3.5);
            CHECK(SmrStratagemEffectValue(&tuning, i, SMR_STRAT_EAGLE_REPEAT, SMR_STRAT_VALUE_DURATION) == 850);
            CHECK(SmrStratagemEffectValue(&tuning, i, SMR_STRAT_EAGLE_REPEAT, SMR_STRAT_VALUE_DISTANCE_MIN) == 10.25);
            CHECK(SmrStratagemEffectValue(&tuning, i, SMR_STRAT_EAGLE_REPEAT, SMR_STRAT_VALUE_DISTANCE_MAX) == 10.5);
            CHECK(SmrStratagemEffectValue(&tuning, i, SMR_STRAT_EAGLE_REPEAT, SMR_STRAT_VALUE_ANGLE_MIN) == 14.5);
            CHECK(SmrStratagemEffectValue(&tuning, i, SMR_STRAT_EAGLE_REPEAT, SMR_STRAT_VALUE_ANGLE_MAX) == 14.5);
        }
        if (kStratagemUpgrades[i].type == HF_STRATAGEM_ORBITAL_RAILCANNON_STRIKE)
        {
            CHECK(SmrStratagemPrice(&tuning, i, SMR_TIER_SUPER, SMR_STRAT_RAILCANNON_REPEAT, SUPER_SAMPLES) == 9);
            CHECK(SmrStratagemEffectValue(&tuning, i, SMR_STRAT_RAILCANNON_REPEAT, SMR_STRAT_VALUE_AMOUNT) == 2500);
        }
        if (kStratagemUpgrades[i].type == HF_STRATAGEM_ORBITAL_GATLING_BARRAGE)
        {
            CHECK(SmrStratagemPrice(&tuning, i, SMR_TIER_SUPER, SMR_STRAT_GATLING_CHAFF, SUPER_SAMPLES) == 5 &&
                SmrStratagemEffectValue(&tuning, i, SMR_STRAT_GATLING_CHAFF, SMR_STRAT_VALUE_AMOUNT) == 35);
            CHECK(SmrStratagemPrice(&tuning, i, SMR_TIER_SUPER, SMR_STRAT_GATLING_HEAVY, SUPER_SAMPLES) == 5 &&
                SmrStratagemEffectValue(&tuning, i, SMR_STRAT_GATLING_HEAVY, SMR_STRAT_VALUE_AMOUNT) == 35 &&
                SmrStratagemEffectValue(&tuning, i, SMR_STRAT_GATLING_HEAVY,
                    SMR_STRAT_VALUE_TRACKING_SPEED) == 20 &&
                SmrStratagemEffectValue(&tuning, i, SMR_STRAT_GATLING_HEAVY, SMR_STRAT_VALUE_COOLDOWN) == 20);
            CHECK(SmrStratagemPrice(&tuning, i, SMR_TIER_PLUS, SMR_STRAT_GATLING_STEADY, COMMON_SAMPLES) == 15);
            CHECK(SmrStratagemEffectValue(&tuning, i, SMR_STRAT_GATLING_STEADY, SMR_STRAT_VALUE_AIM_STEP_MIN) == 0 &&
                SmrStratagemEffectValue(&tuning, i, SMR_STRAT_GATLING_STEADY, SMR_STRAT_VALUE_AIM_STEP_MAX) == 0 &&
                SmrStratagemEffectValue(&tuning, i, SMR_STRAT_GATLING_STEADY, SMR_STRAT_VALUE_SALVO_SCATTER) == 2 &&
                SmrStratagemEffectValue(&tuning, i, SMR_STRAT_GATLING_STEADY, SMR_STRAT_VALUE_SHELL_SCATTER) == 10);
            CHECK(SmrStratagemPrice(&tuning, i, SMR_TIER_ELITE, SMR_STRAT_GATLING_SLOW, RARE_SAMPLES) == 10);
            CHECK(SmrStratagemEffectValue(&tuning, i, SMR_STRAT_GATLING_SLOW, SMR_STRAT_VALUE_AMOUNT) == 50);
            CHECK(SmrStratagemEffectValue(&tuning, i, SMR_STRAT_GATLING_FAST, SMR_STRAT_VALUE_AMOUNT) == -50);
            CHECK(SmrStratagemEffectValue(&tuning, i, SMR_STRAT_GATLING_COOLDOWN, SMR_STRAT_VALUE_AMOUNT) == -50);
            CHECK(SmrStratagemEffectValue(&tuning, i, SMR_STRAT_GATLING_COOLDOWN, SMR_STRAT_VALUE_COOLDOWN) == -35);
        }
        if (kStratagemUpgrades[i].type == HF_STRATAGEM_ORBITAL_LASER)
        {
            CHECK(SmrStratagemPrice(&tuning, i, SMR_TIER_SUPER, SMR_STRAT_LASER_TRACKING, SUPER_SAMPLES) == 0);
            CHECK(SmrStratagemPrice(&tuning, i, SMR_TIER_SUPER, SMR_STRAT_LASER_DAMAGE, SUPER_SAMPLES) == 12);
            CHECK(SmrStratagemPrice(&tuning, i, SMR_TIER_SUPER, SMR_STRAT_LASER_DURATION, SUPER_SAMPLES) == 5);
            CHECK(SmrStratagemEffectValue(&tuning, i, SMR_STRAT_LASER_TRACKING, SMR_STRAT_VALUE_AMOUNT) == 0);
            CHECK(SmrStratagemEffectValue(&tuning, i, SMR_STRAT_LASER_TRACKING, SMR_STRAT_VALUE_DURATION) == -1);
            CHECK(SmrStratagemEffectValue(&tuning, i, SMR_STRAT_LASER_TRACKING, SMR_STRAT_VALUE_TRACKING) == 33);
            CHECK(SmrStratagemEffectValue(&tuning, i, SMR_STRAT_LASER_DURATION, SMR_STRAT_VALUE_DURATION) == 33);
        }
    }
    char captured[SMR_CONFIG_SHARE_BYTES + 1] = {};
    const SmrConfigInput capture = {nullptr, captured};
    CHECK(SmrLoadStratagemConfig(&tuning, detail, sizeof detail, &capture) && !strchr(captured, '\n'));
    const SmrConfigInput shared = {captured, nullptr};
    CHECK(SmrLoadStratagemConfig(&tuning, detail, sizeof detail, &shared));
    laser.At("extra_uses") = hfjson::Value::MakeNumber(1, true);
    CHECK(!SaveEditableConfig(name, draft, error) && error.find("tracking.extra_uses") != std::string::npos);
}

static void CheckJumpPackSettings(HfMod* mod, const std::wstring& userData)
{
    constexpr const char* name = "stratagem-upgrades.json";
    constexpr const char* pack = "LIFT-850 Jump Pack";
    hfjson::Value draft;
    std::string error;
    char detail[256];
    SmrStratagemTuning tuning;
    CHECK(ReadEditableConfig(name, draft, error));
    for (const char* tier : {"elite", "super"})
        for (const char* section : {"effects", "sample_costs"}) draft.At(tier).At(section).Erase(pack);
    CHECK(hfjson::WriteAtomically(userData + L"\\stratagem-upgrades.json", hfjson::Write(draft)));
    SmrEnsureConfigFiles(mod);
    CHECK(!SmrConfigAttention()[0] && ReadEditableConfig(name, draft, error) &&
        SmrLoadStratagemConfig(&tuning, detail, sizeof detail));
    size_t index = 0;
    while (index < STRATAGEM_UPGRADE_COUNT && kStratagemUpgrades[index].type != HF_STRATAGEM_LIFT850_JUMP_PACK) ++index;
    CHECK(index < STRATAGEM_UPGRADE_COUNT);
    CHECK(draft.At("elite").At("effects").At(pack).Find("rapid_recharge") &&
        draft.At("elite").At("effects").At(pack).Find("extended_range") &&
        draft.At("super").At("effects").At(pack).At("assault_pack").Find("jump.sustain_start_delay") &&
        draft.At("super").At("effects").At(pack).At("assault_pack").Find("jump.sustain_cutoff_speed"));
    CHECK(SmrStratagemPrice(&tuning, index, SMR_TIER_ELITE, SMR_STRAT_JUMP_RAPID, RARE_SAMPLES) == 10 &&
        SmrStratagemPrice(&tuning, index, SMR_TIER_SUPER, SMR_STRAT_JUMP_ASSAULT, SUPER_SAMPLES) == 5);
    CHECK(SmrStratagemEffectValue(&tuning, index, SMR_STRAT_JUMP_RAPID, SMR_STRAT_VALUE_AMOUNT) == -25 &&
        SmrStratagemEffectValue(&tuning, index, SMR_STRAT_JUMP_RAPID, SMR_STRAT_VALUE_COOLDOWN) == -25 &&
        SmrStratagemEffectValue(&tuning, index, SMR_STRAT_JUMP_RANGE, SMR_STRAT_VALUE_AMOUNT) == 25 &&
        SmrStratagemEffectValue(&tuning, index, SMR_STRAT_JUMP_RANGE, SMR_STRAT_VALUE_COOLDOWN) == 25);
    SmrStratagemFieldEdit edits[SMR_STRATAGEM_EDIT_LIMIT];
    CHECK(SmrStratagemFieldEdits(&tuning, index, kStratagemUpgrades[index].type, SMR_STRAT_JUMP_RAPID, edits) == 2 &&
        edits[0].field == SMR_FIELD_JUMP_RECHARGE && edits[1].field == SMR_FIELD_JUMP_LAUNCH &&
        edits[1].operation == SMR_STRAT_OP_PERCENT && edits[1].value == -25);
    CHECK(SmrStratagemFieldEdits(&tuning, index, kStratagemUpgrades[index].type, SMR_STRAT_JUMP_RANGE, edits) == 2 &&
        edits[0].field == SMR_FIELD_JUMP_RECHARGE && edits[1].field == SMR_FIELD_JUMP_LAUNCH &&
        edits[1].operation == SMR_STRAT_OP_PERCENT && edits[1].value == 25);
    CHECK(SmrStratagemEffectValue(&tuning, index, SMR_STRAT_JUMP_ASSAULT, SMR_STRAT_VALUE_AMOUNT) == 0 &&
        SmrStratagemEffectValue(&tuning, index, SMR_STRAT_JUMP_ASSAULT, SMR_STRAT_VALUE_COOLDOWN) == 3.5 &&
        SmrStratagemEffectValue(&tuning, index, SMR_STRAT_JUMP_ASSAULT, SMR_STRAT_VALUE_JUMP_VERTICAL_SPEED) == 28 &&
        SmrStratagemEffectValue(&tuning, index, SMR_STRAT_JUMP_ASSAULT, SMR_STRAT_VALUE_JUMP_LAUNCH_TIME) == 0.35 &&
        SmrStratagemEffectValue(&tuning, index, SMR_STRAT_JUMP_ASSAULT, SMR_STRAT_VALUE_JUMP_SUSTAIN_THRUST) == 15 &&
        SmrStratagemEffectValue(&tuning, index, SMR_STRAT_JUMP_ASSAULT, SMR_STRAT_VALUE_JUMP_SUSTAIN_DELAY) == 0.28 &&
        SmrStratagemEffectValue(&tuning, index, SMR_STRAT_JUMP_ASSAULT, SMR_STRAT_VALUE_JUMP_SUSTAIN_CUTOFF) == 10);
    draft.At("super").At("effects").At(pack).At("assault_pack").Erase("jump.sustain_thrust");
    draft.At("super").At("effects").At(pack).At("assault_pack").At("forward_speed_percent") =
        hfjson::Value::MakeNumber(25, true);
    CHECK(hfjson::WriteAtomically(userData + L"\\stratagem-upgrades.json", hfjson::Write(draft)));
    SmrEnsureConfigFiles(mod);
    CHECK(!SmrConfigAttention()[0] && ReadEditableConfig(name, draft, error) &&
        draft.At("super").At("effects").At(pack).At("assault_pack").Find("jump.sustain_thrust") &&
        SmrLoadStratagemConfig(&tuning, detail, sizeof detail) &&
        SmrStratagemEffectValue(&tuning, index, SMR_STRAT_JUMP_ASSAULT, SMR_STRAT_VALUE_AMOUNT) == 25);
    auto& rapid = draft.At("elite").At("effects").At(pack).At("rapid_recharge");
    auto& assault = draft.At("super").At("effects").At(pack).At("assault_pack");
    rapid.At("range_percent") = hfjson::Value::MakeNumber(1, true);
    CHECK(!SaveEditableConfig(name, draft, error) && error.find("rapid_recharge.range_percent") != std::string::npos);
    rapid.At("range_percent") = hfjson::Value::MakeNumber(-35, true);
    assault.At("cooldown_seconds") = hfjson::Value::MakeNumber(0, true);
    CHECK(!SaveEditableConfig(name, draft, error) && error.find("assault_pack.cooldown_seconds") != std::string::npos);
    assault.At("cooldown_seconds") = hfjson::Value::MakeNumber(7.5, false);
    assault.At("jump.sustain_forward_ratio") = hfjson::Value::MakeNumber(1.1, false);
    CHECK(!SaveEditableConfig(name, draft, error) && error.find("assault_pack.jump.sustain_forward_ratio") != std::string::npos);
    assault.At("jump.sustain_forward_ratio") = hfjson::Value::MakeNumber(0.2, false);
    assault.At("jump.takeoff_forward_speed") = hfjson::Value::MakeNumber(6.5, false);
    assault.At("jump.sustain_start_delay") = hfjson::Value::MakeNumber(-1, true);
    CHECK(!SaveEditableConfig(name, draft, error) && error.find("assault_pack.jump.sustain_start_delay") != std::string::npos);
    assault.At("jump.sustain_start_delay") = hfjson::Value::MakeNumber(0.4, false);
    assault.At("jump.sustain_cutoff_speed") = hfjson::Value::MakeNumber(-1, true);
    CHECK(!SaveEditableConfig(name, draft, error) && error.find("assault_pack.jump.sustain_cutoff_speed") != std::string::npos);
    assault.At("jump.sustain_cutoff_speed") = hfjson::Value::MakeNumber(7.5, false);
    draft.At("super").At("sample_costs").At(pack).At("assault_pack") = hfjson::Value::MakeNumber(8, true);
    auto& fields = draft.At("elite").At("field_overrides").At(pack).At("rapid_recharge");
    auto& launch = fields.At("payload.Jumppack.launch_duration");
    launch.At("operation") = hfjson::Value::MakeString("percent");
    launch.At("value") = hfjson::Value::MakeNumber(-40, true);
    auto& forward = fields.At("payload.Jumppack.takeoff_forward_speed");
    forward.At("operation") = hfjson::Value::MakeString("set");
    forward.At("value") = hfjson::Value::MakeNumber(9, true);
    auto& ratio = fields.At("payload.Jumppack.launch_forward_ratio");
    ratio.At("operation") = hfjson::Value::MakeString("cap");
    ratio.At("value") = hfjson::Value::MakeNumber(0.5, false);
    CHECK(SaveEditableConfig(name, draft, error));
    SmrEnsureConfigFiles(mod);
    CHECK(!SmrConfigAttention()[0] && SmrLoadStratagemConfig(&tuning, detail, sizeof detail) &&
        SmrStratagemEffectValue(&tuning, index, SMR_STRAT_JUMP_RAPID, SMR_STRAT_VALUE_AMOUNT) == -35 &&
        SmrStratagemEffectValue(&tuning, index, SMR_STRAT_JUMP_ASSAULT, SMR_STRAT_VALUE_COOLDOWN) == 7.5 &&
        SmrStratagemEffectValue(&tuning, index, SMR_STRAT_JUMP_ASSAULT, SMR_STRAT_VALUE_AMOUNT) == 25 &&
        SmrStratagemEffectValue(&tuning, index, SMR_STRAT_JUMP_ASSAULT, SMR_STRAT_VALUE_JUMP_FORWARD_SPEED) == 6.5 &&
        SmrStratagemEffectValue(&tuning, index, SMR_STRAT_JUMP_ASSAULT, SMR_STRAT_VALUE_JUMP_SUSTAIN_RATIO) == 0.2 &&
        SmrStratagemEffectValue(&tuning, index, SMR_STRAT_JUMP_ASSAULT, SMR_STRAT_VALUE_JUMP_SUSTAIN_DELAY) == 0.4 &&
        SmrStratagemEffectValue(&tuning, index, SMR_STRAT_JUMP_ASSAULT, SMR_STRAT_VALUE_JUMP_SUSTAIN_CUTOFF) == 7.5 &&
        SmrStratagemPrice(&tuning, index, SMR_TIER_SUPER, SMR_STRAT_JUMP_ASSAULT, SUPER_SAMPLES) == 8);
    const auto editCount = SmrStratagemFieldEdits(&tuning, index, kStratagemUpgrades[index].type, SMR_STRAT_JUMP_RAPID, edits);
    CHECK(editCount == 4 &&
        edits[1].field == SMR_FIELD_JUMP_LAUNCH && edits[1].overridden && edits[1].value == -40);
    bool foundForward = false, foundRatio = false;
    for (size_t i = 0; i < editCount; ++i)
    {
        const auto& edit = edits[i];
        foundForward |= edit.field == SMR_FIELD_JUMP_FORWARD && edit.overridden &&
            edit.operation == SMR_STRAT_OP_SET && edit.value == 9;
        foundRatio |= edit.field == SMR_FIELD_JUMP_LAUNCH_FORWARD && edit.overridden &&
            edit.operation == SMR_STRAT_OP_CAP && edit.value == 0.5;
    }
    CHECK(foundForward && foundRatio);
}

static void CheckHoverPackSettings(HfMod* mod, const std::wstring& userData)
{
    constexpr const char* name = "stratagem-upgrades.json";
    constexpr const char* pack = "LIFT-860 Hover Pack";
    hfjson::Value draft;
    std::string error;
    char detail[256];
    SmrStratagemTuning tuning;
    CHECK(ReadEditableConfig(name, draft, error));
    const auto original = draft;
    draft.At("super").At("effects").At("Eagle Airstrike").At("follow_up_run").At("call_in_extra_seconds") =
        hfjson::Value::MakeNumber(6.5, false);
    for (const char* tier : {"plus", "super"})
        for (const char* section : {"effects", "sample_costs"}) draft.At(tier).At(section).Erase(pack);
    CHECK(hfjson::WriteAtomically(userData + L"\\stratagem-upgrades.json", hfjson::Write(draft)));
    SmrEnsureConfigFiles(mod);
    CHECK(!SmrConfigAttention()[0] && ReadEditableConfig(name, draft, error) &&
        SmrLoadStratagemConfig(&tuning, detail, sizeof detail));
    CHECK(draft.At("super").At("effects").At("Eagle Airstrike").At("follow_up_run")
        .GetNumber("call_in_extra_seconds") == 6.5);
    CHECK(draft.At("plus").At("effects").At(pack).Find("heavy_pack") &&
        draft.At("plus").At("effects").At(pack).Find("light_pack") &&
        draft.At("super").At("effects").At(pack).At("improved_main_engine")
            .Find("vertical_speed_range_end_percent"));
    size_t index = 0;
    while (index < STRATAGEM_UPGRADE_COUNT && kStratagemUpgrades[index].type != HF_STRATAGEM_LIFT860_HOVER_PACK) ++index;
    CHECK(index < STRATAGEM_UPGRADE_COUNT);
    CHECK(SmrStratagemPrice(&tuning, index, SMR_TIER_PLUS, SMR_STRAT_HOVER_HEAVY, COMMON_SAMPLES) == 15 &&
        SmrStratagemPrice(&tuning, index, SMR_TIER_PLUS, SMR_STRAT_HOVER_LIGHT, COMMON_SAMPLES) == 15 &&
        SmrStratagemPrice(&tuning, index, SMR_TIER_SUPER, SMR_STRAT_HOVER_ENGINE, SUPER_SAMPLES) == 5);
    SmrStratagemFieldEdit edits[SMR_STRATAGEM_EDIT_LIMIT];
    CHECK(SmrStratagemFieldEdits(&tuning, index, HF_STRATAGEM_LIFT860_HOVER_PACK, SMR_STRAT_HOVER_HEAVY, edits) == 2 &&
        edits[0].field == SMR_FIELD_HOVER_DURATION && edits[0].operation == SMR_STRAT_OP_PERCENT &&
        edits[0].value == 50 && edits[1].field == SMR_FIELD_JUMP_RECHARGE &&
        edits[1].operation == SMR_STRAT_OP_PERCENT && edits[1].value == 50);
    CHECK(SmrStratagemFieldEdits(&tuning, index, HF_STRATAGEM_LIFT860_HOVER_PACK, SMR_STRAT_HOVER_LIGHT, edits) == 2 &&
        edits[0].field == SMR_FIELD_HOVER_DURATION && edits[0].value == -50 &&
        edits[1].field == SMR_FIELD_JUMP_RECHARGE && edits[1].value == -50);
    CHECK(SmrStratagemFieldEdits(&tuning, index, HF_STRATAGEM_LIFT860_HOVER_PACK, SMR_STRAT_HOVER_ENGINE, edits) == 1 &&
        edits[0].field == SMR_FIELD_HOVER_VERTICAL_RANGE && edits[0].operation == SMR_STRAT_OP_PERCENT &&
        edits[0].value == 50);
    auto& heavy = draft.At("plus").At("effects").At(pack).At("heavy_pack");
    auto& light = draft.At("plus").At("effects").At(pack).At("light_pack");
    auto& engine = draft.At("super").At("effects").At(pack).At("improved_main_engine");
    heavy.At("hover_duration_percent") = hfjson::Value::MakeNumber(-1, true);
    CHECK(!SaveEditableConfig(name, draft, error) && error.find("heavy_pack.hover_duration_percent") != std::string::npos);
    heavy.At("hover_duration_percent") = hfjson::Value::MakeNumber(75, true);
    heavy.At("recharge_percent") = hfjson::Value::MakeNumber(30, true);
    light.At("recharge_percent") = hfjson::Value::MakeNumber(1, true);
    CHECK(!SaveEditableConfig(name, draft, error) && error.find("light_pack.recharge_percent") != std::string::npos);
    light.At("hover_duration_percent") = hfjson::Value::MakeNumber(-30, true);
    light.At("recharge_percent") = hfjson::Value::MakeNumber(-70, true);
    engine.At("vertical_speed_range_end_percent") = hfjson::Value::MakeNumber(-1, true);
    CHECK(!SaveEditableConfig(name, draft, error) &&
        error.find("improved_main_engine.vertical_speed_range_end_percent") != std::string::npos);
    engine.At("vertical_speed_range_end_percent") = hfjson::Value::MakeNumber(65, true);
    draft.At("plus").At("sample_costs").At(pack).At("heavy_pack") = hfjson::Value::MakeNumber(7, true);
    auto& duration = draft.At("plus").At("field_overrides").At(pack).At("heavy_pack").At("payload.Jumppack.duration");
    duration.At("operation") = hfjson::Value::MakeString("percent");
    duration.At("value") = hfjson::Value::MakeNumber(80, true);
    CHECK(SaveEditableConfig(name, draft, error));
    SmrEnsureConfigFiles(mod);
    CHECK(!SmrConfigAttention()[0] && SmrLoadStratagemConfig(&tuning, detail, sizeof detail) &&
        SmrStratagemPrice(&tuning, index, SMR_TIER_PLUS, SMR_STRAT_HOVER_HEAVY, COMMON_SAMPLES) == 7 &&
        SmrStratagemEffectValue(&tuning, index, SMR_STRAT_HOVER_LIGHT, SMR_STRAT_VALUE_AMOUNT) == -30 &&
        SmrStratagemEffectValue(&tuning, index, SMR_STRAT_HOVER_LIGHT, SMR_STRAT_VALUE_COOLDOWN) == -70 &&
        SmrStratagemEffectValue(&tuning, index, SMR_STRAT_HOVER_ENGINE, SMR_STRAT_VALUE_AMOUNT) == 65);
    CHECK(SmrStratagemFieldEdits(&tuning, index, HF_STRATAGEM_LIFT860_HOVER_PACK, SMR_STRAT_HOVER_HEAVY, edits) == 2 &&
        edits[0].overridden && edits[0].value == 80 && !edits[1].overridden && edits[1].value == 30);
    CHECK(SaveEditableConfig(name, original, error));
}

static void CheckStratagemFieldSettings(HfMod* mod, const std::wstring& userData)
{
    constexpr const char* name = "stratagem-upgrades.json";
    constexpr const char* laser = "Orbital Laser";
    constexpr const char* gatling = "Orbital Gatling Barrage";
    hfjson::Value original, draft;
    std::string error;
    char detail[256];
    SmrStratagemTuning tuning;
    CHECK(ReadEditableConfig(name, original, error) && ReadDefaultConfig(name, draft, error));
    for (const char* tier : {"plus", "elite", "super"}) draft.At(tier).Erase("field_overrides");
    draft.At("plus").At("sentry_ammo_percent") = hfjson::Value::MakeNumber(23, true);
    CHECK(hfjson::WriteAtomically(userData + L"\\stratagem-upgrades.json", hfjson::Write(draft)));
    SmrEnsureConfigFiles(mod);
    CHECK(!SmrConfigAttention()[0] && ReadEditableConfig(name, draft, error) &&
        draft.At("plus").GetNumber("sentry_ammo_percent") == 23 && draft.At("super").Find("field_overrides"));
    CHECK(SmrLoadStratagemConfig(&tuning, detail, sizeof detail));
    size_t sentry = 0, laserIndex = 0;
    while (sentry < STRATAGEM_UPGRADE_COUNT &&
        kStratagemUpgrades[sentry].type != HF_STRATAGEM_AG16_GATLING_SENTRY) ++sentry;
    while (laserIndex < STRATAGEM_UPGRADE_COUNT &&
        kStratagemUpgrades[laserIndex].type != HF_STRATAGEM_ORBITAL_LASER) ++laserIndex;
    CHECK(sentry < STRATAGEM_UPGRADE_COUNT && laserIndex < STRATAGEM_UPGRADE_COUNT);
    SmrStratagemFieldEdit edits[SMR_STRATAGEM_EDIT_LIMIT];
    CHECK(SmrStratagemFieldEdits(&tuning, sentry, kStratagemUpgrades[sentry].type, SMR_STRAT_AMMO, edits) == 1 &&
        edits[0].field == SMR_FIELD_SENTRY_CAPACITY && edits[0].operation == SMR_STRAT_OP_PERCENT &&
        edits[0].value == 23 && !edits[0].overridden);

    auto& fields = draft.At("super").At("field_overrides").At(laser).At("tracking");
    auto& duration = fields.At("payload.OrbitalAbility.duration");
    duration.At("operation") = hfjson::Value::MakeString("cap");
    duration.At("value") = hfjson::Value::MakeNumber(7, true);
    auto& damage = fields.At("damage.DamageInfo.standard_damage");
    damage.At("operation") = hfjson::Value::MakeString("set");
    damage.At("value") = hfjson::Value::MakeNumber(123, true);
    fields.At("damage.DamageInfo.durable_damage") = hfjson::Value{};
    CHECK(SaveEditableConfig(name, draft, error));
    SmrEnsureConfigFiles(mod);
    CHECK(!SmrConfigAttention()[0] && ReadEditableConfig(name, draft, error) &&
        draft.At("super").At("field_overrides").At(laser).At("tracking")
            .At("damage.DamageInfo.standard_damage").GetNumber("value") == 123 &&
        SmrLoadStratagemConfig(&tuning, detail, sizeof detail));
    CHECK(SmrStratagemFieldEdits(&tuning, laserIndex, kStratagemUpgrades[laserIndex].type,
        SMR_STRAT_LASER_TRACKING, edits) == 4);
    CHECK(edits[0].operation == SMR_STRAT_OP_CAP && edits[0].value == 7 && edits[0].overridden &&
        edits[1].operation == SMR_STRAT_OP_PERCENT && !edits[1].overridden &&
        edits[2].operation == SMR_STRAT_OP_SET && edits[2].value == 123 && edits[2].overridden &&
        edits[3].operation == SMR_STRAT_OP_PERCENT && !edits[3].overridden);

    auto invalid = draft;
    invalid.At("super").At("field_overrides").At(laser).At("tracking")
        .At("payload.OrbitalAbility.duration").At("operation") = hfjson::Value::MakeString("multiply");
    CHECK(!SaveEditableConfig(name, invalid, error) && error.find("Invalid stratagem field") != std::string::npos);
    invalid = draft;
    invalid.At("super").At("field_overrides").At(laser).At("tracking")
        .At("damage.DamageInfo.standard_damage").At("value") = hfjson::Value::MakeNumber(-1, true);
    CHECK(!SaveEditableConfig(name, invalid, error) && error.find("Invalid stratagem field") != std::string::npos);
    invalid = draft;
    invalid.At("super").At("field_overrides").At(laser).At("tracking").At("payload.Health.health") = hfjson::Value{};
    CHECK(!SaveEditableConfig(name, invalid, error) && error.find("Unknown stratagem field") != std::string::npos);
    invalid = draft;
    auto& duplicates = invalid.At("super").At("field_overrides").At(laser).At("tracking").members;
    duplicates.push_back(duplicates.front());
    const auto duplicateText = hfjson::Write(invalid);
    const SmrConfigInput duplicateInput = {duplicateText.c_str(), nullptr};
    CHECK(!SmrLoadStratagemConfig(&tuning, detail, sizeof detail, &duplicateInput) && strstr(detail, "Duplicate"));

    invalid = draft;
    auto& projectile = invalid.At("super").At("field_overrides").At("EXO-45 Patriot Exosuit").At("bolt_gun")
        .At("patriot.ProjectileWeapon.projectile");
    projectile.At("operation") = hfjson::Value::MakeString("percent");
    projectile.At("value") = hfjson::Value::MakeNumber(10, true);
    CHECK(!SaveEditableConfig(name, invalid, error) && error.find("Invalid stratagem field") != std::string::npos);
    invalid = draft;
    auto& uses = invalid.At("elite").At("field_overrides").At("Eagle Airstrike").At("extra_eagle_use")
        .At("settings.StratagemSettings.uses");
    uses.At("operation") = hfjson::Value::MakeString("add");
    uses.At("value") = hfjson::Value::MakeNumber(1.5, false);
    CHECK(!SaveEditableConfig(name, invalid, error) && error.find("Invalid stratagem field") != std::string::npos);

    auto& steady = draft.At("plus").At("effects").At(gatling).At("steady_spread");
    steady.At("orbital.aim_step_min") = hfjson::Value::MakeNumber(4, true);
    auto& minimum = draft.At("plus").At("field_overrides").At(gatling).At("steady_spread")
        .At("payload.Bombardment.aim_step_min");
    minimum.At("operation") = hfjson::Value::MakeString("set");
    minimum.At("value") = hfjson::Value::MakeNumber(0, true);
    CHECK(SaveEditableConfig(name, draft, error));
    minimum.At("value") = hfjson::Value::MakeNumber(1, true);
    CHECK(!SaveEditableConfig(name, draft, error) && error.find("aim_step_min must not exceed") != std::string::npos);

    CHECK(ReadDefaultConfig(name, draft, error));
    CHECK(SaveEditableConfig(name, draft, error));
    char captured[SMR_CONFIG_SHARE_BYTES + 1] = {};
    const SmrConfigInput capture = {nullptr, captured};
    CHECK(SmrLoadStratagemConfig(&tuning, detail, sizeof detail, &capture) &&
        captured[0] && strlen(captured) < SMR_CONFIG_SHARE_BYTES);
    const SmrConfigInput shared = {captured, nullptr};
    CHECK(SmrLoadStratagemConfig(&tuning, detail, sizeof detail, &shared));
    unsigned count = 0;
    constexpr const char* tiers[] = {"plus", "elite", "super"};
    for (size_t row = 0; row < STRATAGEM_UPGRADE_COUNT; ++row)
        for (size_t tier = 0; tier < SMR_TIER_COUNT; ++tier)
            for (int effect = kStratagemUpgrades[row].first[tier]; effect &&
                effect <= kStratagemUpgrades[row].last[tier]; ++effect)
            {
                const auto n = SmrStratagemFieldEdits(&tuning, row, kStratagemUpgrades[row].type,
                    static_cast<SmrStratagemEffect>(effect), edits);
                for (size_t i = 0; i < n; ++i)
                {
                    const auto* spec = SmrStratagemFieldSpecAt(edits[i].field);
                    auto& field = draft.At(tiers[tier]).At("field_overrides").At(kStratagemUpgrades[row].name)
                        .At(kStratagemEffectKeys[effect]).At(spec->path);
                    field.At("operation") = hfjson::Value::MakeString(spec->reference ? "set" : "percent");
                    field.At("value") = hfjson::Value::MakeNumber(spec->reference ? 202 : 12.5, spec->reference != 0);
                    ++count;
                }
            }
    CHECK(count <= SMR_MAX_STRATAGEM_FIELD_OVERRIDES && count > 50);
    CHECK(SaveEditableConfig(name, draft, error));
    CHECK(SmrLoadStratagemConfig(&tuning, detail, sizeof detail, &capture) && captured[0] &&
        strlen(captured) < SMR_CONFIG_SHARE_BYTES && tuning.field_override_count == count);
    SmrStratagemTuning sharedTuning;
    CHECK(SmrLoadStratagemConfig(&sharedTuning, detail, sizeof detail, &shared) &&
        sharedTuning.field_override_count == count);
    for (unsigned i = 0; i < count; ++i)
    {
        const auto& local = tuning.field_overrides[i];
        const auto& remote = sharedTuning.field_overrides[i];
        CHECK(local.row == remote.row && local.effect == remote.effect && local.field == remote.field &&
            local.operation == remote.operation && local.value == remote.value);
    }
    printf("PASS stratagem field config: migration, validation, %u overrides, shared snapshot %zu bytes.\n",
        count, strlen(captured));
    CHECK(SaveEditableConfig(name, original, error));
}

int main(int argc, char** argv)
{
    size_t expected = 0;
    while (ConfigFileName(expected)) ++expected;
    CHECK(static_cast<size_t>(argc) == expected + 1);
    const std::wstring folder = TestFolder();
    CHECK(SetEnvironmentVariableW(L"LOCALAPPDATA", folder.c_str()));
    const std::wstring userData = folder + L"\\SpendMyResources";
    const std::wstring catalog_path = userData + L"\\modded-content.json";
    const std::wstring price_path = userData + L"\\prices.json";
    const std::wstring reward_path = userData + L"\\kill-rewards.json";
    const std::wstring mod_path = folder + L"\\spend-my-resources.json";
    HfApi api = {};
    api.log = Log;
    api.mod_folder = ModFolder;
    api.mods = Mods;
    api.content = Content;
    api.find = Find;
    HfMod mod = {&api};
    std::vector<std::wstring> blueprints;
    for (int i = 1; i < argc; ++i) blueprints.push_back(hfjson::Wide(argv[i]));
    CheckSeeding(&mod, folder, userData, blueprints);
    puts("PASS config migration: installation ignored, added and removed fields, custom values, backups, invalid data recovery.");
    CheckEditorSaves(userData);
    CheckOptionPrices(&mod, userData);
    CheckStratagemSettings(&mod, userData);
    CheckJumpPackSettings(&mod, userData);
    CheckHoverPackSettings(&mod, userData);
    CheckStratagemFieldSettings(&mod, userData);
    puts("PASS upgrade config: per-option prices and effects, migration, inheritance, and invalid overrides.");

    WriteFile(catalog_path, "{\"author.test-pack\":{\"enemies\":{\"brute\":25},\"weapons\":{\"rifle\":750},"
        "\"stratagems\":{\"gunship\":1500}},\"author.missing\":{\"weapons\":{\"ghost\":500}}}");
    WriteFile(price_path, "{\"author.test-pack:rifle\":900}");
    WriteFile(reward_path, "{\"author.test-pack:brute\":45}");
    WriteFile(mod_path, "{\"enemies\":{\"brute\":35},\"weapons\":{\"rifle\":850}}");
    char result[256] = {};
    AccessItem items[SMR_MAX_RESTRICTED_ITEMS] = {};
    const char* keys[SMR_MAX_RESTRICTED_ITEMS] = {};
    for (size_t i = 0; i < SMR_BUILTIN_PRICE_COUNT; ++i) keys[i] = "vanilla";
    size_t item_count = SMR_BUILTIN_PRICE_COUNT;
    SmrModdedEnemy enemies[SMR_MAX_MODDED_ENEMIES] = {};
    size_t enemy_count = 0;
    unsigned declaredPrices[SMR_MAX_RESTRICTED_ITEMS] = {}, declaredRewards[SMR_MAX_MODDED_ENEMIES] = {};
    CHECK(SmrLoadModdedContent(&mod, items, keys, &item_count, declaredPrices, enemies, &enemy_count,
        declaredRewards, nullptr, 0, result, sizeof result));
    CHECK(item_count >= SMR_BUILTIN_PRICE_COUNT + 2 && enemy_count == 1);
    CHECK(!strcmp(keys[SMR_BUILTIN_PRICE_COUNT], kWeapon) &&
        items[SMR_BUILTIN_PRICE_COUNT].kind == PRICE_WEAPON &&
        items[SMR_BUILTIN_PRICE_COUNT].id == UINT32_C(0xF0000001) &&
        items[SMR_BUILTIN_PRICE_COUNT].requisition == 900);
    CHECK(!strcmp(keys[SMR_BUILTIN_PRICE_COUNT + 1], kStratagem) &&
        items[SMR_BUILTIN_PRICE_COUNT + 1].kind == PRICE_STRATAGEM &&
        items[SMR_BUILTIN_PRICE_COUNT + 1].requisition == 1500);
    CHECK(enemies[0].resource == UINT64_C(0x12345678) && !strcmp(enemies[0].key, kEnemy) &&
        enemies[0].value == 45);

    WriteFile(price_path, "{\"author.test-pack:gunship\":1700}");
    WriteFile(reward_path, "{\"default\":8}");
    const char* enemyKeys[] = {"Hive Lord", enemies[0].key};
    const char* enemyTitles[] = {enemies[0].name};
    unsigned liveRewards[] = {0, declaredRewards[0]};
    CHECK(SmrLoadLiveValues(1, keys + SMR_BUILTIN_PRICE_COUNT, declaredPrices + SMR_BUILTIN_PRICE_COUNT, 2, 0,
        nullptr, result, sizeof result));
    CHECK(declaredPrices[SMR_BUILTIN_PRICE_COUNT] == 850 && declaredPrices[SMR_BUILTIN_PRICE_COUNT + 1] == 1700);
    CHECK(SmrLoadLiveValues(0, enemyKeys, liveRewards, 2, 1, enemyTitles, result, sizeof result));
    CHECK(liveRewards[0] == 8 && liveRewards[1] == 35);
    WriteFile(reward_path, "{\"author.test-pack:brute-title\":60}");
    CHECK(SmrLoadLiveValues(0, enemyKeys, liveRewards, 2, 1, enemyTitles, result, sizeof result));
    CHECK(liveRewards[0] == 1 && liveRewards[1] == 60);

    CHECK(DeleteFileW(catalog_path.c_str()));
    CHECK(CreateDirectoryW(catalog_path.c_str(), nullptr));
    logText.clear();
    SmrEnsureConfigFiles(&mod);
    CHECK(logText.find("modded-content.json") != std::string::npos && SmrConfigAttention()[0]);
    CHECK(RemoveDirectoryW(catalog_path.c_str()));
    for (const auto& source : blueprints)
    {
        const auto name = source.substr(source.find_last_of(L'\\') + 1);
        if (name != L"modded-content.json") CHECK(DeleteFileW((userData + L"\\" + name).c_str()));
    }
    CHECK(RemoveDirectoryW(userData.c_str()));
    CHECK(DeleteFileW(mod_path.c_str()));
    CHECK(RemoveDirectoryW(folder.c_str()));
    puts("PASS modded content: identity resolution, missing mods, layered mod and player overrides.");
    return 0;
}
