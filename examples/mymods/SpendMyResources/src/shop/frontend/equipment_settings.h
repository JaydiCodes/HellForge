#pragma once
#include "../../config/equipment_config.h"

namespace editorapp
{
struct EquipmentSettingsState
{
    size_t weapon = 0, tier = 0, option = 0, edit = 0;
    bool initialized = false;
    std::string importMessage;
    bool importError = false;
};

void FillEquipmentTargets(hfjson::Value& root);
bool DrawEquipmentSettings(hfjson::Value& root, EquipmentSettingsState& state, bool editable);
}
