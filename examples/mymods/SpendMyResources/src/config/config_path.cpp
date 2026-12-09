#include <cstdio>
#include <cstring>
#include <set>
#include "config_path.h"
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
        snprintf(result, size, "Cannot locate HellForge's game user data (LOCALAPPDATA).");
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

static bool ReadConfigObject(const std::string& text, hfjson::Value& document, std::string& error)
{
    if (!hfjson::Parse(text, &document, &error)) return false;
    if (document.kind == hfjson::Value::Object && UniqueKeys(document)) return true;
    error = "Expected an object with unique setting names.";
    return false;
}

bool ReadDefaultConfig(const char* name, hfjson::Value& document, std::string& error)
{
    for (const auto& file : blueprints)
        if (!strcmp(name, file.name))
        {
            if (ReadConfigObject(file.contents, document, error)) return true;
            error = "Cannot read the embedded defaults: " + error;
            return false;
        }
    error = "No embedded defaults for this file.";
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
        error = "Cannot write a temporary settings file.";
        return false;
    }
    if (!ValidateConfigFile(name, staging, detail, sizeof detail, true))
        error = detail;
    else if (MoveFileExW(staging.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        return true;
    else
        error = "Cannot replace the settings file (Windows error " + std::to_string(GetLastError()) + ").";
    if (!DeleteFileW(staging.c_str())) error += " Cannot remove the temporary settings file.";
    return false;
}

static bool Extensible(const char* name, const std::string& key)
{
    if (strstr(name, "-upgrades.json"))
        for (const char* currency : {"requisition", "common_samples", "rare_samples", "super_samples", "forge_credits"})
            if (key == currency) return true;
    return !strcmp(name, "modded-content.json") || (!strcmp(name, "kill-rewards.json") && KnownKillReward(key)) ||
        (!strcmp(name, "prices.json") && key.find_first_of(":/") != std::string::npos);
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
            if (!MergeConfig(*target, member.second, name, removed)) return false;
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
            Attention(mod, name, reason + " Original saved as " + name + ".backup" +
                (i ? "." + std::to_string(i) : "") + ". Review it after closing the game.");
            return true;
        }
        const DWORD error = GetLastError();
        if (error != ERROR_FILE_EXISTS && error != ERROR_ALREADY_EXISTS)
        {
            Attention(mod, name, "Backup failed (Windows error " + std::to_string(error) +
                "); original left untouched. This configuration requires attention.");
            return false;
        }
    }
    Attention(mod, name, "Backup names are exhausted; original left untouched.");
    return false;
}

static void SeedConfig(HfMod* mod, const std::wstring& folder, const char* name, const char* blueprint)
{
    const auto path = folder + L"\\" + hfjson::Wide(name);
    std::string text, why;
    const bool exists = hfjson::ReadFile(path, &text, &why);
    if (!exists && why != "is missing")
    {
        Attention(mod, name, "Cannot read the file: " + why + ". Original left untouched.");
        return;
    }
    hfjson::Value defaults, existing;
    if (!hfjson::Parse(blueprint, &defaults, &why))
    {
        Attention(mod, name, "The embedded blueprint is invalid: " + why);
        return;
    }
    auto merged = defaults;
    bool removed = false;
    bool recovered = exists && (!hfjson::Parse(text, &existing, &why) || !UniqueKeys(existing) ||
        !MergeConfig(merged, existing, name, removed));
    if (recovered) merged = defaults;
    const auto staging = path + L"." + std::to_wstring(GetCurrentProcessId()) + L".seed";
    char detail[256] = {};
    std::string contents = exists && !recovered ? hfjson::Write(merged) : blueprint;
    if (!hfjson::WriteAtomically(staging, contents))
    {
        Attention(mod, name, "Cannot write a working configuration; original left untouched.");
        return;
    }
    if (!ValidateConfigFile(name, staging, detail, sizeof detail, true) && exists && !recovered)
    {
        recovered = true;
        contents = blueprint;
        if (!hfjson::WriteAtomically(staging, contents))
        {
            Attention(mod, name, "Cannot write recovery defaults; original left untouched.");
            if (!DeleteFileW(staging.c_str())) Attention(mod, name, "Cannot remove the staging file.");
            return;
        }
    }
    if (!ValidateConfigFile(name, staging, detail, sizeof detail, true))
        Attention(mod, name, std::string("Cannot validate the working configuration: ") + detail);
    else if (!(exists && (recovered || removed)) ||
        BackupConfig(mod, path, name, recovered ? "Could not merge settings; recovery uses defaults." :
            "Obsolete fields require removal; compatible values kept."))
    {
        // Avoid rewriting unchanged user files, including their formatting and timestamps.
        const bool unchanged = exists && !recovered && !removed &&
            hfjson::Write(existing) == hfjson::Write(merged);
        if (!unchanged && !MoveFileExW(staging.c_str(), path.c_str(),
                MOVEFILE_WRITE_THROUGH | (exists ? MOVEFILE_REPLACE_EXISTING : 0)))
            Attention(mod, name, "Cannot install the working configuration (Windows error " +
                std::to_string(GetLastError()) + ").");
    }
    if (GetFileAttributesW(staging.c_str()) != INVALID_FILE_ATTRIBUTES && !DeleteFileW(staging.c_str()))
        Attention(mod, name, "Cannot remove the staging file.");
}

extern "C" void SmrEnsureConfigFiles(HfMod* mod)
{
    configAttention.clear();
    const auto folder = SmrUserDataFolder();
    if (folder.empty() || (!CreateDirectoryW(folder.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS))
    {
        Attention(mod, "settings", "Cannot open the configuration folder in HellForge's game user data.");
        return;
    }
    for (const auto& file : blueprints) SeedConfig(mod, folder, file.name, file.contents);
}
