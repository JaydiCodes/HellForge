#pragma once
#include "../shop/shop.h"
#include <float.h>
#include <limits.h>

static const char* const kStratagemEffectKeys[SMR_STRAT_EFFECT_COUNT] = {
    "", "extra_ammo", "reinforced", "extra_eagle_use", "damage", "duration", "tracking", "follow_up_strike",
    "follow_up_run", "up_armored", "bolt_gun", "reduce_fire_rate", "increase_fire_rate", "reduce_cooldown",
    "steady_spread", "rapid_recharge", "extended_range", "assault_pack", "chaff_targeting", "heavy_targeting",
    "heavy_pack", "light_pack", "improved_main_engine"
};

static const HfField kCooldown = HF_FIELD(StratagemSettings, cooldown);
static const HfField kUses = HF_FIELD(StratagemSettings, uses);
static const HfField kCallIn = HF_FIELD(StratagemSettings, call_in_time);
static const HfField kSentryCapacity = HF_FIELD(WeaponMagazine, capacity);
static const HfField kSentryHeat = HF_FIELD(WeaponHeat, capacity);
static const HfField kPayloadHealth = HF_FIELD(Health, health);
static const HfField kPatriotProjectile = HF_FIELD(ProjectileWeapon, projectile);
static const HfField kPatriotFireRate = HF_FIELD_AT(ProjectileWeapon, fire_rate, 1);
static const HfField kPatriotCapacity = HF_FIELD(WeaponMagazine, capacity);
static const HfField kGatlingInterval = HF_FIELD(Bombardment, shell_interval);
static const HfField kGatlingRandomInterval = HF_FIELD(Bombardment, shell_interval_random);
static const HfField kGatlingSalvos = HF_FIELD(Bombardment, salvos);
static const HfField kGatlingAimMin = HF_FIELD(Bombardment, aim_step_min);
static const HfField kGatlingAimMax = HF_FIELD(Bombardment, aim_step_max);
static const HfField kGatlingSalvoScatter = HF_FIELD(Bombardment, salvo_scatter);
static const HfField kGatlingScatter = HF_FIELD(Bombardment, scatter);
static const HfField kLaserDuration = HF_FIELD(OrbitalAbility, duration);
static const HfField kLaserTracking = HF_FIELD(OrbitalAbility, movement_speed);
static const HfField kLaserDamage = HF_FIELD(DamageInfo, standard_damage);
static const HfField kLaserDurable = HF_FIELD(DamageInfo, durable_damage);
static const HfField kJumpRecharge = HF_FIELD(Recharge, time);
static const HfField kJumpForward = HF_FIELD(Jumppack, takeoff_forward_speed);
static const HfField kJumpLaunchForward = HF_FIELD(Jumppack, launch_forward_ratio);
static const HfField kJumpVertical = HF_FIELD(Jumppack, vertical_launch_velocity);
static const HfField kJumpTakeoff = HF_FIELD(Jumppack, takeoff_speed);
static const HfField kJumpTakeoffAlternate = HF_FIELD(Jumppack, takeoff_speed_alternate_stance);
static const HfField kJumpLaunch = HF_FIELD(Jumppack, launch_duration);
static const HfField kJumpSustain = HF_FIELD(Jumppack, sustain_duration);
static const HfField kJumpSustainForward = HF_FIELD(Jumppack, sustain_forward_ratio);
static const HfField kJumpSustainThrust = HF_FIELD(Jumppack, sustain_thrust);
static const HfField kJumpAirAcceleration = HF_FIELD(Jumppack, air_control_acceleration);
static const HfField kJumpAirMaxSpeed = HF_FIELD(Jumppack, air_control_max_speed);
static const HfField kJumpSustainStart = HF_FIELD(Jumppack, sustain_start_speed);
static const HfField kJumpDelay = HF_FIELD(Jumppack, sustain_start_delay);
static const HfField kJumpCutoff = HF_FIELD(Jumppack, sustain_cutoff_speed);
static const HfField kHoverDuration = HF_FIELD(Jumppack, duration);
static const HfField kHoverVerticalRange = HF_FIELD(Jumppack, vertical_speed_range_end);
static const HfRef kPatriotRightGun = UINT64_C(0x08F6089289C83D22);
enum { ORBITAL_LASER_DAMAGE = 513 };

typedef enum SmrStratagemTarget {
    SMR_TARGET_PAYLOAD, SMR_TARGET_SETTINGS, SMR_TARGET_PATRIOT, SMR_TARGET_LASER_DAMAGE
} SmrStratagemTarget;
typedef struct SmrStratagemFieldSpec {
    const char* path;
    const HfField* field;
    SmrStratagemTarget target;
    double min, max;
    int reference;
} SmrStratagemFieldSpec;

