#include "stratagem_catalog.h"

enum {
    STRATAGEM_EDIT_LIMIT = 4,
    STRATAGEM_USES_FOR = 0x879550, STRATAGEM_USES_LOAD = 0x66F102, STRATAGEM_CUSTOMIZATION = 0x33264F8
};
_Static_assert(STRATAGEM_UPGRADE_COUNT <= SMR_MAX_STRATAGEM_UPGRADE_ROWS, "Stratagem checkout capacity");

static const HfField kSentryCapacity = HF_FIELD(WeaponMagazine, capacity);
static const HfField kSentryHeat = HF_FIELD(WeaponHeat, capacity);
static const HfField kPayloadHealth = HF_FIELD(Health, health);
static const HfRef kPatriotRightGun = UINT64_C(0x08F6089289C83D22);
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
enum { ORBITAL_LASER_DAMAGE = 513 };

typedef struct StratagemEdit {
    HfRef target;
    const HfField* field;
    HfValue value;
} StratagemEdit;
typedef struct StratagemUpgradeState {
    StratagemEdit edits[STRATAGEM_EDIT_LIMIT];
    size_t count;
    int applied, needs_starting_uses;
} StratagemUpgradeState;
static StratagemUpgradeState stratagem_active[SMR_MAX_STRATAGEM_UPGRADE_ROWS][SMR_TIER_COUNT];
static SmrStratagemTuning stratagem_tuning;
static int stratagem_config_loaded;
static int railcannon_checkout_available;
static SmrItemSet eagle_checkout_available;
static uint32_t (*stratagem_uses_for)(uintptr_t customization, uint64_t peer, uint32_t type, char flag);

static const HfValue* GatlingCooldownEdit(void)
{
    for (size_t i = 0; i < STRATAGEM_UPGRADE_COUNT; ++i)
    {
        if (kStratagemUpgrades[i].type != HF_STRATAGEM_ORBITAL_GATLING_BARRAGE) continue;
        const StratagemUpgradeState* active = &stratagem_active[i][SMR_TIER_ELITE];
        for (size_t j = 0; j < active->count; ++j)
            if (active->edits[j].field == &kCooldown) return &active->edits[j].value;
        break;
    }
    return NULL;
}

static void InitEagleUses(HfMod* mod)
{
    const HfApi* api = HF_API(mod);
    const uintptr_t game = api->module_base("game.dll", NULL);
    if (!api->write_u32_if || !game ||
        !api->code_matches(game + STRATAGEM_USES_FOR, "40 53 55 56 57 41 56 48 81 EC 40 0A 00 00") ||
        !api->code_matches(game + STRATAGEM_USES_LOAD, "48 8B 0D EF 73 CB 02") ||
        !api->code_matches(game + 0x135C32E, "8B 94 1F C0 01 00 00"))
    {
        api->log(mod, "Extra Eagle Use unavailable: native starting charge calculation or slot layout did not match.");
        return;
    }
    stratagem_uses_for = (uint32_t (*)(uintptr_t, uint64_t, uint32_t, char))(game + STRATAGEM_USES_FOR);
}

