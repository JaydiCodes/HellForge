#pragma once
#include "hellforge_mod.h"
#include "../currency/currencies.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct SmrItem {
    const char* name;
    unsigned price;
    int access;
    int pending;
    int selected;
} SmrItem;

enum {
    SMR_BUILTIN_PRICE_COUNT = 203,
    SMR_MAX_RESTRICTED_ITEMS = 1024,
    SMR_MAX_MODDED_ENEMIES = 1024,
    SMR_ITEM_SET_WORDS = (SMR_MAX_RESTRICTED_ITEMS + 63) / 64
};
static inline unsigned SmrMaxLoadoutPrice(size_t index, size_t builtin_count)
{
    return (unsigned)(UINT32_MAX / (index < builtin_count ? builtin_count : SMR_MAX_RESTRICTED_ITEMS));
}
typedef enum { PRICE_WEAPON, PRICE_STRATAGEM } PriceKind;
typedef enum {
    SMR_PRICE_UNCATEGORIZED, SMR_PRICE_PRIMARY, SMR_PRICE_SECONDARY, SMR_PRICE_THROWABLE, SMR_PRICE_STRATAGEM
} SmrPriceCategory;

typedef struct AccessItem {
    PriceKind kind;
    uint32_t id;
    const char* name;
    unsigned requisition;
    SmrPriceCategory category;
} AccessItem;
typedef struct SmrPriceChoice {
    const char* key;
    const char* name;
    SmrPriceCategory category;
} SmrPriceChoice;
typedef struct SmrItemSet { uint64_t words[SMR_ITEM_SET_WORDS]; } SmrItemSet;
typedef struct SmrModdedEnemy { uint64_t resource; const char* key; const char* name; unsigned value; } SmrModdedEnemy;
static inline int SmrItemSetHas(const SmrItemSet* set, size_t item)
{
    return (set->words[item / 64] & (UINT64_C(1) << (item % 64))) != 0;
}
static inline void SmrItemSetAdd(SmrItemSet* set, size_t item)
{
    set->words[item / 64] |= UINT64_C(1) << (item % 64);
}
static inline int SmrItemSetEqual(const SmrItemSet* left, const SmrItemSet* right)
{
    for (size_t i = 0; i < SMR_ITEM_SET_WORDS; ++i)
        if (left->words[i] != right->words[i]) return 0;
    return 1;
}
typedef struct SmrQuoteLine {
    const char* name;
    unsigned due;
} SmrQuoteLine;

typedef struct SmrLoadoutQuote {
    unsigned total, balance;
    int balance_ready;
    size_t count;
    SmrQuoteLine items[SMR_MAX_RESTRICTED_ITEMS];
} SmrLoadoutQuote;

typedef struct SmrCurrency {
    const char* name;
    unsigned points, amount, cap;
    int ready, pending;
} SmrCurrency;

typedef enum SmrUpgrade {
    SMR_UPGRADE_NONE, SMR_UPGRADE_ORBITAL, SMR_UPGRADE_EAGLE, SMR_UPGRADE_DEFENSIVE, SMR_UPGRADE_SUPPORT,
    SMR_UPGRADE_EXTRA_SLOT, SMR_UPGRADE_COUNT
} SmrUpgrade;
typedef struct SmrUpgradeTuning {
    unsigned price[CURRENCY_COUNT]; /* kCurrencies order. */
    double cooldown_percent, other_cooldown_percent;
    double cooldown_seconds, call_in_extra_seconds, rearm_seconds;
} SmrUpgradeTuning;
typedef struct SmrDestroyerStatus {
    unsigned balance[CURRENCY_COUNT];
    int available;
    SmrUpgrade selected, purchased;
    uint32_t extra;
    char extra_name[192];
} SmrDestroyerStatus;

