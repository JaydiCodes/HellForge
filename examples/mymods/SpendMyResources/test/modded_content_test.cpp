#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cstdio>
#include <cstdarg>
#include <cstdlib>
#include <cstring>
#include <string>
#include "../src/shop/shop.h"
#include "../src/config/config_path.h"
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
    WriteFile(rewards, "{\"author.test-pack:brute\":12,\"retired_enemy\":99}");
    SmrEnsureConfigFiles(mod);
    CHECK(hfjson::ReadFile(prices, &actual) && hfjson::Parse(actual, &merged, &why));
    CHECK(merged.GetNumber("R-36 Eruptor") == 123 && merged.GetNumber(kWeapon) == 456);
    CHECK(hfjson::ReadFile(catalog, &actual) && actual.find("\"rifle\"") != std::string::npos);
    CHECK(hfjson::ReadFile(rewards, &actual) && hfjson::Parse(actual, &merged, &why));
    CHECK(merged.GetNumber(kEnemy) == 12 && !merged.Find("retired_enemy"));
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
    HANDLE locked = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    CHECK(locked != INVALID_HANDLE_VALUE);
    CHECK(!SaveEditableConfig(name, draft, error) && error.find("Cannot replace") != std::string::npos);
    CHECK(CloseHandle(locked));
    CHECK(hfjson::ReadFile(path, &actual) && actual == original);
    CHECK(SaveEditableConfig(name, draft, error) && ReadEditableConfig(name, draft, error));
    CHECK(draft.GetNumber(kEnemy) == 25);
}

int main(int argc, char** argv)
{
    CHECK(argc == 8);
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
    CHECK(item_count == SMR_BUILTIN_PRICE_COUNT + 2 && enemy_count == 1);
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
    WriteFile(reward_path, "{}");
    const char* enemyKeys[] = {enemies[0].key};
    const char* enemyTitles[] = {enemies[0].name};
    CHECK(SmrLoadLiveValues(1, keys + SMR_BUILTIN_PRICE_COUNT, declaredPrices + SMR_BUILTIN_PRICE_COUNT, 2, 0,
        nullptr, result, sizeof result));
    CHECK(declaredPrices[SMR_BUILTIN_PRICE_COUNT] == 850 && declaredPrices[SMR_BUILTIN_PRICE_COUNT + 1] == 1700);
    CHECK(SmrLoadLiveValues(0, enemyKeys, declaredRewards, enemy_count, 0, enemyTitles, result, sizeof result));
    CHECK(declaredRewards[0] == 35);
    WriteFile(reward_path, "{\"author.test-pack:brute-title\":60}");
    CHECK(SmrLoadLiveValues(0, enemyKeys, declaredRewards, enemy_count, 0, enemyTitles, result, sizeof result));
    CHECK(declaredRewards[0] == 60);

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