static SmrItemSet EagleCheckoutTypes(HfMod* mod)
{
    SmrItemSet ready = {0};
    for (size_t i = 0; i < STRATAGEM_UPGRADE_COUNT; ++i)
    {
        const StratagemUpgrade* upgrade = &kStratagemUpgrades[i];
        if (upgrade->first[SMR_TIER_SUPER] == SMR_STRAT_EAGLE_REPEAT && EagleFollowupAvailable(mod, upgrade->type))
            SmrItemSetAdd(&ready, upgrade->type);
    }
    return ready;
}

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
    status.tuning = stratagem_tuning;
    memcpy(status.balance, currency_amount, sizeof status.balance);
    const SmrItemSet equipped = WithExtraStratagem(checkout_stratagems);
    status.railcannon_available = railcannon_checkout_available &&
        SmrItemSetHas(&equipped, HF_STRATAGEM_ORBITAL_RAILCANNON_STRIKE);
    for (size_t i = 0; i < STRATAGEM_UPGRADE_COUNT; ++i)
    {
        const StratagemUpgrade* upgrade = &kStratagemUpgrades[i];
        if (!SmrItemSetHas(&equipped, upgrade->type)) continue;
        SmrStratagemRow* row = &status.rows[status.count++];
        row->type = upgrade->type;
        row->config_index = i;
        row->eagle_repeat_available = SmrItemSetHas(&eagle_checkout_available, upgrade->type);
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
    const SmrItemSet equipped = WithExtraStratagem(checkout_stratagems);
    for (size_t i = 0; on_ship && (unsigned)tier < SMR_TIER_COUNT && StratagemSelectionOpen() &&
        i < STRATAGEM_UPGRADE_COUNT; ++i)
    {
        const StratagemUpgrade* upgrade = &kStratagemUpgrades[i];
        if (type != upgrade->type || !SmrItemSetHas(&equipped, type) || !upgrade->first[tier] ||
            stratagem_purchased.rows[i][tier] || (effect == SMR_STRAT_RAILCANNON_REPEAT && !railcannon_checkout_available) ||
            (effect == SMR_STRAT_EAGLE_REPEAT && !SmrItemSetHas(&eagle_checkout_available, type)) ||
            (effect && (effect < upgrade->first[tier] || effect > upgrade->last[tier]))) continue;
        stratagem_selected.rows[i][tier] = effect;
        allowed = 1;
        break;
    }
    ReleaseSRWLockExclusive(&shop_lock);
    if (!allowed) ShopMessage(mod, SMR_TEXT_STRATAGEM_SELECTION_UNAVAILABLE);
    return allowed;
}