enum { SMR_VANILLA_STRATAGEM_MAX = 149, SMR_MAX_EXTRA_CHOICES = SMR_VANILLA_STRATAGEM_MAX + 1024 };
typedef struct SmrExtraChoice {
    uint32_t type;
    const char* name;
    uint32_t category; /* HF_CATEGORY_... */
    uint32_t stable_id;
    uint32_t base;
    const char* icon;
} SmrExtraChoice;
typedef struct SmrExtraBrowseChoice {
    uint32_t type, category, stable_id, base;
    char name[192], icon[192];
} SmrExtraBrowseChoice;

/* Helldiver upgrades stack: one perk from each tier. */
typedef enum SmrHelldiverTier { SMR_TIER_PLUS, SMR_TIER_ELITE, SMR_TIER_SUPER, SMR_TIER_COUNT } SmrHelldiverTier;
static inline size_t SmrTierSample(size_t tier)
{
    return COMMON_SAMPLES + tier;
}
typedef enum SmrHelldiverPerk {
    SMR_PERK_NONE,
    SMR_PERK_PRIMARY_TRADEOFF, SMR_PERK_SECONDARY_TRADEOFF, SMR_PERK_GRENADE_KIT,
    SMR_PERK_ARMORED, SMR_PERK_SPRINTER, SMR_PERK_ENDURANCE,
    SMR_PERK_AUTO_STIM, SMR_PERK_FIELD_MEDIC, SMR_PERK_HELLNAUT,
    SMR_PERK_COUNT
} SmrHelldiverPerk;
static inline SmrHelldiverTier SmrPerkTier(SmrHelldiverPerk perk)
{
    return perk <= SMR_PERK_GRENADE_KIT ? SMR_TIER_PLUS : perk <= SMR_PERK_ENDURANCE ? SMR_TIER_ELITE : SMR_TIER_SUPER;
}
typedef struct SmrHelldiverTuning {
    unsigned price[CURRENCY_COUNT];
    double primary_ammo_percent, secondary_ammo_percent, throwables_percent;
    double armor_percent, sprint_percent, stamina_percent, movement_percent;
    double health_percent, cooldown_seconds, heal_per_second;
    double armor_level;
    int has_armor_level;
} SmrHelldiverTuning;
typedef struct SmrHelldiverStatus {
    unsigned balance[CURRENCY_COUNT];
    int available[SMR_TIER_COUNT];
    SmrHelldiverPerk selected[SMR_TIER_COUNT], purchased[SMR_TIER_COUNT];
} SmrHelldiverStatus;
typedef struct SmrAutoStimView {
    int visible;
    double cooldown_progress, ready_progress;
} SmrAutoStimView;
SmrAutoStimView SmrGetAutoStimView(void);

typedef enum SmrEquipmentOp {
    SMR_EQUIPMENT_SET, SMR_EQUIPMENT_PERCENT, SMR_EQUIPMENT_CAP
} SmrEquipmentOp;
typedef struct EquipmentEdit {
    HfRef target;
    HfField field;
    const char* path;
    double value;
    SmrEquipmentOp op;
    uint64_t package;
    int projectile;
    HfStat stat;
    uint64_t package2;
    uint32_t flags;
    int stat_edit, reference;
} EquipmentEdit;
typedef struct SmrEquipmentChoice {
    const char* key;
    const char* title;
    const char* description;
    EquipmentEdit* edits;
    size_t edit_count;
    unsigned price[CURRENCY_COUNT];
} SmrEquipmentChoice;
typedef struct SmrEquipmentGroup {
    uint32_t item;
    const char* weapon;
    const char* tier;
    SmrEquipmentChoice* choices;
    size_t count;
    SmrHelldiverTier tier_id;
} SmrEquipmentGroup;
enum { SMR_MAX_EQUIPMENT_TIERS = SMR_TIER_COUNT, SMR_MAX_EQUIPMENT_GROUPS = 256, SMR_MAX_EQUIPMENT_EDITS = 256 };
enum {
    SMR_EQUIPMENT_SLOTS = 3, SMR_WEAPON_UPGRADE_SLOTS = 2,
    SMR_MAX_EQUIPPED_TIERS = SMR_WEAPON_UPGRADE_SLOTS * SMR_MAX_EQUIPMENT_TIERS
};
typedef struct SmrEquipmentTierStatus {
    const SmrEquipmentGroup* group;
    unsigned selected, purchased; /* One-based choices; zero means none. */
    int available;
} SmrEquipmentTierStatus;
typedef struct SmrEquipmentStatus {
    SmrEquipmentTierStatus tiers[SMR_MAX_EQUIPPED_TIERS];
    size_t count;
    unsigned balance[CURRENCY_COUNT];
    int configured;
} SmrEquipmentStatus;
enum { SMR_CONFIG_SHARE_BYTES = (HF_SHARE_ROWS - 1) * HF_SHARE_VALUE_MAX };
typedef struct SmrConfigInput {
    const char* text;
    char* capture; /* Optional buffer of SMR_CONFIG_SHARE_BYTES + 1 bytes. */
} SmrConfigInput;
#ifdef __cplusplus
#define SMR_CONFIG_INPUT const SmrConfigInput* input = nullptr
#else
#define SMR_CONFIG_INPUT const SmrConfigInput* input
#endif
SmrEquipmentStatus SmrEquipment(void);
int SmrSelectEquipment(HfMod* mod, const SmrEquipmentGroup* group, unsigned choice);
const SmrEquipmentGroup* SmrAllEquipment(size_t* count, int* configured);
typedef struct SmrEquipmentCatalogue SmrEquipmentCatalogue;
int SmrLoadEquipmentConfig(SmrEquipmentCatalogue** catalogue, char* result, size_t size, SMR_CONFIG_INPUT);
const SmrEquipmentGroup* SmrEquipmentGroups(const SmrEquipmentCatalogue* catalogue, size_t* count);