static inline HfRef SmrStratagemTargetRef(SmrStratagemTarget target, uint32_t type, HfRef payload)
{
    switch (target)
    {
    case SMR_TARGET_PAYLOAD: return payload;
    case SMR_TARGET_SETTINGS: return type;
    case SMR_TARGET_PATRIOT: return kPatriotRightGun;
    case SMR_TARGET_LASER_DAMAGE: return ORBITAL_LASER_DAMAGE;
    }
    return 0;
}

static inline const SmrStratagemFieldSpec* SmrStratagemFieldSpecAt(SmrStratagemField field)
{
    static const SmrStratagemFieldSpec fields[] = {
        {"payload.WeaponMagazine.capacity", &kSentryCapacity, SMR_TARGET_PAYLOAD, 0, UINT32_MAX, 0},
        {"payload.WeaponHeat.capacity", &kSentryHeat, SMR_TARGET_PAYLOAD, 0, FLT_MAX, 0},
        {"payload.Health.health", &kPayloadHealth, SMR_TARGET_PAYLOAD, 0, INT32_MAX, 0},
        {"settings.StratagemSettings.uses", &kUses, SMR_TARGET_SETTINGS, 1, (double)UINT32_MAX - 1, 0},
        {"settings.StratagemSettings.call_in_time", &kCallIn, SMR_TARGET_SETTINGS, 0, FLT_MAX, 0},
        {"patriot.ProjectileWeapon.projectile", &kPatriotProjectile, SMR_TARGET_PATRIOT, 1, UINT16_MAX, 1},
        {"patriot.ProjectileWeapon.fire_rate[1]", &kPatriotFireRate, SMR_TARGET_PATRIOT, 1, INT32_MAX, 0},
        {"patriot.WeaponMagazine.capacity", &kPatriotCapacity, SMR_TARGET_PATRIOT, 1, 2047, 0},
        {"payload.Bombardment.shell_interval", &kGatlingInterval, SMR_TARGET_PAYLOAD, 0, FLT_MAX, 0},
        {"payload.Bombardment.shell_interval_random", &kGatlingRandomInterval, SMR_TARGET_PAYLOAD, 0, FLT_MAX, 0},
        {"payload.Bombardment.salvos", &kGatlingSalvos, SMR_TARGET_PAYLOAD, 1, UINT32_MAX, 0},
        {"payload.Bombardment.aim_step_min", &kGatlingAimMin, SMR_TARGET_PAYLOAD, 0, 100, 0},
        {"payload.Bombardment.aim_step_max", &kGatlingAimMax, SMR_TARGET_PAYLOAD, 0, 100, 0},
        {"payload.Bombardment.salvo_scatter", &kGatlingSalvoScatter, SMR_TARGET_PAYLOAD, 0, 100, 0},
        {"payload.Bombardment.scatter", &kGatlingScatter, SMR_TARGET_PAYLOAD, 0, 100, 0},
        {"settings.StratagemSettings.cooldown", &kCooldown, SMR_TARGET_SETTINGS, 0, FLT_MAX, 0},
        {"payload.OrbitalAbility.duration", &kLaserDuration, SMR_TARGET_PAYLOAD, 0, FLT_MAX, 0},
        {"payload.OrbitalAbility.movement_speed", &kLaserTracking, SMR_TARGET_PAYLOAD, 0, FLT_MAX, 0},
        {"damage.DamageInfo.standard_damage", &kLaserDamage, SMR_TARGET_LASER_DAMAGE, 0, INT32_MAX, 0},
        {"damage.DamageInfo.durable_damage", &kLaserDurable, SMR_TARGET_LASER_DAMAGE, 0, INT32_MAX, 0},
        {"payload.Recharge.time", &kJumpRecharge, SMR_TARGET_PAYLOAD, 0, FLT_MAX, 0},
        {"payload.Jumppack.takeoff_forward_speed", &kJumpForward, SMR_TARGET_PAYLOAD, 0, 50, 0},
        {"payload.Jumppack.launch_forward_ratio", &kJumpLaunchForward, SMR_TARGET_PAYLOAD, 0, 1, 0},
        {"payload.Jumppack.vertical_launch_velocity", &kJumpVertical, SMR_TARGET_PAYLOAD, 0, FLT_MAX, 0},
        {"payload.Jumppack.takeoff_speed", &kJumpTakeoff, SMR_TARGET_PAYLOAD, 0, 50, 0},
        {"payload.Jumppack.takeoff_speed_alternate_stance", &kJumpTakeoffAlternate, SMR_TARGET_PAYLOAD, 0, 50, 0},
        {"payload.Jumppack.launch_duration", &kJumpLaunch, SMR_TARGET_PAYLOAD, 0, FLT_MAX, 0},
        {"payload.Jumppack.sustain_duration", &kJumpSustain, SMR_TARGET_PAYLOAD, 0, FLT_MAX, 0},
        {"payload.Jumppack.sustain_forward_ratio", &kJumpSustainForward, SMR_TARGET_PAYLOAD, 0, 1, 0},
        {"payload.Jumppack.sustain_thrust", &kJumpSustainThrust, SMR_TARGET_PAYLOAD, 0, FLT_MAX, 0},
        {"payload.Jumppack.air_control_acceleration", &kJumpAirAcceleration, SMR_TARGET_PAYLOAD, 0, FLT_MAX, 0},
        {"payload.Jumppack.air_control_max_speed", &kJumpAirMaxSpeed, SMR_TARGET_PAYLOAD, 0, FLT_MAX, 0},
        {"payload.Jumppack.sustain_start_speed", &kJumpSustainStart, SMR_TARGET_PAYLOAD, 0, FLT_MAX, 0},
        {"payload.Jumppack.sustain_start_delay", &kJumpDelay, SMR_TARGET_PAYLOAD, 0, FLT_MAX, 0},
        {"payload.Jumppack.sustain_cutoff_speed", &kJumpCutoff, SMR_TARGET_PAYLOAD, 0, FLT_MAX, 0},
        {"payload.Jumppack.duration", &kHoverDuration, SMR_TARGET_PAYLOAD, 0, FLT_MAX, 0},
        {"payload.Jumppack.vertical_speed_range_end", &kHoverVerticalRange, SMR_TARGET_PAYLOAD, 0, FLT_MAX, 0}
    };
    return (unsigned)field < sizeof fields / sizeof fields[0] ? &fields[field] : NULL;
}

