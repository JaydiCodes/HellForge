#pragma once
#include "../text/upgrades.h"
#include "../shop/shop.h"

#define DIRECT(target) \
    {target, HF_FIELD(DamageInfo, standard_damage), "damage.standard_damage", SMR_TEXT_DIRECT_DAMAGE_STAT}, \
    {target, HF_FIELD(DamageInfo, durable_damage), "damage.durable_damage", SMR_TEXT_DURABLE_DAMAGE_STAT}, \
    {target, HF_FIELD_AT(DamageInfo, armor_penetration, 0), "damage.ap_direct", SMR_TEXT_DIRECT_PENETRATION_STAT}
#define HYENA \
    DIRECT(HF_DAMAGE_R4_HYENA), \
    {HF_DAMAGE_R4_HYENA, HF_FIELD_AT(DamageInfo, armor_penetration, 1), "damage.ap_slight", SMR_TEXT_SLIGHT_PENETRATION_STAT}
#define ERUPTOR_DIRECT \
    DIRECT(HF_DAMAGE_R36_ERUPTOR), \
    {HF_DAMAGE_R36_ERUPTOR, HF_FIELD_AT(DamageInfo, armor_penetration, 1), "damage.ap_slight", SMR_TEXT_SLIGHT_PENETRATION_STAT}, \
    {HF_DAMAGE_R36_ERUPTOR, HF_FIELD_AT(DamageInfo, armor_penetration, 2), "damage.ap_large", SMR_TEXT_LARGE_PENETRATION_STAT}
#define ERUPTOR_BLAST \
    {HF_DAMAGE_R36_ERUPTOR_IMPACT, HF_FIELD(DamageInfo, standard_damage), "explosion.damage.standard_damage", SMR_TEXT_BLAST_DAMAGE_STAT}, \
    {HF_DAMAGE_R36_ERUPTOR_IMPACT, HF_FIELD(DamageInfo, durable_damage), "explosion.damage.durable_damage", SMR_TEXT_BLAST_DURABLE_STAT}, \
    {HF_DAMAGE_R36_ERUPTOR_IMPACT, HF_FIELD_AT(DamageInfo, armor_penetration, 1), "explosion.damage.ap_slight", SMR_TEXT_BLAST_SLIGHT_PENETRATION_STAT}, \
    {HF_DAMAGE_R36_ERUPTOR_IMPACT, HF_FIELD_AT(DamageInfo, armor_penetration, 2), "explosion.damage.ap_large", SMR_TEXT_BLAST_LARGE_PENETRATION_STAT}, \
    {HF_DAMAGE_R36_ERUPTOR_IMPACT, HF_FIELD_AT(DamageInfo, armor_penetration, 3), "explosion.damage.ap_extreme", SMR_TEXT_BLAST_EXTREME_PENETRATION_STAT}, \
    {HF_DAMAGE_R36_ERUPTOR_IMPACT, HF_FIELD(DamageInfo, demolition), "explosion.damage.demolition", SMR_TEXT_BLAST_DEMOLITION_STAT}, \
    {HF_DAMAGE_R36_ERUPTOR_IMPACT, HF_FIELD(DamageInfo, stagger), "explosion.damage.stagger", SMR_TEXT_BLAST_STAGGER_STAT}, \
    {HF_EXPLOSION_R36_ERUPTOR_IMPACT, HF_FIELD(ExplosionSettings, inner_radius), "explosion.inner_radius", SMR_TEXT_BLAST_INNER_RADIUS_STAT}, \
    {HF_EXPLOSION_R36_ERUPTOR_IMPACT, HF_FIELD(ExplosionSettings, outer_radius), "explosion.outer_radius", SMR_TEXT_BLAST_OUTER_RADIUS_STAT}, \
    {HF_EXPLOSION_R36_ERUPTOR_IMPACT, HF_FIELD(ExplosionSettings, shockwave_radius), "explosion.shockwave_radius", SMR_TEXT_BLAST_SHOCKWAVE_RADIUS_STAT}, \
    {HF_EXPLOSION_R36_ERUPTOR_IMPACT, HF_FIELD(ExplosionSettings, shrapnel_count), "explosion.shrapnel_count", SMR_TEXT_BLAST_SHRAPNEL_STAT}

static EquipmentEdit kFdi[] = {HYENA};
static EquipmentEdit kApi[] = {HYENA};
static EquipmentEdit kAphe[] = {ERUPTOR_DIRECT, ERUPTOR_BLAST};
#define SLUGGER_AP(index, label, op) \
    {HF_DAMAGE_SG8S_SLUGGER, HF_FIELD_AT(DamageInfo, armor_penetration, index), "damage.ap_direct", label, 0, op}
