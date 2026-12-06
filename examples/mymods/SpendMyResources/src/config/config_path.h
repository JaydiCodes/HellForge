#pragma once
#include <windows.h>
#include <cstddef>
#include <string>

inline std::wstring SmrUserDataFolder()
{
    DWORD needed = GetEnvironmentVariableW(L"LOCALAPPDATA", nullptr, 0);
    if (!needed) return {};
    std::wstring folder(needed, L'\0');
    DWORD length = GetEnvironmentVariableW(L"LOCALAPPDATA", &folder[0], needed);
    if (!length || length >= needed) return {};
    folder.resize(length);
    return folder + L"\\SpendMyResources";
}

std::wstring ConfigPath(const wchar_t* filename, char* result, size_t size);
namespace hfjson { struct Value; }
const char* ConfigFileName(size_t index);
bool ReadDefaultConfig(const char* name, hfjson::Value& document, std::string& error);
bool ReadEditableConfig(const char* name, hfjson::Value& document, std::string& error);
bool SaveEditableConfig(const char* name, const hfjson::Value& document, std::string& error);
bool ValidatePriceConfig(const char* name, const std::wstring& path, char* result, size_t size, bool validateOverrides);
bool ValidateConfigFile(const char* name, const std::wstring& path, char* result, size_t size, bool validateOverrides = false);
inline constexpr char kDefaultKillRewardKey[] = "default";
bool KnownKillReward(const std::string& name);
