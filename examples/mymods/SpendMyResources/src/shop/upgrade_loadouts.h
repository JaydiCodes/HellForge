#pragma once
#include "shop.h"
#include <array>
#include <string>
#include <vector>

namespace editorapp
{
struct LoadoutEquipment
{
    uint32_t item;
    SmrHelldiverTier tier;
    std::string choice;
};
struct UpgradeLoadout
{
    std::string name;
    SmrUpgrade destroyer = SMR_UPGRADE_NONE;
    uint32_t extra = 0, extraStable = 0;
    std::array<SmrHelldiverPerk, SMR_TIER_COUNT> helldiver = {};
    std::vector<LoadoutEquipment> equipment;
    std::vector<SmrSavedStratagemPick> stratagems;
};
struct UpgradeLoadoutStore
{
    std::string profile, defaultName;
    std::wstring path;
    std::vector<UpgradeLoadout> loadouts;
};

bool LoadUpgradeLoadouts(const char* logs, UpgradeLoadoutStore& store, std::string& error);
bool SaveUpgradeLoadouts(const UpgradeLoadoutStore& store, std::string& error);
bool ValidLoadoutName(const std::string& name);
}
