#include "stratagem_catalog.h"

enum { STRATAGEM_EDIT_LIMIT = 4 };
_Static_assert(STRATAGEM_UPGRADE_COUNT <= SMR_MAX_STRATAGEM_UPGRADE_ROWS, "Stratagem checkout capacity");

static const HfField kSentryCapacity = HF_FIELD(WeaponMagazine, capacity);
static const HfField kSentryHeat = HF_FIELD(WeaponHeat, capacity);
static const HfField kSentryHealth = HF_FIELD(Health, health);
static const HfField kLaserDuration = HF_FIELD(OrbitalAbility, duration);
static const HfField kLaserTracking = HF_FIELD(OrbitalAbility, movement_speed);
static const HfField kLaserDamage = HF_FIELD(DamageInfo, standard_damage);
static const HfField kLaserDurable = HF_FIELD(DamageInfo, durable_damage);
enum { ORBITAL_LASER_DAMAGE = 513 };

typedef struct StratagemEdit {
    HfRef target;
    const HfField* field;
    HfValue value;
} StratagemEdit;
static struct {
    StratagemEdit edits[STRATAGEM_EDIT_LIMIT];
    size_t count;
    int applied;
} stratagem_active[SMR_MAX_STRATAGEM_UPGRADE_ROWS][SMR_TIER_COUNT];
static SmrStratagemTuning stratagem_tuning;
static int stratagem_config_loaded;
static int railcannon_checkout_available;

static int StratagemSelectionOpen(void)
{
    return stratagem_config_loaded && checkout_valid && upgrade_funds_ready && !shop_failed && TierSelectionOpen();
}

SmrStratagemStatus SmrStratagems(void)
{
    SmrStratagemStatus status = {0};
    AcquireSRWLockShared(&shop_lock);
    status.configured = stratagem_config_loaded;
    status.available = StratagemSelectionOpen();
    status.railcannon_available = railcannon_checkout_available;
    status.tuning = stratagem_tuning;
    memcpy(status.balance, currency_amount, sizeof status.balance);
    for (size_t i = 0; i < STRATAGEM_UPGRADE_COUNT; ++i)
    {
        const StratagemUpgrade* upgrade = &kStratagemUpgrades[i];
        if (!SmrItemSetHas(&checkout_stratagems, upgrade->type)) continue;
        SmrStratagemRow* row = &status.rows[status.count++];
        row->type = upgrade->type;
        row->config_index = i;
        memcpy(row->first, upgrade->first, sizeof row->first);
        memcpy(row->last, upgrade->last, sizeof row->last);
        memcpy(row->selected, stratagem_selected.rows[i], sizeof row->selected);
        memcpy(row->purchased, stratagem_purchased.rows[i], sizeof row->purchased);
    }
    ReleaseSRWLockShared(&shop_lock);
    return status;
}

int SmrSelectStratagem(HfMod* mod, uint32_t type, SmrHelldiverTier tier, SmrStratagemEffect effect)
{
    int on_ship = HF_API(mod)->game_state(mod) == HF_STATE_SHIP;
    int allowed = 0;
    AcquireSRWLockExclusive(&shop_lock);
    for (size_t i = 0; on_ship && (unsigned)tier < SMR_TIER_COUNT && StratagemSelectionOpen() &&
        i < STRATAGEM_UPGRADE_COUNT; ++i)
    {
        const StratagemUpgrade* upgrade = &kStratagemUpgrades[i];
        if (type != upgrade->type || !SmrItemSetHas(&checkout_stratagems, type) || !upgrade->first[tier] ||
            stratagem_purchased.rows[i][tier] || (effect == SMR_STRAT_RAILCANNON_REPEAT && !railcannon_checkout_available) ||
            (effect && (effect < upgrade->first[tier] || effect > upgrade->last[tier]))) continue;
        stratagem_selected.rows[i][tier] = effect;
        allowed = 1;
        break;
    }
    ReleaseSRWLockExclusive(&shop_lock);
    if (!allowed) ShopMessage(mod, "Stratagem upgrade selection unavailable for the current loadout.");
    return allowed;
}