static inline const char* SmrStratagemOpName(SmrStratagemOp operation)
{
    static const char* names[] = {"set", "percent", "cap", "add"};
    return (unsigned)operation < sizeof names / sizeof names[0] ? names[operation] : "";
}

static inline int SmrOptionalJumpField(SmrStratagemEffect effect, SmrStratagemField field)
{
    return (effect == SMR_STRAT_JUMP_RAPID || effect == SMR_STRAT_JUMP_RANGE) &&
        (field == SMR_FIELD_JUMP_FORWARD || field == SMR_FIELD_JUMP_LAUNCH_FORWARD);
}

static inline void SmrAppendStratagemField(const SmrStratagemTuning* tuning, size_t row, SmrStratagemEffect effect,
    SmrStratagemField field, SmrStratagemOp operation, double value, int conditional, int enabled,
    SmrStratagemFieldEdit edits[SMR_STRATAGEM_EDIT_LIMIT], size_t* count)
{
    SmrStratagemFieldEdit* edit = &edits[(*count)++];
    edit->field = field;
    edit->operation = operation;
    edit->value = value;
    edit->overridden = 0;
    edit->conditional = conditional;
    edit->enabled = enabled;
    for (unsigned i = 0; i < tuning->field_override_count; ++i)
    {
        const SmrStratagemFieldOverride* override = &tuning->field_overrides[i];
        if (override->row != row || override->effect != effect || override->field != field) continue;
        edit->operation = (SmrStratagemOp)override->operation;
        edit->value = override->value;
        edit->overridden = edit->enabled = 1;
        break;
    }
}