typedef enum SmrStratagemEffect {
    SMR_STRAT_NONE, SMR_STRAT_AMMO, SMR_STRAT_HEALTH, SMR_STRAT_EAGLE_USE,
    SMR_STRAT_LASER_DAMAGE, SMR_STRAT_LASER_DURATION, SMR_STRAT_LASER_TRACKING, SMR_STRAT_RAILCANNON_REPEAT,
    SMR_STRAT_EAGLE_REPEAT, SMR_STRAT_EXOSUIT_HEALTH, SMR_STRAT_PATRIOT_BOLT_GUN,
    SMR_STRAT_GATLING_SLOW, SMR_STRAT_GATLING_FAST, SMR_STRAT_GATLING_COOLDOWN, SMR_STRAT_GATLING_STEADY,
    SMR_STRAT_JUMP_RAPID, SMR_STRAT_JUMP_RANGE, SMR_STRAT_JUMP_ASSAULT,
    SMR_STRAT_GATLING_CHAFF,
    SMR_STRAT_GATLING_HEAVY,
    SMR_STRAT_HOVER_HEAVY, SMR_STRAT_HOVER_LIGHT, SMR_STRAT_HOVER_ENGINE,
    SMR_STRAT_EFFECT_COUNT
} SmrStratagemEffect;
static inline int SmrIsGatlingTargeting(SmrStratagemEffect effect)
{
    return effect == SMR_STRAT_GATLING_CHAFF || effect == SMR_STRAT_GATLING_HEAVY;
}
enum { SMR_MAX_STRATAGEM_UPGRADE_ROWS = 27 };
typedef struct SmrSampleOverride { unsigned amount; int set; } SmrSampleOverride;
typedef enum SmrStratagemField {
    SMR_FIELD_SENTRY_CAPACITY, SMR_FIELD_SENTRY_HEAT, SMR_FIELD_HEALTH, SMR_FIELD_USES, SMR_FIELD_CALL_IN,
    SMR_FIELD_PATRIOT_PROJECTILE, SMR_FIELD_PATRIOT_FIRE_RATE, SMR_FIELD_PATRIOT_CAPACITY,
    SMR_FIELD_GATLING_INTERVAL, SMR_FIELD_GATLING_RANDOM_INTERVAL, SMR_FIELD_GATLING_SALVOS,
    SMR_FIELD_GATLING_AIM_MIN, SMR_FIELD_GATLING_AIM_MAX, SMR_FIELD_GATLING_SALVO_SCATTER,
    SMR_FIELD_GATLING_SCATTER, SMR_FIELD_COOLDOWN,
    SMR_FIELD_LASER_DURATION, SMR_FIELD_LASER_TRACKING, SMR_FIELD_LASER_DAMAGE, SMR_FIELD_LASER_DURABLE,
    SMR_FIELD_JUMP_RECHARGE, SMR_FIELD_JUMP_FORWARD, SMR_FIELD_JUMP_LAUNCH_FORWARD,
    SMR_FIELD_JUMP_VERTICAL, SMR_FIELD_JUMP_TAKEOFF, SMR_FIELD_JUMP_TAKEOFF_ALTERNATE,
    SMR_FIELD_JUMP_LAUNCH, SMR_FIELD_JUMP_SUSTAIN, SMR_FIELD_JUMP_SUSTAIN_FORWARD, SMR_FIELD_JUMP_SUSTAIN_THRUST,
    SMR_FIELD_JUMP_AIR_ACCELERATION, SMR_FIELD_JUMP_AIR_MAX_SPEED, SMR_FIELD_JUMP_SUSTAIN_START,
    SMR_FIELD_JUMP_DELAY, SMR_FIELD_JUMP_CUTOFF, SMR_FIELD_HOVER_DURATION, SMR_FIELD_HOVER_VERTICAL_RANGE,
    SMR_STRATAGEM_FIELD_COUNT
} SmrStratagemField;
typedef enum SmrStratagemOp {
    SMR_STRAT_OP_SET = SMR_EQUIPMENT_SET, SMR_STRAT_OP_PERCENT = SMR_EQUIPMENT_PERCENT,
    SMR_STRAT_OP_CAP = SMR_EQUIPMENT_CAP, SMR_STRAT_OP_ADD
} SmrStratagemOp;
enum { SMR_STRATAGEM_EDIT_LIMIT = 15, SMR_MAX_STRATAGEM_FIELD_OVERRIDES = 128 };
typedef struct SmrStratagemFieldOverride {
    double value;
    uint8_t row, effect, field, operation;
} SmrStratagemFieldOverride;
typedef struct SmrStratagemFieldEdit {
    double value;
    SmrStratagemField field;
    SmrStratagemOp operation;
    int overridden, conditional, enabled;
} SmrStratagemFieldEdit;
typedef enum SmrStratagemValue {
    SMR_STRAT_VALUE_AMOUNT, SMR_STRAT_VALUE_DURATION, SMR_STRAT_VALUE_TRACKING,
    SMR_STRAT_VALUE_DISTANCE_MIN, SMR_STRAT_VALUE_DISTANCE_MAX,
    SMR_STRAT_VALUE_ANGLE_MIN, SMR_STRAT_VALUE_ANGLE_MAX,
    SMR_STRAT_VALUE_JUMP_LAUNCH_TIME, SMR_STRAT_VALUE_JUMP_FORWARD_SPEED,
    SMR_STRAT_VALUE_JUMP_TAKEOFF_SPEED, SMR_STRAT_VALUE_JUMP_SUSTAIN_TIME,
    SMR_STRAT_VALUE_JUMP_SUSTAIN_RATIO, SMR_STRAT_VALUE_JUMP_SUSTAIN_THRUST,
    SMR_STRAT_VALUE_JUMP_AIR_ACCELERATION, SMR_STRAT_VALUE_JUMP_AIR_MAX_SPEED,
    SMR_STRAT_VALUE_JUMP_SUSTAIN_START, SMR_STRAT_VALUE_JUMP_SUSTAIN_DELAY,
    SMR_STRAT_VALUE_JUMP_SUSTAIN_CUTOFF, SMR_STRAT_VALUE_COUNT,
    SMR_STRAT_VALUE_PROJECTILE = SMR_STRAT_VALUE_AMOUNT,
    SMR_STRAT_VALUE_FIRE_RATE = SMR_STRAT_VALUE_DURATION,
    SMR_STRAT_VALUE_CAPACITY = SMR_STRAT_VALUE_TRACKING,
    SMR_STRAT_VALUE_COOLDOWN = SMR_STRAT_VALUE_DURATION,
    SMR_STRAT_VALUE_AIM_STEP_MIN = SMR_STRAT_VALUE_AMOUNT,
    SMR_STRAT_VALUE_AIM_STEP_MAX = SMR_STRAT_VALUE_DURATION,
    SMR_STRAT_VALUE_SALVO_SCATTER = SMR_STRAT_VALUE_TRACKING,
    SMR_STRAT_VALUE_TRACKING_SPEED = SMR_STRAT_VALUE_TRACKING,
    SMR_STRAT_VALUE_SHELL_SCATTER = SMR_STRAT_VALUE_DISTANCE_MIN,
    SMR_STRAT_VALUE_JUMP_VERTICAL = SMR_STRAT_VALUE_TRACKING,
    SMR_STRAT_VALUE_JUMP_LAUNCH = SMR_STRAT_VALUE_DISTANCE_MIN,
    SMR_STRAT_VALUE_JUMP_DELAY = SMR_STRAT_VALUE_DISTANCE_MAX,
    SMR_STRAT_VALUE_JUMP_VERTICAL_SPEED = SMR_STRAT_VALUE_ANGLE_MIN,
    SMR_STRAT_VALUE_JUMP_LAUNCH_RATIO = SMR_STRAT_VALUE_ANGLE_MAX
} SmrStratagemValue;
typedef struct SmrStratagemOverrides {
    double values[SMR_STRAT_VALUE_COUNT];
    unsigned set;
} SmrStratagemOverrides;
typedef struct SmrStratagemTuning {
    unsigned price[SMR_TIER_COUNT][CURRENCY_COUNT];
    double ammo_percent, health_percent, laser_bonus_percent, laser_penalty_percent;
    double eagle_call_in_extra_seconds, eagle_follow_up_delay_ms, railcannon_follow_up_delay_ms;
    double eagle_follow_up_distance_min, eagle_follow_up_distance_max;
    double eagle_follow_up_angle_min_degrees, eagle_follow_up_angle_max_degrees;
    unsigned eagle_uses;
    SmrSampleOverride sample_costs[SMR_MAX_STRATAGEM_UPGRADE_ROWS][SMR_STRAT_EFFECT_COUNT];
    SmrStratagemOverrides effects[SMR_MAX_STRATAGEM_UPGRADE_ROWS][SMR_STRAT_EFFECT_COUNT];
    SmrStratagemFieldOverride field_overrides[SMR_MAX_STRATAGEM_FIELD_OVERRIDES];
    unsigned field_override_count;
} SmrStratagemTuning;
static inline double SmrStratagemEffectValue(const SmrStratagemTuning* tuning, size_t index,
    SmrStratagemEffect effect, SmrStratagemValue field)
{
    const SmrStratagemOverrides* overrides = &tuning->effects[index][effect];
    if (overrides->set & (1u << field)) return overrides->values[field];
    switch (effect)
    {
    case SMR_STRAT_AMMO: return tuning->ammo_percent;
    case SMR_STRAT_HEALTH: return tuning->health_percent;
    case SMR_STRAT_EXOSUIT_HEALTH: return 25;
    case SMR_STRAT_PATRIOT_BOLT_GUN:
        return field == SMR_STRAT_VALUE_PROJECTILE ? HF_PROJECTILE_P40K_BOLT_PISTOL :
            field == SMR_STRAT_VALUE_FIRE_RATE ? 500 : 750;
    case SMR_STRAT_EAGLE_USE: return tuning->eagle_uses;
    case SMR_STRAT_RAILCANNON_REPEAT: return tuning->railcannon_follow_up_delay_ms;
    case SMR_STRAT_EAGLE_REPEAT:
        switch (field)
        {
        case SMR_STRAT_VALUE_DURATION: return tuning->eagle_follow_up_delay_ms;
        case SMR_STRAT_VALUE_DISTANCE_MIN: return tuning->eagle_follow_up_distance_min;
        case SMR_STRAT_VALUE_DISTANCE_MAX: return tuning->eagle_follow_up_distance_max;
        case SMR_STRAT_VALUE_ANGLE_MIN: return tuning->eagle_follow_up_angle_min_degrees;
        case SMR_STRAT_VALUE_ANGLE_MAX: return tuning->eagle_follow_up_angle_max_degrees;
        default: return tuning->eagle_call_in_extra_seconds;
        }
    case SMR_STRAT_GATLING_SLOW: return 50;
    case SMR_STRAT_GATLING_FAST:
    case SMR_STRAT_GATLING_COOLDOWN: return -50;
    case SMR_STRAT_GATLING_STEADY:
        return field == SMR_STRAT_VALUE_SALVO_SCATTER ? 2 : field == SMR_STRAT_VALUE_SHELL_SCATTER ? 10 : 0;
    case SMR_STRAT_GATLING_CHAFF:
    case SMR_STRAT_GATLING_HEAVY:
        return field == SMR_STRAT_VALUE_TRACKING_SPEED || field == SMR_STRAT_VALUE_COOLDOWN ? 20 : 35;
    case SMR_STRAT_JUMP_RAPID: return -25;
    case SMR_STRAT_JUMP_RANGE: return 25;
    case SMR_STRAT_HOVER_HEAVY:
    case SMR_STRAT_HOVER_ENGINE: return 50;
    case SMR_STRAT_HOVER_LIGHT: return -50;
    case SMR_STRAT_JUMP_ASSAULT:
        switch (field)
        {
        case SMR_STRAT_VALUE_COOLDOWN: return 3.5;
        case SMR_STRAT_VALUE_JUMP_VERTICAL_SPEED: return 28;
        case SMR_STRAT_VALUE_JUMP_LAUNCH_RATIO: return 0.1;
        case SMR_STRAT_VALUE_JUMP_LAUNCH_TIME: return 0.35;
        case SMR_STRAT_VALUE_JUMP_FORWARD_SPEED: return 5;
        case SMR_STRAT_VALUE_JUMP_TAKEOFF_SPEED: return 2;
        case SMR_STRAT_VALUE_JUMP_SUSTAIN_TIME: return 0.25;
        case SMR_STRAT_VALUE_JUMP_SUSTAIN_RATIO: return 0.1;
        case SMR_STRAT_VALUE_JUMP_SUSTAIN_THRUST: return 15;
        case SMR_STRAT_VALUE_JUMP_AIR_ACCELERATION: return 6;
        case SMR_STRAT_VALUE_JUMP_AIR_MAX_SPEED: return 6;
        case SMR_STRAT_VALUE_JUMP_SUSTAIN_START: return 15;
        case SMR_STRAT_VALUE_JUMP_SUSTAIN_DELAY: return 0.28;
        case SMR_STRAT_VALUE_JUMP_SUSTAIN_CUTOFF: return 10;
        default: return 0;
        }
    default:
        return ((effect == SMR_STRAT_LASER_DAMAGE && field == SMR_STRAT_VALUE_AMOUNT) ||
            (effect == SMR_STRAT_LASER_DURATION && field == SMR_STRAT_VALUE_DURATION) ||
            (effect == SMR_STRAT_LASER_TRACKING && field == SMR_STRAT_VALUE_TRACKING)) ?
            tuning->laser_bonus_percent : -tuning->laser_penalty_percent;
    }
}
static inline unsigned SmrStratagemPrice(const SmrStratagemTuning* tuning, size_t index, size_t tier,
    SmrStratagemEffect effect, size_t currency)
{
    SmrSampleOverride cost = tuning->sample_costs[index][effect];
    return cost.set && currency == SmrTierSample(tier) ? cost.amount : tuning->price[tier][currency];
}
typedef struct SmrStratagemRow {
    uint32_t type;
    size_t config_index;
    int eagle_repeat_available;
    SmrStratagemEffect first[SMR_TIER_COUNT], last[SMR_TIER_COUNT];
    SmrStratagemEffect selected[SMR_TIER_COUNT], purchased[SMR_TIER_COUNT];
} SmrStratagemRow;
typedef struct SmrStratagemStatus {
    SmrStratagemRow rows[SMR_MAX_STRATAGEM_UPGRADE_ROWS];
    size_t count;
    SmrStratagemTuning tuning;
    unsigned balance[CURRENCY_COUNT];
    int available, configured, railcannon_available, gatling_chaff_available;
} SmrStratagemStatus;
void SmrGetStratagems(SmrStratagemStatus* status, int all);
SmrStratagemStatus SmrStratagems(void);
SmrStratagemStatus SmrAllStratagems(void);
int SmrSelectStratagem(HfMod* mod, uint32_t type, SmrHelldiverTier tier, SmrStratagemEffect effect);
int SmrLoadStratagemConfig(SmrStratagemTuning* tuning, char* result, size_t size, SMR_CONFIG_INPUT);

