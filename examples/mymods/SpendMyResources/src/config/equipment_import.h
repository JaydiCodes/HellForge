#pragma once
#include "equipment_config.h"

bool ImportEquipmentChanges(const std::wstring& mods, const std::string& build, const std::string& weapon,
    const hfjson::Value& targets, hfjson::Value& option, std::string& message);
