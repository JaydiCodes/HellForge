#pragma once
#include <string>

std::string SmrActiveProfile(const char* logs);
std::wstring SmrProfilePath(const std::wstring& folder, const std::string& profile, const wchar_t* prefix);
