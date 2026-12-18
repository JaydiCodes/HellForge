#pragma once
#include "config_path.h"
#include "../text/upgrades.h"

inline constexpr char kEquipmentFile[] = "equipment-upgrades.json";
inline constexpr const char* kEquipmentCurrencies[] = {
    "requisition", "common_samples", "rare_samples", "super_samples", "forge_credits"
};
inline constexpr const char* kEquipmentTargets[] = {"damage", "impact", "explosion", "entity"};
inline constexpr const char* kEquipmentOperations[] = {"set", "percent", "cap"};
inline constexpr struct EquipmentTier
{
    const char* id;
    const char* name;
    unsigned sample;
} kEquipmentTiers[] = {
    {"plus", SMR_TEXT_TIER_PLUS, COMMON_SAMPLES},
    {"elite", SMR_TEXT_TIER_ELITE, RARE_SAMPLES},
    {"super", SMR_TEXT_TIER_SUPER, SUPER_SAMPLES}
};
static_assert(sizeof kEquipmentCurrencies / sizeof *kEquipmentCurrencies == CURRENCY_COUNT);
static_assert(sizeof kEquipmentTiers / sizeof *kEquipmentTiers == SMR_MAX_EQUIPMENT_TIERS);

struct EquipmentFieldPath
{
    const char* path;
    unsigned target;
    HfField field;
    bool projectile;
};

const EquipmentFieldPath* EquipmentPath(size_t index);
const EquipmentFieldPath* FindEquipmentPath(const std::string& path);
bool EquipmentFieldsMatch(HfRef target, const HfField& field, HfRef otherTarget, const HfField& otherField);
bool EquipmentEditsMatch(const EquipmentEdit& left, const EquipmentEdit& right);
bool ParseEquipmentTarget(const hfjson::Value& value, unsigned role, HfRef& target);
bool ParseEquipmentEdit(const hfjson::Value& row, const HfRef (&targets)[4], EquipmentEdit& edit, std::string& why);
bool ValidateEquipmentText(const std::string& text, char* result, size_t size);
bool MigrateEquipment(hfjson::Value& legacy, const hfjson::Value& defaults, bool& removed);