#define SLUGGER_DAMAGE \
    {HF_DAMAGE_SG8S_SLUGGER, HF_FIELD(DamageInfo, durable_damage), "damage.durable_damage_percent", \
        SMR_TEXT_DURABLE_DAMAGE_STAT, 0, SMR_EQUIPMENT_PERCENT}, \
    SLUGGER_AP(0, SMR_TEXT_DIRECT_AND_ANGLED_PENETRATION_STAT, SMR_EQUIPMENT_SET), \
    SLUGGER_AP(1, NULL, SMR_EQUIPMENT_CAP), \
    SLUGGER_AP(2, NULL, SMR_EQUIPMENT_CAP), \
    SLUGGER_AP(3, NULL, SMR_EQUIPMENT_CAP)
static EquipmentEdit kSluggerBolt[] = {
    /* Both eight-round feeds must use the same projectile to keep the full magazine. */
    {HF_ENTITY_SG8S_SLUGGER, HF_FIELD(WeaponRounds, primary_projectile), NULL, SMR_TEXT_BOLT_PROJECTILE_STAT,
        HF_PROJECTILE_P40K_BOLT_PISTOL},
    {HF_ENTITY_SG8S_SLUGGER, HF_FIELD(WeaponRounds, alternate_projectile), NULL, NULL,
        HF_PROJECTILE_P40K_BOLT_PISTOL},
    {HF_ENTITY_SG8S_SLUGGER, HF_FIELD_AT(ProjectileWeapon, fire_rate, 1), "weapon.fire_rate_percent",
        SMR_TEXT_FIRE_RATE_STAT, 0, SMR_EQUIPMENT_PERCENT},
    {HF_ENTITY_SG8S_SLUGGER, HF_FIELD(WeaponRounds, starting_rounds), "rounds.capacity_percent",
        SMR_TEXT_STARTING_RESERVE_AMMO_STAT, 0, SMR_EQUIPMENT_PERCENT},
    {HF_ENTITY_SG8S_SLUGGER, HF_FIELD(WeaponRounds, spare_rounds), "rounds.capacity_percent",
        NULL, 0, SMR_EQUIPMENT_PERCENT},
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
    {"FDI", SMR_TEXT_FDI_NAME, SMR_TEXT_FDI_DESCRIPTION, WITH_COUNT(kFdi)},
    {"API", SMR_TEXT_API_NAME, SMR_TEXT_API_DESCRIPTION, WITH_COUNT(kApi)},
};
static SmrEquipmentChoice kEruptorSuper[] = {
    {"APHE", SMR_TEXT_APHE_NAME, SMR_TEXT_APHE_DESCRIPTION, WITH_COUNT(kAphe)},
};
static SmrEquipmentChoice kSluggerSuper[] = {
    {"Bolt rounds", SMR_TEXT_BOLT_ROUNDS_NAME, SMR_TEXT_BOLT_ROUNDS_DESCRIPTION, WITH_COUNT(kSluggerBolt),
        {0}, UINT64_C(0x9514615D563612F1)},
    {"AP rounds", SMR_TEXT_AP_ROUNDS_NAME, SMR_TEXT_AP_ROUNDS_DESCRIPTION, WITH_COUNT(kSluggerAp)},
    {"HP rounds", SMR_TEXT_HP_ROUNDS_NAME, SMR_TEXT_HP_ROUNDS_DESCRIPTION, WITH_COUNT(kSluggerHp)},
};
static SmrEquipmentGroup kEquipmentGroups[] = {
    {HF_ITEM_R36_ERUPTOR, "R-36 Eruptor", SMR_TEXT_ERUPTOR_WEAPON, SMR_TIER_SUPER, WITH_COUNT(kEruptorSuper)},
    {HF_ITEM_R4_HYENA, "R-4 Hyena", SMR_TEXT_HYENA_WEAPON, SMR_TIER_SUPER, WITH_COUNT(kHyenaSuper)},
    {HF_ITEM_SG8S_SLUGGER, "SG-8S Slugger", SMR_TEXT_SLUGGER_WEAPON, SMR_TIER_SUPER, WITH_COUNT(kSluggerSuper)},
};
#undef WITH_COUNT
enum { EQUIPMENT_GROUP_COUNT = sizeof kEquipmentGroups / sizeof kEquipmentGroups[0] };
