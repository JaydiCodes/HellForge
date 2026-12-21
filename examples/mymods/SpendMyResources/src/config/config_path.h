#pragma once
#include <windows.h>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <string>
#include "../shop/shop.h"
#include "json.h"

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
std::string CompactConfig(const std::string& text);
bool CompactStratagemConfig(const std::string& text, std::string& compact);

template<typename Reader>
int ReadConfigPath(const std::wstring& path, char* result, size_t size, Reader read)
{
    std::string text, error;
    if (!hfjson::ReadFile(path, &text, &error))
    {
        snprintf(result, size, "%s", error.c_str());
        return 0;
    }
    return read(text);
}

template<typename Reader>
int LoadGameplayFile(const wchar_t* name, const SmrConfigInput* input, char* result, size_t size, Reader read,
    bool compactCapture = false)
{
    if (input && input->text) return read(input->text);
    const auto path = ConfigPath(name, result, size);
    return !path.empty() && ReadConfigPath(path, result, size, [&](const std::string& text)
    {
        if (!read(text)) return 0;
        if (input && input->capture)
        {
            std::string snapshot;
            if (compactCapture && !wcscmp(name, L"stratagem-upgrades.json"))
            {
                if (!CompactStratagemConfig(text, snapshot))
                {
                    snprintf(result, size, "Cannot compact stratagem settings for sharing.");
                    return 0;
                }
            }
            else snapshot = compactCapture ? CompactConfig(text) : text;
            if (snapshot.size() + 1 <= SMR_CONFIG_SHARE_BYTES && snapshot.find('\0') == std::string::npos)
                memcpy(input->capture, snapshot.c_str(), snapshot.size() + 1);
            else
                input->capture[0] = '\0';
        }
        return 1;
    });
}

const char* ConfigFileName(size_t index);
bool ReadDefaultConfig(const char* name, hfjson::Value& document, std::string& error);
bool ReadEditableConfig(const char* name, hfjson::Value& document, std::string& error);
bool SaveEditableConfig(const char* name, const hfjson::Value& document, std::string& error);
bool ReadStratagemInheritedConfig(const std::string& text, SmrStratagemTuning* tuning, char* result, size_t size);
bool ValidatePriceConfig(const char* name, const std::wstring& path, char* result, size_t size, bool validateOverrides);
bool ValidateConfigFile(const char* name, const std::wstring& path, char* result, size_t size, bool validateOverrides = false);
bool StratagemValueField(SmrStratagemEffect effect, const std::string& key, SmrStratagemValue& field);
inline constexpr char kDefaultKillRewardKey[] = "default";
bool KnownPriceOverride(const std::string& name);
bool KnownKillReward(const std::string& name);