SmrHelldiverStatus SmrHelldiver(HfMod* mod);
int SmrSelectHelldiver(HfMod* mod, SmrHelldiverTier tier, SmrHelldiverPerk perk);
const SmrHelldiverTuning* SmrGetHelldiverTuning(SmrHelldiverPerk perk);
int SmrLoadHelldiverConfig(SmrHelldiverTuning tuning[SMR_PERK_COUNT], char* result, size_t size, SMR_CONFIG_INPUT);

SmrDestroyerStatus SmrDestroyer(HfMod* mod);
int SmrSelectUpgrade(HfMod* mod, SmrUpgrade upgrade, uint32_t extra);
size_t SmrExtraChoices(SmrExtraChoice* choices, size_t capacity);
void SmrRequestExtraCatalogue(void);
size_t SmrExtraCatalogue(SmrExtraBrowseChoice* choices, size_t capacity, int* ready);
const char* SmrExtraName(uint32_t type);
const SmrUpgradeTuning* SmrGetUpgradeTuning(SmrUpgrade upgrade);
int SmrLoadUpgradeConfig(SmrUpgradeTuning tuning[SMR_UPGRADE_COUNT], char* result, size_t size, SMR_CONFIG_INPUT);

int SmrInit(const HfApi* api, HfMod* mod);
int SmrShopItem(size_t i, SmrItem* out);
int SmrPriceChoiceAt(size_t i, SmrPriceChoice* out);
int SmrLoadoutOpen(HfMod* mod);
int SmrQuoteLoadout(HfMod* mod, SmrLoadoutQuote* out);
int SmrBalance(unsigned* out);
void SmrMessage(char* out, size_t size);
typedef struct SmrSavedEquipmentPick {
    uint32_t item;
    SmrHelldiverTier tier;
    const char* choice;
} SmrSavedEquipmentPick;
typedef struct SmrSavedStratagemPick {
    uint32_t type;
    SmrHelldiverTier tier;
    SmrStratagemEffect effect;
} SmrSavedStratagemPick;
typedef struct SmrSavedUpgrades {
    SmrUpgrade destroyer;
    uint32_t extra, extra_stable;
    SmrHelldiverPerk helldiver[SMR_TIER_COUNT];
    const SmrSavedEquipmentPick* equipment;
    size_t equipment_count;
    const SmrSavedStratagemPick* stratagems;
    size_t stratagem_count;
} SmrSavedUpgrades;
int SmrApplyUpgradeLoadout(HfMod* mod, const SmrSavedUpgrades* saved, unsigned* skipped);
int SmrClearUpgradeSelection(HfMod* mod);
typedef enum SmrCheckoutAction {
    SMR_CHECKOUT_BLOCKED, SMR_CHECKOUT_PURCHASE, SMR_CHECKOUT_CONTINUE
} SmrCheckoutAction;
int SmrConfirmCheckout(HfMod* mod, SmrCheckoutAction action);
SmrCheckoutAction SmrCheckout(unsigned* gear_cost, unsigned upgrade_price[CURRENCY_COUNT], int* pending);
static inline uint64_t SmrRequisitionDue(unsigned gear_cost, const unsigned upgrade_price[CURRENCY_COUNT])
{
    return (uint64_t)gear_cost + upgrade_price[REQUISITION_SLIPS];
}
int SmrCheckoutComplete(void);
int SmrTakeCheckoutRequest(void);
void SmrFinishCheckout(int ready);
int SmrLoadPrices(const char* const* names, unsigned* prices, size_t count, char* result, size_t size, SMR_CONFIG_INPUT);
int SmrLoadLiveValues(int prices, const char* const* names, unsigned* values, size_t count,
    size_t builtin_count, const char* const* modded_enemy_titles, char* result, size_t size, SMR_CONFIG_INPUT);
