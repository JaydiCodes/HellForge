#pragma once
#include "../src/shop/shop.h"

#define DIRECT(target) \
    {target, HF_FIELD(DamageInfo, standard_damage), "damage.standard_damage"}, \
    {target, HF_FIELD(DamageInfo, durable_damage), "damage.durable_damage"}, \
    {target, HF_FIELD_AT(DamageInfo, armor_penetration, 0), "damage.armor_penetration.0"}
#define HYENA \
    DIRECT(HF_DAMAGE_R4_HYENA), \
    {HF_DAMAGE_R4_HYENA, HF_FIELD_AT(DamageInfo, armor_penetration, 1), "damage.armor_penetration.1"}
#define ERUPTOR_DIRECT \
    DIRECT(HF_DAMAGE_R36_ERUPTOR), \
    {HF_DAMAGE_R36_ERUPTOR, HF_FIELD_AT(DamageInfo, armor_penetration, 1), "damage.armor_penetration.1"}, \
    {HF_DAMAGE_R36_ERUPTOR, HF_FIELD_AT(DamageInfo, armor_penetration, 2), "damage.armor_penetration.2"}
#define ERUPTOR_BLAST \
    {HF_DAMAGE_R36_ERUPTOR_IMPACT, HF_FIELD(DamageInfo, standard_damage), "explosion.damage.standard_damage"}, \
    {HF_DAMAGE_R36_ERUPTOR_IMPACT, HF_FIELD(DamageInfo, durable_damage), "explosion.damage.durable_damage"}, \
    {HF_DAMAGE_R36_ERUPTOR_IMPACT, HF_FIELD_AT(DamageInfo, armor_penetration, 1), "explosion.damage.armor_penetration.1"}, \
    {HF_DAMAGE_R36_ERUPTOR_IMPACT, HF_FIELD_AT(DamageInfo, armor_penetration, 2), "explosion.damage.armor_penetration.2"}, \
    {HF_DAMAGE_R36_ERUPTOR_IMPACT, HF_FIELD_AT(DamageInfo, armor_penetration, 3), "explosion.damage.armor_penetration.3"}, \
    {HF_DAMAGE_R36_ERUPTOR_IMPACT, HF_FIELD(DamageInfo, demolition), "explosion.damage.demolition"}, \
    {HF_DAMAGE_R36_ERUPTOR_IMPACT, HF_FIELD(DamageInfo, stagger), "explosion.damage.stagger"}, \
    {HF_EXPLOSION_R36_ERUPTOR_IMPACT, HF_FIELD(ExplosionSettings, inner_radius), "explosion.inner_radius"}, \
    {HF_EXPLOSION_R36_ERUPTOR_IMPACT, HF_FIELD(ExplosionSettings, outer_radius), "explosion.outer_radius"}, \
    {HF_EXPLOSION_R36_ERUPTOR_IMPACT, HF_FIELD(ExplosionSettings, shockwave_radius), "explosion.shockwave_radius"}, \
    {HF_EXPLOSION_R36_ERUPTOR_IMPACT, HF_FIELD(ExplosionSettings, shrapnel_count), "explosion.shrapnel_count"}

static EquipmentEdit kFdi[] = {HYENA};
static EquipmentEdit kApi[] = {HYENA};
static EquipmentEdit kAphe[] = {ERUPTOR_DIRECT, ERUPTOR_BLAST};
#define SLUGGER_AP(index, op) \
    {HF_DAMAGE_SG8S_SLUGGER, HF_FIELD_AT(DamageInfo, armor_penetration, index), "damage.armor_penetration." #index, 0, op}
#define SLUGGER_DAMAGE \
    {HF_DAMAGE_SG8S_SLUGGER, HF_FIELD(DamageInfo, durable_damage), "damage.durable_damage", 0, SMR_EQUIPMENT_PERCENT}, \
    SLUGGER_AP(0, SMR_EQUIPMENT_SET), SLUGGER_AP(1, SMR_EQUIPMENT_CAP), \
    SLUGGER_AP(2, SMR_EQUIPMENT_CAP), SLUGGER_AP(3, SMR_EQUIPMENT_CAP)
static EquipmentEdit kSluggerBolt[] = {
    {HF_ENTITY_SG8S_SLUGGER, HF_FIELD(WeaponRounds, primary_projectile), "rounds.primary_projectile",
        HF_PROJECTILE_P40K_BOLT_PISTOL, SMR_EQUIPMENT_SET, UINT64_C(0x9514615D563612F1), 1},
    {HF_ENTITY_SG8S_SLUGGER, HF_FIELD(WeaponRounds, alternate_projectile), "rounds.alternate_projectile",
        HF_PROJECTILE_P40K_BOLT_PISTOL, SMR_EQUIPMENT_SET, UINT64_C(0x9514615D563612F1), 1},
    {HF_ENTITY_SG8S_SLUGGER, HF_FIELD_AT(ProjectileWeapon, fire_rate, 1), "weapon.fire_rate.1", 0, SMR_EQUIPMENT_PERCENT},
    {HF_ENTITY_SG8S_SLUGGER, HF_FIELD(WeaponRounds, starting_rounds), "rounds.starting_rounds", 0, SMR_EQUIPMENT_PERCENT},
    {HF_ENTITY_SG8S_SLUGGER, HF_FIELD(WeaponRounds, spare_rounds), "rounds.spare_rounds", 0, SMR_EQUIPMENT_PERCENT},
};
static EquipmentEdit kSluggerAp[] = {SLUGGER_DAMAGE};
static EquipmentEdit kSluggerHp[] = {SLUGGER_DAMAGE};
#undef SLUGGER_DAMAGE
#undef SLUGGER_AP
#undef ERUPTOR_DIRECT
#undef ERUPTOR_BLAST
#undef HYENA
#undef DIRECT

#define WITH_COUNT(array) array, sizeof(array) / sizeof((array)[0])
static SmrEquipmentChoice kHyenaSuper[] = {
    {"FDI", "FDI", "", WITH_COUNT(kFdi)},
    {"API", "API", "", WITH_COUNT(kApi)},
};
static SmrEquipmentChoice kEruptorSuper[] = {
    {"APHE", "APHE", "", WITH_COUNT(kAphe)},
};
static SmrEquipmentChoice kSluggerSuper[] = {
    {"Bolt rounds", "HE", "", WITH_COUNT(kSluggerBolt)},
    {"AP rounds", "AP", "", WITH_COUNT(kSluggerAp)},
    {"HP rounds", "HP", "", WITH_COUNT(kSluggerHp)},
};
static SmrEquipmentGroup kEquipmentGroups[] = {
    {HF_ITEM_R36_ERUPTOR, "R-36 Eruptor", "Super", WITH_COUNT(kEruptorSuper), SMR_TIER_SUPER},
    {HF_ITEM_R4_HYENA, "R-4 Hyena", "Super", WITH_COUNT(kHyenaSuper), SMR_TIER_SUPER},
    {HF_ITEM_SG8S_SLUGGER, "SG-8S Slugger", "Super", WITH_COUNT(kSluggerSuper), SMR_TIER_SUPER},
};
#undef WITH_COUNT
enum { EQUIPMENT_GROUP_COUNT = sizeof kEquipmentGroups / sizeof kEquipmentGroups[0] };
