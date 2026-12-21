#pragma once
#include "json.h"

namespace editorapp
{
struct UpgradeSettingsState
{
    std::string tier, item, option, field, nativeField;
};

std::string SettingName(const std::string& key);
bool DrawConfigField(const std::string& key, const std::string& label, hfjson::Value& value,
    const hfjson::Value* original, bool editable, bool form, bool inherit, bool& remove,
    const char* inheritedHint = nullptr);
bool IsUpgradeSettings(const char* name);
bool DrawUpgradeSettings(const char* name, hfjson::Value& root, const hfjson::Value& defaults,
    UpgradeSettingsState& state, bool editable);
}
