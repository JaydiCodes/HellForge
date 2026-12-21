#include <cstdio>
#include "../text/diagnostics.h"
#include <cstring>
#include <set>
#include "config_path.h"
#include "equipment_config.h"
#include "../shop/shop.h"
#include "json.h"

static const struct { const char* name; const char* contents; } blueprints[] = {
#include "smr_config_blueprints.inc"
};

const char* ConfigFileName(size_t index)
{
    return index < sizeof blueprints / sizeof blueprints[0] ? blueprints[index].name : nullptr;
}

std::wstring ConfigPath(const wchar_t* filename, char* result, size_t size)
{
    const auto folder = SmrUserDataFolder();
    if (folder.empty())
    {
        snprintf(result, size, SMR_TEXT_NO_USER_DATA);
        return {};
    }
    return folder + L"\\" + filename;
}

static std::string configAttention;

extern "C" const char* SmrConfigAttention(void) { return configAttention.c_str(); }
extern "C" void SmrAcknowledgeConfigAttention(void) { configAttention.clear(); }

static void Attention(HfMod* mod, const char* name, const std::string& detail)
{
    HF_API(mod)->log(mod, "Configuration %s: %s", name, detail.c_str());
    configAttention += std::string(name) + ": " + detail + "\n";
}

static bool UniqueKeys(const hfjson::Value& value)
{
    std::set<std::string> seen;
    for (const auto& member : value.members)
        if (!seen.insert(member.first).second || !UniqueKeys(member.second)) return false;
    for (const auto& item : value.items)
        if (!UniqueKeys(item)) return false;
    return true;
}

std::string CompactConfig(const std::string& text)
{
    std::string compact;
    compact.reserve(text.size());
    bool quoted = false, escaped = false;
    for (const char c : text)
    {
        if (quoted || (c != ' ' && c != '\t' && c != '\n' && c != '\r')) compact += c;
        if (!escaped && c == '"') quoted = !quoted;
        escaped = quoted && !escaped && c == '\\';
    }
    return compact;
}

static void RemoveInheritedStratagemValues(hfjson::Value& object, bool sampleCosts)
{
    for (auto it = object.members.begin(); it != object.members.end();)
    {
        auto& value = it->second;
        if (value.kind == hfjson::Value::Object) RemoveInheritedStratagemValues(value, sampleCosts);
        if (value.IsNull() || (sampleCosts && value.kind == hfjson::Value::Number && value.text == "-1") ||
            (value.kind == hfjson::Value::Object && value.members.empty()))
            it = object.members.erase(it);
        else ++it;
    }
}

bool CompactStratagemConfig(const std::string& text, std::string& compact)
{
    hfjson::Value document;
    std::string why;
    if (!hfjson::Parse(text, &document, &why) || document.kind != hfjson::Value::Object) return false;
    for (const char* tier : {"plus", "elite", "super"})
    {
        auto* section = document.Find(tier);
        if (!section || section->kind != hfjson::Value::Object) return false;
        for (const char* key : {"effects", "sample_costs", "field_overrides"})
        {
            auto* values = section->Find(key);
            if (!values) continue;
            if (values->kind != hfjson::Value::Object) return false;
            RemoveInheritedStratagemValues(*values, !strcmp(key, "sample_costs"));
            if (values->members.empty()) section->Erase(key);
        }
    }
    compact = CompactConfig(hfjson::Write(document));
    return true;
}

static bool ReadConfigObject(const std::string& text, hfjson::Value& document, std::string& error)
{
    if (!hfjson::Parse(text, &document, &error)) return false;
    if (document.kind == hfjson::Value::Object && UniqueKeys(document)) return true;
    error = SMR_TEXT_EXPECTED_UNIQUE_SETTINGS;
    return false;
}

bool ReadDefaultConfig(const char* name, hfjson::Value& document, std::string& error)
{
    for (const auto& file : blueprints)
        if (!strcmp(name, file.name))
        {
            if (ReadConfigObject(file.contents, document, error)) return true;
            error = SMR_TEXT_EMBEDDED_DEFAULTS_UNREADABLE + error;
            return false;
        }
    error = SMR_TEXT_NO_EMBEDDED_DEFAULTS;
    return false;
}

