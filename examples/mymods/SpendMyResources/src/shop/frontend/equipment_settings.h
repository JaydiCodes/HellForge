#pragma once
#include "../../config/equipment_config.h"

namespace editorapp
{
void FillEquipmentTargets(hfjson::Value& root);
bool DrawEquipmentSettings(hfjson::Value& root);
}
