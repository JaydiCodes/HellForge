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