static void PruneStratagemSelection(void)
{
    for (size_t i = 0; i < STRATAGEM_UPGRADE_COUNT; ++i)
        if (!checkout_valid || !SmrItemSetHas(&checkout_stratagems, kStratagemUpgrades[i].type))
            memset(stratagem_selected.rows[i], 0, sizeof stratagem_selected.rows[i]);
}

static int StratagemPicksAny(const StratagemPicks* picks)
{
    for (size_t i = 0; i < STRATAGEM_UPGRADE_COUNT; ++i)
        for (size_t tier = 0; tier < SMR_TIER_COUNT; ++tier)
            if (picks->rows[i][tier]) return 1;
    return 0;
}

static SmrItemSet StratagemPurchaseTypes(const StratagemPicks* picks)
{
    SmrItemSet types = {0};
    for (size_t i = 0; i < STRATAGEM_UPGRADE_COUNT; ++i)
        for (size_t tier = 0; tier < SMR_TIER_COUNT; ++tier)
            if (picks->rows[i][tier]) SmrItemSetAdd(&types, kStratagemUpgrades[i].type);
    return types;
}

static int AddStratagemEdit(HfMod* mod, HfRef target, const HfField* field, double factor, double add,
    StratagemEdit* edits, size_t* count)
{
    HfLiveValue current;
    if (*count >= STRATAGEM_EDIT_LIMIT || !HF_API(mod)->get_live(mod, target, field, &current)) return 0;
    const double max = field->type == HF_TYPE_U32 ? (double)UINT32_MAX :
        field->type == HF_TYPE_I32 ? (double)INT32_MAX : FLT_MAX;
    double value = current.now.number * factor + add;
    if (!(current.now.number >= 0 && value >= 0 && value <= max)) return 0;
    if (field->type != HF_TYPE_F32) value = round(value);
    if (field == &kUses && value >= UINT32_MAX) return 0;
    edits[(*count)++] = (StratagemEdit){target, field, {field->type, value}};
    return 1;
}

static int PlanStratagem(HfMod* mod, size_t index, SmrStratagemEffect effect,
    StratagemEdit* edits, size_t* count)
{
    *count = 0;
    const StratagemUpgrade* upgrade = &kStratagemUpgrades[index];
    const HfRef payload = upgrade->payload;
    const double amount = SmrStratagemEffectValue(&stratagem_tuning, index, effect, SMR_STRAT_VALUE_AMOUNT);
    switch (effect)
    {
    case SMR_STRAT_AMMO:
        return AddStratagemEdit(mod, payload, upgrade->type == HF_STRATAGEM_ALAS98_LASER_SENTRY ?
            &kSentryHeat : &kSentryCapacity, 1 + amount / 100, 0, edits, count);
    case SMR_STRAT_HEALTH:
        return AddStratagemEdit(mod, payload, &kSentryHealth, 1 + amount / 100, 0, edits, count);
    case SMR_STRAT_EAGLE_USE:
        return AddStratagemEdit(mod, upgrade->type, &kUses, 1, amount, edits, count);
    case SMR_STRAT_RAILCANNON_REPEAT:
        return RailcannonAvailable(mod);
    case SMR_STRAT_LASER_DAMAGE:
    case SMR_STRAT_LASER_DURATION:
    case SMR_STRAT_LASER_TRACKING:
    {
        const double duration = SmrStratagemEffectValue(&stratagem_tuning, index, effect, SMR_STRAT_VALUE_DURATION);
        const double tracking = SmrStratagemEffectValue(&stratagem_tuning, index, effect, SMR_STRAT_VALUE_TRACKING);
        return AddStratagemEdit(mod, payload, &kLaserDuration, 1 + duration / 100, 0, edits, count) &&
            AddStratagemEdit(mod, payload, &kLaserTracking, 1 + tracking / 100, 0, edits, count) &&
            AddStratagemEdit(mod, ORBITAL_LASER_DAMAGE, &kLaserDamage, 1 + amount / 100, 0, edits, count) &&
            AddStratagemEdit(mod, ORBITAL_LASER_DAMAGE, &kLaserDurable, 1 + amount / 100, 0, edits, count);
    }
    default:
        return 0;
    }
}