static inline size_t SmrStratagemFieldEdits(const SmrStratagemTuning* tuning, size_t row, uint32_t type,
    SmrStratagemEffect effect, SmrStratagemFieldEdit edits[SMR_STRATAGEM_EDIT_LIMIT])
{
    if (row >= SMR_MAX_STRATAGEM_UPGRADE_ROWS || effect <= SMR_STRAT_NONE || effect >= SMR_STRAT_EFFECT_COUNT)
        return 0;
    size_t count = 0;
    const double amount = SmrStratagemEffectValue(tuning, row, effect, SMR_STRAT_VALUE_AMOUNT);
#define FIELD(id, op, value) SmrAppendStratagemField(tuning, row, effect, id, op, value, 0, 1, edits, &count)
#define VALUE(id) SmrStratagemEffectValue(tuning, row, effect, id)
    switch (effect)
    {
    case SMR_STRAT_AMMO:
        FIELD(type == HF_STRATAGEM_ALAS98_LASER_SENTRY ? SMR_FIELD_SENTRY_HEAT : SMR_FIELD_SENTRY_CAPACITY,
            SMR_STRAT_OP_PERCENT, amount);
        break;
    case SMR_STRAT_HEALTH:
    case SMR_STRAT_EXOSUIT_HEALTH: FIELD(SMR_FIELD_HEALTH, SMR_STRAT_OP_PERCENT, amount); break;
    case SMR_STRAT_EAGLE_USE: FIELD(SMR_FIELD_USES, SMR_STRAT_OP_ADD, amount); break;
    case SMR_STRAT_EAGLE_REPEAT: FIELD(SMR_FIELD_CALL_IN, SMR_STRAT_OP_ADD, amount); break;
    case SMR_STRAT_PATRIOT_BOLT_GUN:
        FIELD(SMR_FIELD_PATRIOT_PROJECTILE, SMR_STRAT_OP_SET, amount);
        FIELD(SMR_FIELD_PATRIOT_FIRE_RATE, SMR_STRAT_OP_SET, VALUE(SMR_STRAT_VALUE_FIRE_RATE));
        FIELD(SMR_FIELD_PATRIOT_CAPACITY, SMR_STRAT_OP_SET, VALUE(SMR_STRAT_VALUE_CAPACITY));
        break;
    case SMR_STRAT_GATLING_SLOW:
    case SMR_STRAT_GATLING_FAST:
        FIELD(SMR_FIELD_GATLING_INTERVAL, SMR_STRAT_OP_PERCENT, amount);
        FIELD(SMR_FIELD_GATLING_RANDOM_INTERVAL, SMR_STRAT_OP_PERCENT, amount);
        break;
    case SMR_STRAT_GATLING_COOLDOWN:
        FIELD(SMR_FIELD_GATLING_SALVOS, SMR_STRAT_OP_PERCENT, amount);
        FIELD(SMR_FIELD_COOLDOWN, SMR_STRAT_OP_PERCENT, VALUE(SMR_STRAT_VALUE_COOLDOWN));
        break;
    case SMR_STRAT_GATLING_CHAFF:
    case SMR_STRAT_GATLING_HEAVY:
        FIELD(SMR_FIELD_COOLDOWN, SMR_STRAT_OP_PERCENT, VALUE(SMR_STRAT_VALUE_COOLDOWN));
        break;
    case SMR_STRAT_GATLING_STEADY:
        FIELD(SMR_FIELD_GATLING_AIM_MIN, SMR_STRAT_OP_SET, amount);
        FIELD(SMR_FIELD_GATLING_AIM_MAX, SMR_STRAT_OP_SET, VALUE(SMR_STRAT_VALUE_AIM_STEP_MAX));
        FIELD(SMR_FIELD_GATLING_SALVO_SCATTER, SMR_STRAT_OP_SET, VALUE(SMR_STRAT_VALUE_SALVO_SCATTER));
        FIELD(SMR_FIELD_GATLING_SCATTER, SMR_STRAT_OP_SET, VALUE(SMR_STRAT_VALUE_SHELL_SCATTER));
        break;
    case SMR_STRAT_LASER_DAMAGE:
    case SMR_STRAT_LASER_DURATION:
    case SMR_STRAT_LASER_TRACKING:
        FIELD(SMR_FIELD_LASER_DURATION, SMR_STRAT_OP_PERCENT, VALUE(SMR_STRAT_VALUE_DURATION));
        FIELD(SMR_FIELD_LASER_TRACKING, SMR_STRAT_OP_PERCENT, VALUE(SMR_STRAT_VALUE_TRACKING));
        FIELD(SMR_FIELD_LASER_DAMAGE, SMR_STRAT_OP_PERCENT, amount);
        FIELD(SMR_FIELD_LASER_DURABLE, SMR_STRAT_OP_PERCENT, amount);
        break;
    case SMR_STRAT_JUMP_RAPID:
    case SMR_STRAT_JUMP_RANGE:
        FIELD(SMR_FIELD_JUMP_RECHARGE, SMR_STRAT_OP_PERCENT, VALUE(SMR_STRAT_VALUE_COOLDOWN));
        FIELD(SMR_FIELD_JUMP_LAUNCH, SMR_STRAT_OP_PERCENT, amount);
        /* Explicit forward overrides remain independent of the range setting. */
        for (unsigned i = 0; i < tuning->field_override_count; ++i)
        {
            const SmrStratagemFieldOverride* override = &tuning->field_overrides[i];
            const SmrStratagemField field = (SmrStratagemField)override->field;
            if (override->row == row && override->effect == effect && SmrOptionalJumpField(effect, field))
                FIELD(field, SMR_STRAT_OP_PERCENT, 0);
        }
        break;
    case SMR_STRAT_HOVER_HEAVY:
    case SMR_STRAT_HOVER_LIGHT:
        FIELD(SMR_FIELD_HOVER_DURATION, SMR_STRAT_OP_PERCENT, amount);
        FIELD(SMR_FIELD_JUMP_RECHARGE, SMR_STRAT_OP_PERCENT, VALUE(SMR_STRAT_VALUE_COOLDOWN));
        break;
    case SMR_STRAT_HOVER_ENGINE:
        FIELD(SMR_FIELD_HOVER_VERTICAL_RANGE, SMR_STRAT_OP_PERCENT, amount);
        break;
    case SMR_STRAT_JUMP_ASSAULT:
    {
        const double vertical = VALUE(SMR_STRAT_VALUE_JUMP_VERTICAL);
        FIELD(SMR_FIELD_JUMP_RECHARGE, SMR_STRAT_OP_SET, VALUE(SMR_STRAT_VALUE_COOLDOWN));
        FIELD(SMR_FIELD_JUMP_FORWARD, SMR_STRAT_OP_SET, VALUE(SMR_STRAT_VALUE_JUMP_FORWARD_SPEED) * (1 + amount / 100));
        FIELD(SMR_FIELD_JUMP_LAUNCH_FORWARD, SMR_STRAT_OP_SET, VALUE(SMR_STRAT_VALUE_JUMP_LAUNCH_RATIO));
        FIELD(SMR_FIELD_JUMP_VERTICAL, SMR_STRAT_OP_SET, VALUE(SMR_STRAT_VALUE_JUMP_VERTICAL_SPEED) * (1 + vertical / 100));
        FIELD(SMR_FIELD_JUMP_TAKEOFF, SMR_STRAT_OP_SET, VALUE(SMR_STRAT_VALUE_JUMP_TAKEOFF_SPEED) * (1 + vertical / 100));
        FIELD(SMR_FIELD_JUMP_LAUNCH, SMR_STRAT_OP_SET,
            VALUE(SMR_STRAT_VALUE_JUMP_LAUNCH_TIME) * (1 + VALUE(SMR_STRAT_VALUE_JUMP_LAUNCH) / 100));
        FIELD(SMR_FIELD_JUMP_SUSTAIN, SMR_STRAT_OP_SET, VALUE(SMR_STRAT_VALUE_JUMP_SUSTAIN_TIME));
        FIELD(SMR_FIELD_JUMP_SUSTAIN_FORWARD, SMR_STRAT_OP_SET, VALUE(SMR_STRAT_VALUE_JUMP_SUSTAIN_RATIO));
        FIELD(SMR_FIELD_JUMP_SUSTAIN_THRUST, SMR_STRAT_OP_SET, VALUE(SMR_STRAT_VALUE_JUMP_SUSTAIN_THRUST));
        FIELD(SMR_FIELD_JUMP_AIR_ACCELERATION, SMR_STRAT_OP_SET, VALUE(SMR_STRAT_VALUE_JUMP_AIR_ACCELERATION));
        FIELD(SMR_FIELD_JUMP_AIR_MAX_SPEED, SMR_STRAT_OP_SET, VALUE(SMR_STRAT_VALUE_JUMP_AIR_MAX_SPEED));
        FIELD(SMR_FIELD_JUMP_SUSTAIN_START, SMR_STRAT_OP_SET, VALUE(SMR_STRAT_VALUE_JUMP_SUSTAIN_START));
        FIELD(SMR_FIELD_JUMP_DELAY, SMR_STRAT_OP_SET,
            VALUE(SMR_STRAT_VALUE_JUMP_SUSTAIN_DELAY) * (1 + VALUE(SMR_STRAT_VALUE_JUMP_DELAY) / 100));
        FIELD(SMR_FIELD_JUMP_CUTOFF, SMR_STRAT_OP_SET, VALUE(SMR_STRAT_VALUE_JUMP_SUSTAIN_CUTOFF));
        SmrAppendStratagemField(tuning, row, effect, SMR_FIELD_JUMP_TAKEOFF_ALTERNATE,
            SMR_STRAT_OP_PERCENT, vertical, 1, vertical != 0, edits, &count);
        break;
    }
    default: break;
    }
#undef VALUE
#undef FIELD
    return count;
}