typedef enum SmrConfigApplyState {
    SMR_CONFIG_UNCHANGED, SMR_CONFIG_PENDING, SMR_CONFIG_APPLIED, SMR_CONFIG_RESTART, SMR_CONFIG_FAILED
} SmrConfigApplyState;
void SmrRequestConfigApply(HfMod* mod, const char* name);
SmrConfigApplyState SmrConfigApplyStatus(const char* name, char* result, size_t size);
void SmrSetHostConfigSharing(int enabled);
int SmrUsingHostConfig(void);
/* Hold across frontend uses of tuning/catalogue pointers, before taking shop_lock. */
void SmrLockConfigRead(void);
void SmrUnlockConfigRead(void);
void SmrEnsureConfigFiles(HfMod* mod);
const char* SmrConfigAttention(void);
void SmrAcknowledgeConfigAttention(void);
int SmrLoadModdedContent(HfMod* mod, AccessItem* items, const char** item_keys, size_t* item_count,
    unsigned* declared_prices, SmrModdedEnemy* enemies, size_t* enemy_count, unsigned* declared_rewards,
    const char* const* builtin_enemy_names,
    size_t builtin_enemy_count, char* result, size_t size);
/* Kill rewards: an enemy missing from kill-rewards.json is worth the default; 0 excludes it. */
enum {
    SMR_KILL_DEFAULT_VALUE = 1, SMR_KILL_MAX_VALUE = 1000000, SMR_KILL_BONUS_PERCENT = 5,
    SMR_KILL_REDUCED_PERCENT = 20, SMR_TIME_REWARD_MAX_RATE = 1000000
};
int SmrLoadKillRewards(const char* const* names, unsigned* values, size_t count, char* result, size_t size, SMR_CONFIG_INPUT);
int SmrLoadMissionRewards(unsigned* rate, char* result, size_t size, SMR_CONFIG_INPUT);
/* The last counted kill: Requisition with this mission's projected reward before and after it, capped. base is the
 * amount without this mission's kills. sequence changes with each kill and is 0 before the first. */
