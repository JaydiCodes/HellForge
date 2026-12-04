#include <cstdio>
#include "config_path.h"
#include "../shop/shop.h"
#include "json.h"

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

static void SeedConfig(HfMod* mod, const std::wstring& folder, const std::wstring& legacyFolder,
    const char* name, const char* blueprint)
{
    const auto filename = hfjson::Wide(name);
    const auto path = folder + L"\\" + filename;
    const auto log = HF_API(mod)->log;
    const DWORD attributes = GetFileAttributesW(path.c_str());
    if (attributes != INVALID_FILE_ATTRIBUTES)
    {
        if (attributes & FILE_ATTRIBUTE_DIRECTORY) log(mod, "Cannot create %s: path is a directory.", name);
        return;
    }
    const DWORD error = GetLastError();
    if (error != ERROR_FILE_NOT_FOUND)
    {
        log(mod, "Cannot inspect %s in game user data (Windows error %lu).", name, error);
        return;
    }

    std::string contents, why;
    if (!hfjson::ReadFile(legacyFolder + L"\\" + filename, &contents, &why))
    {
        if (why != "is missing")
        {
            log(mod, "Cannot import %s from the mod folder: %s.", name, why.c_str());
            return;
        }
        contents = blueprint;
    }
    // Publish only a complete file, without replacing one created by another session.
    const auto staging = path + L"." + std::to_wstring(GetCurrentProcessId()) + L".seed";
    if (!hfjson::WriteAtomically(staging, contents))
    {
        log(mod, "Cannot write %s in game user data.", name);
        return;
    }
    if (!MoveFileExW(staging.c_str(), path.c_str(), MOVEFILE_WRITE_THROUGH))
    {
        const DWORD moveError = GetLastError();
        if (moveError != ERROR_FILE_EXISTS && moveError != ERROR_ALREADY_EXISTS)
            log(mod, "Cannot create %s in game user data (Windows error %lu).", name, moveError);
        if (!DeleteFileW(staging.c_str()))
            log(mod, "Cannot remove staging file for %s (Windows error %lu).", name, GetLastError());
    }
}

extern "C" void SmrEnsureConfigFiles(HfMod* mod)
{
    const auto api = HF_API(mod);
    const auto folder = SmrUserDataFolder();
    if (folder.empty() || (!CreateDirectoryW(folder.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS))
    {
        api->log(mod, "Cannot open the configuration folder in HellForge's game user data.");
        return;
    }
    const char* legacy = api->mod_folder ? api->mod_folder(mod) : nullptr;
    if (!legacy || !*legacy)
    {
        api->log(mod, "Cannot locate the mod folder to check for existing settings.");
        return;
    }
    const auto legacyFolder = hfjson::Wide(legacy);
    static const struct { const char* name; const char* contents; } blueprints[] = {
#include "smr_config_blueprints.inc"
    };
    for (const auto& file : blueprints) SeedConfig(mod, folder, legacyFolder, file.name, file.contents);
}