bool ReadEditableConfig(const char* name, hfjson::Value& document, std::string& error)
{
    char detail[256];
    const auto path = ConfigPath(hfjson::Wide(name).c_str(), detail, sizeof detail);
    if (path.empty())
    {
        error = detail;
        return false;
    }
    std::string text;
    if (!hfjson::ReadFile(path, &text, &error))
    {
        error = std::string(name) + " " + error + ".";
        return false;
    }
    return ReadConfigObject(text, document, error);
}

bool SaveEditableConfig(const char* name, const hfjson::Value& document, std::string& error)
{
    char detail[256];
    const auto path = ConfigPath(hfjson::Wide(name).c_str(), detail, sizeof detail);
    if (path.empty())
    {
        error = detail;
        return false;
    }
    const std::string text = hfjson::Write(document);
    hfjson::Value parsed;
    if (!ReadConfigObject(text, parsed, error)) return false;

    // Validate the exact bytes with the startup readers before replacing the working file.
    const auto staging = path + L"." + std::to_wstring(GetCurrentProcessId()) + L".edit";
    if (!hfjson::WriteAtomically(staging, text))
    {
        error = SMR_TEXT_TEMP_SETTINGS_UNWRITABLE;
        return false;
    }
    if (!ValidateConfigFile(name, staging, detail, sizeof detail, true))
        error = detail;
    else if (MoveFileExW(staging.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        return true;
    else
        error = SMR_TEXT_SETTINGS_REPLACE_ERROR + std::to_string(GetLastError()) + ").";
    if (!DeleteFileW(staging.c_str())) error += SMR_TEXT_TEMP_SETTINGS_REMOVE_ERROR;
    return false;
}

static bool Extensible(const char* name, const std::string& key)
{
    if (strstr(name, "-upgrades.json"))
        for (const char* currency : {"requisition", "common_samples", "rare_samples", "super_samples", "forge_credits"})
            if (key == currency) return true;
    return !strcmp(name, "modded-content.json") || (!strcmp(name, "kill-rewards.json") && KnownKillReward(key)) ||
        (!strcmp(name, "prices.json") && KnownPriceOverride(key));
}

static bool MergeConfig(hfjson::Value& defaults, const hfjson::Value& existing, const char* name, bool& removed)
{
    // An inherited number can have a numeric shipped default. The file validator checks where null is legal.
    if (defaults.kind != existing.kind &&
        !(defaults.IsNull() && existing.kind == hfjson::Value::Number) &&
        !(existing.IsNull() && defaults.kind == hfjson::Value::Number))
        return false;
    if (defaults.kind != hfjson::Value::Object)
    {
        defaults = existing;
        return true;
    }
    for (const auto& member : existing.members)
    {
        if (auto* target = defaults.Find(member.first))
        {
            if (!strcmp(name, "stratagem-upgrades.json") && member.first == "field_overrides" &&
                target->kind == hfjson::Value::Object && member.second.kind == hfjson::Value::Object)
                *target = member.second;
            else if (!MergeConfig(*target, member.second, name, removed)) return false;
        }
        else if (Extensible(name, member.first))
            defaults.members.push_back(member);
        else removed = true;
    }
    return true;
}

static bool BackupConfig(HfMod* mod, const std::wstring& path, const char* name, const std::string& reason)
{
    for (unsigned i = 0; i < 1000; ++i)
    {
        const auto suffix = L".backup" + (i ? L"." + std::to_wstring(i) : std::wstring());
        if (CopyFileW(path.c_str(), (path + suffix).c_str(), TRUE))
        {
            Attention(mod, name, reason + SMR_TEXT_BACKUP_SAVED + name + ".backup" +
                (i ? "." + std::to_string(i) : "") + SMR_TEXT_BACKUP_REVIEW);
            return true;
        }
        const DWORD error = GetLastError();
        if (error != ERROR_FILE_EXISTS && error != ERROR_ALREADY_EXISTS)
        {
            Attention(mod, name, SMR_TEXT_BACKUP_ERROR + std::to_string(error) +
                SMR_TEXT_BACKUP_ERROR_SUFFIX);
            return false;
        }
    }
    Attention(mod, name, SMR_TEXT_BACKUP_NAMES_EXHAUSTED);
    return false;
}

static void SeedConfig(HfMod* mod, const std::wstring& folder, const char* name, const char* blueprint)
{
    const auto path = folder + L"\\" + hfjson::Wide(name);
    std::string text, why;
    const bool exists = hfjson::ReadFile(path, &text, &why);
    if (!exists && why != "is missing")
    {
        Attention(mod, name, SMR_TEXT_UNREADABLE_FILE + why + SMR_TEXT_ORIGINAL_UNTOUCHED);
        return;
    }
    hfjson::Value defaults, existing;
    if (!hfjson::Parse(blueprint, &defaults, &why))
    {
        Attention(mod, name, SMR_TEXT_INVALID_BLUEPRINT + why);
        return;
    }
    auto merged = defaults;
    bool removed = false;
    const bool equipment = !strcmp(name, kEquipmentFile);
    const bool readable = exists && hfjson::Parse(text, &existing, &why) && UniqueKeys(existing);
    const auto original = readable && equipment ? hfjson::Write(existing) : std::string();
    bool recovered = exists && (!readable ||
        (equipment && !MigrateEquipment(existing, defaults, removed)) ||
        !MergeConfig(merged, existing, name, removed));
    if (recovered) merged = defaults;
    const auto staging = path + L"." + std::to_wstring(GetCurrentProcessId()) + L".seed";
    char detail[256] = {};
    std::string contents = exists && !recovered ? hfjson::Write(merged) : blueprint;
    if (!hfjson::WriteAtomically(staging, contents))
    {
        Attention(mod, name, SMR_TEXT_WORKING_CONFIG_UNWRITABLE);
        return;
    }
    if (!ValidateConfigFile(name, staging, detail, sizeof detail, true) && exists && !recovered)
    {
        recovered = true;
        contents = blueprint;
        if (!hfjson::WriteAtomically(staging, contents))
        {
            Attention(mod, name, SMR_TEXT_RECOVERY_DEFAULTS_UNWRITABLE);
            if (!DeleteFileW(staging.c_str())) Attention(mod, name, SMR_TEXT_STAGING_REMOVE_ERROR);
            return;
        }
    }
    if (!ValidateConfigFile(name, staging, detail, sizeof detail, true))
        Attention(mod, name, std::string(SMR_TEXT_WORKING_CONFIG_INVALID) + detail);
    else if (!(exists && (recovered || removed)) ||
        BackupConfig(mod, path, name, recovered ? SMR_TEXT_SETTINGS_MERGE_FAILED :
            SMR_TEXT_SETTINGS_OBSOLETE_FIELDS))
    {
        // Avoid rewriting unchanged user files, including their formatting and timestamps.
        const bool unchanged = exists && !recovered && !removed &&
            (equipment ? original : hfjson::Write(existing)) == hfjson::Write(merged);
        if (!unchanged && !MoveFileExW(staging.c_str(), path.c_str(),
                MOVEFILE_WRITE_THROUGH | (exists ? MOVEFILE_REPLACE_EXISTING : 0)))
            Attention(mod, name, SMR_TEXT_WORKING_CONFIG_INSTALL_ERROR +
                std::to_string(GetLastError()) + ").");
    }
    if (GetFileAttributesW(staging.c_str()) != INVALID_FILE_ATTRIBUTES && !DeleteFileW(staging.c_str()))
        Attention(mod, name, SMR_TEXT_STAGING_REMOVE_ERROR);
}

extern "C" void SmrEnsureConfigFiles(HfMod* mod)
{
    configAttention.clear();
    const auto folder = SmrUserDataFolder();
    if (folder.empty() || (!CreateDirectoryW(folder.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS))
    {
        Attention(mod, "settings", SMR_TEXT_CONFIG_FOLDER_UNAVAILABLE);
        return;
    }
    for (const auto& file : blueprints) SeedConfig(mod, folder, file.name, file.contents);
}