typedef struct SmrKillNotice { uint32_t sequence; unsigned base, before, after; uint64_t recorded_at; } SmrKillNotice;
void SmrLastKill(SmrKillNotice* out);
typedef enum SmrKillOutcome {
    SMR_KILL_OUTCOME_UNKNOWN, SMR_KILL_OUTCOME_NORMAL, SMR_KILL_OUTCOME_ABANDONED, SMR_KILL_OUTCOME_FAILED
} SmrKillOutcome;
/* earned is the kill reward before the wallet cap; time_bonus is paid separately from it. */
typedef struct SmrKillSummary {
    uint32_t sequence;
    unsigned team_kills, own_kills, players;
    uint64_t team, mine, share, bonus, earned;
    SmrKillOutcome outcome;
    uint64_t time_bonus;
    unsigned time_left_seconds;
} SmrKillSummary;
void SmrLastKillSummary(SmrKillSummary* out);
int SmrLoadExchangeRates(unsigned points[CURRENCY_COUNT], char* result, size_t size, SMR_CONFIG_INPUT);
#undef SMR_CONFIG_INPUT
int SmrCurrencyItem(size_t i, SmrCurrency* out);
int SmrExchangeQuote(size_t from, size_t to, unsigned batches, unsigned* debit, unsigned* credit);
int SmrExchange(HfMod* mod, size_t from, size_t to, unsigned batches);

#ifdef __cplusplus
}
#endif