static void PruneStratagemSelection(void)
{
    const SmrItemSet equipped = WithExtraStratagem(checkout_stratagems);
    for (size_t i = 0; i < STRATAGEM_UPGRADE_COUNT; ++i)
        if (!checkout_valid || !SmrItemSetHas(&equipped, kStratagemUpgrades[i].type))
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
    if (field == &kGatlingSalvos)
    {
        if (current.now.number < 1) return 0;
        if (value < 1) value = 1;
    }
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
    case SMR_STRAT_EXOSUIT_HEALTH:
        return AddStratagemEdit(mod, payload, &kPayloadHealth, 1 + amount / 100, 0, edits, count);
    case SMR_STRAT_PATRIOT_BOLT_GUN:
    {
        const double fire_rate = SmrStratagemEffectValue(&stratagem_tuning, index, effect, SMR_STRAT_VALUE_FIRE_RATE);
        const double capacity = SmrStratagemEffectValue(&stratagem_tuning, index, effect, SMR_STRAT_VALUE_CAPACITY);
        return AddStratagemEdit(mod, kPatriotRightGun, &kPatriotProjectile, 0, amount, edits, count) &&
            AddStratagemEdit(mod, kPatriotRightGun, &kPatriotFireRate, 0, fire_rate, edits, count) &&
            AddStratagemEdit(mod, kPatriotRightGun, &kPatriotCapacity, 0, capacity, edits, count);
    }
    case SMR_STRAT_EAGLE_USE:
        return stratagem_uses_for && AddStratagemEdit(mod, upgrade->type, &kUses, 1, amount, edits, count);
    case SMR_STRAT_EAGLE_REPEAT:
        return EagleFollowupAvailable(mod, upgrade->type) &&
            AddStratagemEdit(mod, upgrade->type, &kCallIn, 1, amount, edits, count);
    case SMR_STRAT_RAILCANNON_REPEAT:
        return RailcannonAvailable(mod);
    case SMR_STRAT_GATLING_SLOW:
    case SMR_STRAT_GATLING_FAST:
        return AddStratagemEdit(mod, payload, &kGatlingInterval, 1 + amount / 100, 0, edits, count) &&
            AddStratagemEdit(mod, payload, &kGatlingRandomInterval, 1 + amount / 100, 0, edits, count);
    case SMR_STRAT_GATLING_COOLDOWN:
    {
        const double cooldown = SmrStratagemEffectValue(&stratagem_tuning, index, effect, SMR_STRAT_VALUE_COOLDOWN);
        return AddStratagemEdit(mod, payload, &kGatlingSalvos, 1 + amount / 100, 0, edits, count) &&
            AddStratagemEdit(mod, upgrade->type, &kCooldown, 1 + cooldown / 100, 0, edits, count);
    }
    case SMR_STRAT_GATLING_STEADY:
        return AddStratagemEdit(mod, payload, &kGatlingAimMin, 0, amount, edits, count) &&
            AddStratagemEdit(mod, payload, &kGatlingAimMax, 0,
                SmrStratagemEffectValue(&stratagem_tuning, index, effect, SMR_STRAT_VALUE_AIM_STEP_MAX), edits, count) &&
            AddStratagemEdit(mod, payload, &kGatlingSalvoScatter, 0,
                SmrStratagemEffectValue(&stratagem_tuning, index, effect, SMR_STRAT_VALUE_SALVO_SCATTER), edits, count) &&
            AddStratagemEdit(mod, payload, &kGatlingScatter, 0,
                SmrStratagemEffectValue(&stratagem_tuning, index, effect, SMR_STRAT_VALUE_SHELL_SCATTER), edits, count);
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

static int ApplyEagleStartingUses(HfMod* mod, uintptr_t loadout, const uint32_t* types, uint32_t slots, uint32_t type)
{
    const HfApi* api = HF_API(mod);
    const uint64_t peer = LocalPeer(mod);
    const uintptr_t customization = Pointer(api, game_base + STRATAGEM_CUSTOMIZATION);
    if (!peer || !customization) return 0;
    /* The starting counter can be cached before the settings edit. Use the game's adjusted total,
       not an increment, so native ship bonuses and an already-upgraded counter are preserved. */
    const uint32_t expected = stratagem_uses_for(customization, peer, type, 0);
    if (!expected || expected == UINT32_MAX) return 0;
    for (uint32_t i = 0; i < slots; ++i)
    {
        if (types[i] != type) continue;
        const uintptr_t slot = loadout + STRATAGEM_SLOTS + i * STRATAGEM_STRIDE;
        ExtraGrantEntry entry;
        if (api->read(slot, &entry, sizeof entry) || entry.type != type) return 0;
        if (entry.mission_grant) continue;
        if (entry.uses >= expected) return 1;
        if (!entry.uses || api->write_u32_if(mod, slot + offsetof(ExtraGrantEntry, uses), entry.uses, expected))
            return 0;
        api->log(mod, "Eagle %u starting uses: %u -> %u.", type, entry.uses, expected);
        return 1;
    }
    return 0;
}

static int AddGrantedEagleUses(HfMod* mod, uintptr_t slot, uint32_t type, uint32_t extra)
{
    const HfApi* api = HF_API(mod);
    ExtraGrantEntry entry;
    if (api->read(slot, &entry, sizeof entry) || entry.type != type || !entry.mission_grant ||
        !entry.uses || entry.uses >= UINT32_MAX - extra ||
        api->write_u32_if(mod, slot + offsetof(ExtraGrantEntry, uses), entry.uses, entry.uses + extra))
        return 0;
    api->log(mod, "Extra slot Eagle %u starting uses: %u -> %u.", type, entry.uses, entry.uses + extra);
    return 1;
}

static void ApplyStratagems(HfMod* mod, uintptr_t loadout, const uint32_t* types, uint32_t slots, int preparing,
    uintptr_t granted_slot)
{
    StratagemPicks picks;
    AcquireSRWLockShared(&shop_lock);
    picks = stratagem_purchased;
    ReleaseSRWLockShared(&shop_lock);
    for (size_t i = 0; i < STRATAGEM_UPGRADE_COUNT; ++i)
    {
        const StratagemUpgrade* upgrade = &kStratagemUpgrades[i];
        const int equipped = ContainsPick(types, slots, upgrade->type);
        for (size_t tier = 0; tier < SMR_TIER_COUNT; ++tier)
        {
            const SmrStratagemEffect effect = picks.rows[i][tier];
            StratagemUpgradeState* active = &stratagem_active[i][tier];
            if (effect == SMR_STRAT_EAGLE_USE && !preparing && !granted_slot)
            {
                if (active->needs_starting_uses)
                {
                    if (equipped && ApplyEagleStartingUses(mod, loadout, types, slots, upgrade->type))
                        active->needs_starting_uses = 0;
                    else
                    {
                        UndoStratagemEdits(mod, active->edits, active->count);
                        *active = (StratagemUpgradeState){0};
                        ShopMessage(mod, SMR_TEXT_EAGLE_USES_FAILED);
                    }
                }
                else if (equipped && !active->applied)
                    ShopMessage(mod, SMR_TEXT_EAGLE_USES_TOO_LATE);
                continue;
            }
            if (!equipped || !effect || active->applied || (effect == SMR_STRAT_RAILCANNON_REPEAT && preparing))
                continue;
            StratagemEdit* edits = active->edits;
            size_t count, applied = 0;
            if (PlanStratagem(mod, i, effect, edits, &count))
            {
                for (; applied < count; ++applied)
                    if (!HF_API(mod)->set_live(mod, edits[applied].target, edits[applied].field, &edits[applied].value, 0))
                        break;
                if (applied == count)
                {
                    // The grant has already cached its stock charges; preserve them and add only the purchased uses.
                    if (effect == SMR_STRAT_EAGLE_USE && granted_slot &&
                        !AddGrantedEagleUses(mod, granted_slot, upgrade->type, (uint32_t)SmrStratagemEffectValue(
                            &stratagem_tuning, i, effect, SMR_STRAT_VALUE_AMOUNT)))
                    {
                        UndoStratagemEdits(mod, edits, applied);
                        ShopMessage(mod, SMR_TEXT_EAGLE_USES_FAILED);
                        continue;
                    }
                    active->count = count;
                    active->applied = 1;
                    active->needs_starting_uses = effect == SMR_STRAT_EAGLE_USE && !granted_slot;
                    if (effect == SMR_STRAT_RAILCANNON_REPEAT)
                        railcannon_delay_ms = (unsigned)SmrStratagemEffectValue(&stratagem_tuning, i, effect,
                            SMR_STRAT_VALUE_AMOUNT);
                    if (effect == SMR_STRAT_EAGLE_REPEAT)
                        eagle_delay[upgrade->type] = (unsigned)SmrStratagemEffectValue(&stratagem_tuning, i, effect,
                            SMR_STRAT_VALUE_DURATION);
                    HF_API(mod)->log(mod, "%s upgrade active (tier %u).", SmrExtraName(upgrade->type), (unsigned)tier + 1);
                    continue;
                }
            }
            UndoStratagemEdits(mod, edits, applied);
            if (!preparing) ShopMessage(mod, SMR_TEXT_STRATAGEM_APPLY_FAILED);
        }
    }
}

static void FinishStratagems(HfMod* mod, int consume)
{
    FinishRailcannon(mod);
    FinishEagles(mod);
    for (size_t i = 0; i < STRATAGEM_UPGRADE_COUNT; ++i)
        for (size_t tier = 0; tier < SMR_TIER_COUNT; ++tier)
        {
            StratagemUpgradeState* active = &stratagem_active[i][tier];
            if (!active->applied) continue;
            const int used = !active->needs_starting_uses;
            UndoStratagemEdits(mod, active->edits, active->count);
            *active = (StratagemUpgradeState){0};
            if (consume && used)
            {
                AcquireSRWLockExclusive(&shop_lock);
                stratagem_purchased.rows[i][tier] = SMR_STRAT_NONE;
                ReleaseSRWLockExclusive(&shop_lock);
            }
        }
}