static int CanApplyStratagems(HfMod* mod, const SmrItemSet* equipped, const StratagemPicks* picks)
{
    for (size_t i = 0; i < STRATAGEM_UPGRADE_COUNT; ++i)
        for (size_t tier = 0; tier < SMR_TIER_COUNT; ++tier)
        {
            const SmrStratagemEffect effect = picks->rows[i][tier];
            if (!effect) continue;
            const StratagemUpgrade* upgrade = &kStratagemUpgrades[i];
            StratagemEdit edits[STRATAGEM_EDIT_LIMIT];
            size_t count;
            if (!stratagem_config_loaded || !SmrItemSetHas(equipped, upgrade->type) ||
                effect < upgrade->first[tier] || effect > upgrade->last[tier] ||
                !PlanStratagem(mod, i, effect, edits, &count))
            {
                HF_API(mod)->log(mod, "%s upgrade unavailable at checkout (tier %u).",
                    SmrExtraName(upgrade->type), (unsigned)tier + 1);
                return 0;
            }
        }
    return 1;
}

static void UndoStratagemEdits(HfMod* mod, const StratagemEdit* edits, size_t count)
{
    while (count)
    {
        const StratagemEdit* edit = &edits[--count];
        if (!HF_API(mod)->set_live(mod, edit->target, edit->field, NULL, 0))
            HF_API(mod)->log(mod, "Could not restore stratagem field %s+%u.", edit->field->component, edit->field->offset);
    }
}

static void ApplyStratagems(HfMod* mod, const uint32_t* types, uint32_t slots, int preparing)
{
    StratagemPicks picks;
    AcquireSRWLockShared(&shop_lock);
    picks = stratagem_purchased;
    ReleaseSRWLockShared(&shop_lock);
    for (size_t i = 0; i < STRATAGEM_UPGRADE_COUNT; ++i)
    {
        const StratagemUpgrade* upgrade = &kStratagemUpgrades[i];
        if (!ContainsPick(types, slots, upgrade->type)) continue;
        for (size_t tier = 0; tier < SMR_TIER_COUNT; ++tier)
        {
            const SmrStratagemEffect effect = picks.rows[i][tier];
            if (!effect || stratagem_active[i][tier].applied || (effect == SMR_STRAT_RAILCANNON_REPEAT && preparing))
                continue;
            if (effect == SMR_STRAT_EAGLE_USE && !preparing)
            {
                ShopMessage(mod, "Too late to change Eagle uses; purchase retained for a later mission.");
                continue;
            }
            StratagemEdit* edits = stratagem_active[i][tier].edits;
            size_t count, applied = 0;
            if (PlanStratagem(mod, i, effect, edits, &count))
            {
                for (; applied < count; ++applied)
                    if (!HF_API(mod)->set_live(mod, edits[applied].target, edits[applied].field, &edits[applied].value, 0))
                        break;
                if (applied == count)
                {
                    stratagem_active[i][tier].count = count;
                    stratagem_active[i][tier].applied = 1;
                    if (effect == SMR_STRAT_RAILCANNON_REPEAT)
                        railcannon_delay_ms = (unsigned)SmrStratagemEffectValue(&stratagem_tuning, i, effect,
                            SMR_STRAT_VALUE_AMOUNT);
                    HF_API(mod)->log(mod, "%s upgrade active (tier %u).", SmrExtraName(upgrade->type), (unsigned)tier + 1);
                    continue;
                }
            }
            UndoStratagemEdits(mod, edits, applied);
            if (!preparing) ShopMessage(mod, "Stratagem upgrade could not be applied; purchase retained for a later mission.");
        }
    }
}

static void FinishStratagems(HfMod* mod, int consume)
{
    FinishRailcannon(mod);
    for (size_t i = 0; i < STRATAGEM_UPGRADE_COUNT; ++i)
        for (size_t tier = 0; tier < SMR_TIER_COUNT; ++tier)
        {
            size_t count = stratagem_active[i][tier].count;
            if (!stratagem_active[i][tier].applied) continue;
            UndoStratagemEdits(mod, stratagem_active[i][tier].edits, count);
            stratagem_active[i][tier].count = 0;
            stratagem_active[i][tier].applied = 0;
            if (consume)
            {
                AcquireSRWLockExclusive(&shop_lock);
                stratagem_purchased.rows[i][tier] = SMR_STRAT_NONE;
                ReleaseSRWLockExclusive(&shop_lock);
            }
        }
}
