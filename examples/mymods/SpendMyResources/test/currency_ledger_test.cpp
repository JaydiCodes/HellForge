#include "../src/currency/currency_ledger.cpp"
#include "../src/shop/upgrade_loadouts.cpp"

#define CHECK(test) do { if (!(test)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #test); exit(1); } } while (0)

static std::string Utf8Path(const std::wstring& path)
{
    char bytes[MAX_PATH * 3];
    CHECK(WideCharToMultiByte(CP_UTF8, 0, path.c_str(), -1, bytes, sizeof bytes, nullptr, nullptr));
    return bytes;
}

static void SetProfile(const std::wstring& ready, const std::wstring& profile)
{
    hfjson::Value document;
    document.kind = hfjson::Value::Object;
    document.At("profile") = hfjson::Value::MakeString(Utf8Path(profile));
    CHECK(hfjson::WriteAtomically(ready, hfjson::Write(document)));
}

static void CheckWallet(const SmrWallet& actual, const SmrWallet& expected)
{
    for (size_t i = 0; i < CURRENCY_COUNT; ++i) CHECK(actual.amount[i] == expected.amount[i]);
}

static void CheckLoadoutStore(const std::string& logs, const std::string& sandboxLogs,
    const std::wstring& ready, const std::wstring& root)
{
    using namespace editorapp;
    using namespace hfjson;
    const auto profile = root + L"\\profil\u00e9.json";
    SetProfile(ready, profile);
    UpgradeLoadoutStore store;
    std::string error, text;
    CHECK(LoadUpgradeLoadouts(logs.c_str(), store, error) && store.loadouts.empty());
    UpgradeLoadout loadout;
    loadout.name = "Mixed equipment";
    loadout.destroyer = SMR_UPGRADE_EXTRA_SLOT;
    loadout.extra = 150;
    loadout.extraStable = 0x1234;
    loadout.helldiver[SMR_TIER_PLUS] = SMR_PERK_GRENADE_KIT;
    loadout.equipment.push_back({123, SMR_TIER_SUPER, "fixture-choice"});
    loadout.stratagems.push_back({5, SMR_TIER_ELITE, SMR_STRAT_EAGLE_USE});
    loadout.stratagems.push_back({HF_STRATAGEM_LIFT850_JUMP_PACK, SMR_TIER_ELITE, SMR_STRAT_JUMP_RAPID});
    loadout.stratagems.push_back({HF_STRATAGEM_LIFT850_JUMP_PACK, SMR_TIER_SUPER, SMR_STRAT_JUMP_ASSAULT});
    loadout.stratagems.push_back({HF_STRATAGEM_ORBITAL_GATLING_BARRAGE, SMR_TIER_SUPER, SMR_STRAT_GATLING_CHAFF});
    loadout.stratagems.push_back({HF_STRATAGEM_LIFT860_HOVER_PACK, SMR_TIER_PLUS, SMR_STRAT_HOVER_HEAVY});
    loadout.stratagems.push_back({HF_STRATAGEM_LIFT860_HOVER_PACK, SMR_TIER_SUPER, SMR_STRAT_HOVER_ENGINE});
    store.loadouts.push_back(loadout);
    store.defaultName = loadout.name;
    CHECK(SaveUpgradeLoadouts(store, error));
    const std::wstring first = store.path;

    UpgradeLoadoutStore reloaded;
    CHECK(LoadUpgradeLoadouts(sandboxLogs.c_str(), reloaded, error) && reloaded.path == first &&
        reloaded.defaultName == loadout.name && reloaded.loadouts.size() == 1);
    const auto& saved = reloaded.loadouts[0];
    CHECK(saved.destroyer == SMR_UPGRADE_EXTRA_SLOT && saved.extra == 150 && saved.extraStable == 0x1234 &&
        saved.helldiver[SMR_TIER_PLUS] == SMR_PERK_GRENADE_KIT && saved.equipment.size() == 1 &&
        saved.equipment[0].item == 123 && saved.equipment[0].tier == SMR_TIER_SUPER &&
        saved.equipment[0].choice == "fixture-choice" && saved.stratagems.size() == 6 &&
        saved.stratagems[0].type == 5 && saved.stratagems[0].effect == SMR_STRAT_EAGLE_USE &&
        saved.stratagems[1].effect == SMR_STRAT_JUMP_RAPID && saved.stratagems[2].effect == SMR_STRAT_JUMP_ASSAULT &&
        saved.stratagems[3].type == HF_STRATAGEM_ORBITAL_GATLING_BARRAGE &&
        saved.stratagems[3].effect == SMR_STRAT_GATLING_CHAFF &&
        saved.stratagems[4].type == HF_STRATAGEM_LIFT860_HOVER_PACK &&
        saved.stratagems[4].effect == SMR_STRAT_HOVER_HEAVY && saved.stratagems[5].effect == SMR_STRAT_HOVER_ENGINE);
    reloaded.loadouts[0].stratagems[1].effect = SMR_STRAT_JUMP_RANGE;
    CHECK(SaveUpgradeLoadouts(reloaded, error) && LoadUpgradeLoadouts(logs.c_str(), reloaded, error) &&
        reloaded.loadouts[0].stratagems[1].effect == SMR_STRAT_JUMP_RANGE);
    reloaded.loadouts[0].stratagems[3].effect = SMR_STRAT_GATLING_HEAVY;
    CHECK(SaveUpgradeLoadouts(reloaded, error) && LoadUpgradeLoadouts(logs.c_str(), reloaded, error) &&
        reloaded.loadouts[0].stratagems[3].effect == SMR_STRAT_GATLING_HEAVY);
    std::string heavyText, heavyWhy;
    Value heavyDocument;
    CHECK(ReadFile(first, &heavyText) && Parse(heavyText, &heavyDocument, &heavyWhy) &&
        heavyDocument.At("loadouts").items[0].At("stratagems").items[3].GetString("effect") == "gatling_heavy");
    reloaded.loadouts[0].stratagems[3].effect = SMR_STRAT_GATLING_CHAFF;
    reloaded.loadouts[0].stratagems[4].effect = SMR_STRAT_HOVER_LIGHT;
    CHECK(SaveUpgradeLoadouts(reloaded, error) && LoadUpgradeLoadouts(logs.c_str(), reloaded, error) &&
        reloaded.loadouts[0].stratagems[4].effect == SMR_STRAT_HOVER_LIGHT &&
        reloaded.loadouts[0].stratagems[5].effect == SMR_STRAT_HOVER_ENGINE);
    CHECK(SaveUpgradeLoadouts(reloaded, error));
    reloaded.defaultName.clear();
    CHECK(SaveUpgradeLoadouts(reloaded, error) && LoadUpgradeLoadouts(logs.c_str(), reloaded, error) &&
        reloaded.defaultName.empty());
    reloaded.defaultName = loadout.name;
    CHECK(SaveUpgradeLoadouts(reloaded, error));

    SetProfile(ready, root + L"\\second-profile.json");
    UpgradeLoadoutStore other;
    CHECK(LoadUpgradeLoadouts(logs.c_str(), other, error) && other.path != first && other.loadouts.empty());
    other.loadouts.push_back(UpgradeLoadout{});
    other.loadouts[0].name = "Second profile";
    CHECK(SaveUpgradeLoadouts(other, error));
    SetProfile(ready, profile);
    CHECK(LoadUpgradeLoadouts(logs.c_str(), reloaded, error) && reloaded.defaultName == loadout.name);

    std::string valid, why;
    Value document;
    CHECK(ReadFile(first, &valid) && Parse(valid, &document, &why) &&
        document.At("loadouts").items[0].At("stratagems").items[3].GetString("effect") == "gatling_chaff");
    for (int test = 0; test < 7; ++test)
    {
        Value bad = document;
        auto& row = bad.At("loadouts").items[0];
        if (test == 0) bad.At("version") = Value::MakeNumber(2, true);
        else if (test == 1) bad.At("profile") = Value::MakeString("another profile");
        else if (test == 2) bad.At("default") = Value::MakeString("missing");
        else if (test == 3) row.At("destroyer") = Value::MakeString("unknown");
        else if (test == 4) row.At("equipment").items[0].At("tier") = Value::MakeString("unknown");
        else if (test == 5) row.At("stratagems").items[0].At("effect") = Value::MakeString("unknown");
        else bad.At("loadouts").items.push_back(row);
        const auto invalid = Write(bad);
        CHECK(WriteAtomically(first, invalid));
        CHECK(!LoadUpgradeLoadouts(logs.c_str(), reloaded, error) && !error.empty() &&
            reloaded.loadouts.size() == 1 && reloaded.defaultName == loadout.name);
        CHECK(ReadFile(first, &text) && text == invalid);
    }
    CHECK(WriteAtomically(first, valid));
    for (int test = 0; test < 4; ++test)
    {
        auto bad = store;
        if (test == 0) bad.loadouts[0].destroyer = static_cast<SmrUpgrade>(SMR_UPGRADE_COUNT);
        else if (test == 1) bad.loadouts[0].helldiver[0] = static_cast<SmrHelldiverPerk>(SMR_PERK_COUNT);
        else if (test == 2) bad.loadouts[0].equipment[0].tier = static_cast<SmrHelldiverTier>(-1);
        else bad.loadouts[0].stratagems[0].effect = static_cast<SmrStratagemEffect>(SMR_STRAT_EFFECT_COUNT);
        CHECK(!SaveUpgradeLoadouts(bad, error) && !error.empty());
        CHECK(ReadFile(first, &text) && text == valid);
    }
    HANDLE locked = CreateFileW(first.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    CHECK(locked != INVALID_HANDLE_VALUE);
    CHECK(!SaveUpgradeLoadouts(store, error) && CloseHandle(locked));
    CHECK(ReadFile(first, &text) && text == valid);
    CHECK(DeleteFileW(first.c_str()) && DeleteFileW(other.path.c_str()));
    puts("PASS upgrade loadouts: profile isolation, defaults, round trip, invalid data and atomic save.");
}

int main()
{
    using namespace hfjson;
    wchar_t temp[MAX_PATH];
    CHECK(GetTempPathW(MAX_PATH, temp));
    const std::wstring root = std::wstring(temp) + L"smr-wallet-test-" + std::to_wstring(GetCurrentProcessId());
    const std::wstring backend = root + L"\\backend", game = root + L"\\game", local = root + L"\\Local";
    const std::wstring ready = backend + L"\\ready.json", profile = root + L"\\profil\u00e9.json";
    for (const auto& folder : {root, backend, game, local}) CHECK(CreateDirectoryW(folder.c_str(), nullptr));
    CHECK(SetEnvironmentVariableW(L"LOCALAPPDATA", local.c_str()));
    const std::string logs = Utf8Path(root), sandboxLogs = Utf8Path(game);
    const std::string original = R"({"inventory":{"items":[{"mixId":3608481516,"amount":50000}]}})";
    CHECK(WriteAtomically(profile, original));
    SetProfile(ready, profile);

    char detail[192];
    const SmrWallet initial = {{50000, 100, 50, 20, 100}};
    const SmrWallet updated = {{10000, 500, 51, 19, 110}};
    SmrWallet saved;
    CHECK(SmrOpenLedger(logs.c_str(), &initial, &saved, detail, sizeof detail));
    CheckWallet(saved, initial);
    const std::wstring first = ledgerPath;
    CHECK(first.find(local + L"\\SpendMyResources\\wallet-") == 0);
    CHECK(SmrWriteLedger(&updated, detail, sizeof detail));
    std::string text;
    CHECK(ReadFile(profile, &text) && text == original);

    // A different backend balance and the sandbox's logs-folder layout do not change the saved wallet.
    const SmrWallet backendAfter = {{50000, 500, 51, 20, 110}};
    for (int i = 0; i < 2; ++i)
    {
        CHECK(SmrOpenLedger(sandboxLogs.c_str(), &backendAfter, &saved, detail, sizeof detail));
        CheckWallet(saved, updated);
    }
    SetProfile(ready, root + L"\\second-profile.json");
    CHECK(SmrOpenLedger(logs.c_str(), &initial, &saved, detail, sizeof detail));
    CheckWallet(saved, initial);
    const std::wstring second = ledgerPath;
    CHECK(first != second);
    SetProfile(ready, profile);
    CHECK(SmrOpenLedger(logs.c_str(), &initial, &saved, detail, sizeof detail));
    CheckWallet(saved, updated);

    std::string valid, why;
    Value document;
    CHECK(ReadFile(first, &valid) && Parse(valid, &document, &why));
    const std::string req = std::to_string(kCurrencies[0].id);
    for (int test = 0; test < 6; ++test)
    {
        Value bad = document;
        if (test == 0) bad.At("version") = Value::MakeNumber(2, true);
        else if (test == 1) bad.At("profile") = Value::MakeString("wrong profile");
        else if (test == 2) bad.At("balances").Erase(req);
        else if (test == 3) bad.At("balances").At(req) = Value::MakeNumber(-1, true);
        else if (test == 4) bad.At("balances").At(req) = Value::MakeNumber(4294967296.0, true);
        else bad.At("balances").At(req) = Value::MakeNumber(1.5, false);
        const std::string invalid = Write(bad);
        CHECK(WriteAtomically(first, invalid));
        CHECK(!SmrOpenLedger(logs.c_str(), &initial, &saved, detail, sizeof detail));
        CHECK(!SmrWriteLedger(&initial, detail, sizeof detail));
        CHECK(ReadFile(first, &text) && text == invalid);
    }
    CHECK(WriteAtomically(first, valid));
    CHECK(SmrOpenLedger(logs.c_str(), &initial, &saved, detail, sizeof detail));
    HANDLE locked = CreateFileW(first.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    CHECK(locked != INVALID_HANDLE_VALUE);
    CHECK(!SmrWriteLedger(&initial, detail, sizeof detail));
    CHECK(CloseHandle(locked));
    CHECK(ReadFile(first, &text) && text == valid);
    CHECK(ReadFile(profile, &text) && text == original);

    CheckLoadoutStore(logs, sandboxLogs, ready, root);
    for (const auto& path : {ready, profile, first, second}) CHECK(DeleteFileW(path.c_str()));
    for (const auto& folder : {SmrUserDataFolder(), local, game, backend, root}) CHECK(RemoveDirectoryW(folder.c_str()));
    puts("PASS currency ledger: seed, reopen, sandbox path, per-profile isolation, invalid data refused, atomic save failure, profile unchanged");
}
