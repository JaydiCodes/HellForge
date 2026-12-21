#include "stratagem_catalog.h"

enum {
    STRATAGEM_EDIT_LIMIT = SMR_STRATAGEM_EDIT_LIMIT,
    STRATAGEM_USES_FOR = 0x879550, STRATAGEM_USES_LOAD = 0x66F102, STRATAGEM_CUSTOMIZATION = 0x33264F8
};
_Static_assert(STRATAGEM_UPGRADE_COUNT <= SMR_MAX_STRATAGEM_UPGRADE_ROWS, "Stratagem checkout capacity");

typedef struct StratagemEdit {
    HfRef target;
    const HfField* field;
    HfValue value;
    double before;
} StratagemEdit;
typedef struct StratagemUpgradeState {
    StratagemEdit edits[STRATAGEM_EDIT_LIMIT];
    size_t count;
    int applied, needs_starting_uses;
} StratagemUpgradeState;
static StratagemUpgradeState stratagem_active[SMR_MAX_STRATAGEM_UPGRADE_ROWS][SMR_TIER_COUNT];
static SmrStratagemTuning stratagem_tuning;
static int stratagem_config_loaded;
static int railcannon_checkout_available, gatling_chaff_checkout_available;
static SmrItemSet eagle_checkout_available;
static uint32_t (*stratagem_uses_for)(uintptr_t customization, uint64_t peer, uint32_t type, char flag);

static const HfValue* GatlingCooldownEdit(void)
{
    for (size_t i = 0; i < STRATAGEM_UPGRADE_COUNT; ++i)
    {
        if (kStratagemUpgrades[i].type != HF_STRATAGEM_ORBITAL_GATLING_BARRAGE) continue;
        for (size_t tier = SMR_TIER_COUNT; tier > SMR_TIER_ELITE; --tier)
        {
            const StratagemUpgradeState* active = &stratagem_active[i][tier - 1];
            for (size_t j = 0; j < active->count; ++j)
                if (active->edits[j].field == &kCooldown) return &active->edits[j].value;
        }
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

void SmrGetStratagems(SmrStratagemStatus* status, int all)
{
    memset(status, 0, sizeof *status);
    AcquireSRWLockShared(&shop_lock);
    status->configured = stratagem_config_loaded;
    status->available = all ? stratagem_config_loaded : StratagemSelectionOpen();
    status->tuning = stratagem_tuning;
    memcpy(status->balance, currency_amount, sizeof status->balance);
    const SmrItemSet equipped = WithExtraStratagem(checkout_stratagems);
    status->railcannon_available = all || (railcannon_checkout_available &&
        SmrItemSetHas(&equipped, HF_STRATAGEM_ORBITAL_RAILCANNON_STRIKE));
    status->gatling_chaff_available = all || (gatling_chaff_checkout_available &&
        SmrItemSetHas(&equipped, HF_STRATAGEM_ORBITAL_GATLING_BARRAGE));
    for (size_t i = 0; i < STRATAGEM_UPGRADE_COUNT; ++i)
    {
        const StratagemUpgrade* upgrade = &kStratagemUpgrades[i];
        if (!all && !SmrItemSetHas(&equipped, upgrade->type)) continue;
        SmrStratagemRow* row = &status->rows[status->count++];
        row->type = upgrade->type;
        row->config_index = i;
        row->eagle_repeat_available = all || SmrItemSetHas(&eagle_checkout_available, upgrade->type);
        memcpy(row->first, upgrade->first, sizeof row->first);
        memcpy(row->last, upgrade->last, sizeof row->last);
        if (!all)
        {
            memcpy(row->selected, stratagem_selected.rows[i], sizeof row->selected);
            memcpy(row->purchased, stratagem_purchased.rows[i], sizeof row->purchased);
        }
    }
    ReleaseSRWLockShared(&shop_lock);
}

SmrStratagemStatus SmrAllStratagems(void)
{
    SmrStratagemStatus status;
    SmrGetStratagems(&status, 1);
    return status;
}

SmrStratagemStatus SmrStratagems(void)
{
    SmrStratagemStatus status;
    SmrGetStratagems(&status, 0);
    return status;
}

int SmrSelectStratagem(HfMod* mod, uint32_t type, SmrHelldiverTier tier, SmrStratagemEffect effect)
{
    int on_ship = HF_API(mod)->game_state(mod) == HF_STATE_SHIP;
    int allowed = 0;
    AcquireSRWLockExclusive(&shop_lock);
    const SmrItemSet equipped = WithExtraStratagem(checkout_stratagems);
    int selection_open = effect ? StratagemSelectionOpen() :
        stratagem_config_loaded && checkout_valid && TierSelectionOpen();
    for (size_t i = 0; on_ship && (unsigned)tier < SMR_TIER_COUNT && selection_open &&
        i < STRATAGEM_UPGRADE_COUNT; ++i)
    {
        const StratagemUpgrade* upgrade = &kStratagemUpgrades[i];
        if (type != upgrade->type || !SmrItemSetHas(&equipped, type) || !upgrade->first[tier] ||
            stratagem_purchased.rows[i][tier] || (effect == SMR_STRAT_RAILCANNON_REPEAT && !railcannon_checkout_available) ||
            (SmrIsGatlingTargeting(effect) && !gatling_chaff_checkout_available) ||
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

static double ApplyStratagemOperation(double value, const SmrStratagemFieldEdit* edit)
{
    switch (edit->operation)
    {
    case SMR_STRAT_OP_SET: return edit->value;
    case SMR_STRAT_OP_PERCENT: return value * (1 + edit->value / 100);
    case SMR_STRAT_OP_CAP: return fmin(value, edit->value);
    case SMR_STRAT_OP_ADD: return value + edit->value;
    default: return NAN;
    }
}

static int AddResolvedStratagemEdit(HfMod* mod, size_t index, const SmrStratagemFieldEdit* first,
    const SmrStratagemFieldEdit* second, StratagemEdit* edits, size_t* count)
{
    const SmrStratagemFieldSpec* spec = SmrStratagemFieldSpecAt(first->field);
    const StratagemUpgrade* upgrade = &kStratagemUpgrades[index];
    const HfRef target = SmrStratagemTargetRef(spec->target, upgrade->type, upgrade->payload);
    HfLiveValue current;
    if (*count >= STRATAGEM_EDIT_LIMIT || !target ||
        !HF_API(mod)->get_live(mod, target, spec->field, &current) || !isfinite(current.now.number) ||
        current.now.number < 0)
    {
        HF_API(mod)->log(mod, "Could not read stratagem field %s.", spec->path);
        return 0;
    }
    if (second && first->operation == SMR_STRAT_OP_SET && second->operation == SMR_STRAT_OP_SET &&
        first->value != second->value)
    {
        HF_API(mod)->log(mod, "Stratagem tiers set conflicting values for %s.", spec->path);
        return 0;
    }
    double value = current.now.number;
    if (second && second->operation == SMR_STRAT_OP_SET && first->operation != SMR_STRAT_OP_SET)
    {
        value = ApplyStratagemOperation(value, second);
        value = ApplyStratagemOperation(value, first);
    }
    else
    {
        value = ApplyStratagemOperation(value, first);
        if (second) value = ApplyStratagemOperation(value, second);
    }
    if (spec->field->type != HF_TYPE_F32) value = round(value);
    if (first->field == SMR_FIELD_GATLING_SALVOS)
    {
        if (current.now.number < 1 || value < 0) value = NAN;
        else if (value < 1) value = 1;
    }
    if (!(value >= spec->min && value <= spec->max))
    {
        HF_API(mod)->log(mod, "Stratagem field %s would be out of range.", spec->path);
        return 0;
    }
    edits[(*count)++] = (StratagemEdit){target, spec->field, {spec->field->type, value}, current.now.number};
    return 1;
}

static int PlanJumpPack(HfMod* mod, size_t index, SmrStratagemEffect elite, SmrStratagemEffect super,
    StratagemEdit* edits, size_t* count)
{
    *count = 0;
    if ((!elite && !super) || (elite && elite != SMR_STRAT_JUMP_RAPID && elite != SMR_STRAT_JUMP_RANGE) ||
        (super && super != SMR_STRAT_JUMP_ASSAULT)) return 0;
    SmrStratagemFieldEdit elite_fields[STRATAGEM_EDIT_LIMIT], super_fields[STRATAGEM_EDIT_LIMIT];
    const uint32_t type = kStratagemUpgrades[index].type;
    const size_t elite_count = SmrStratagemFieldEdits(&stratagem_tuning, index, type, elite, elite_fields);
    const size_t super_count = SmrStratagemFieldEdits(&stratagem_tuning, index, type, super, super_fields);
    if (!super)
    {
        for (size_t i = 0; i < elite_count; ++i)
            if (elite_fields[i].enabled && !AddResolvedStratagemEdit(mod, index, &elite_fields[i], NULL, edits, count))
                return 0;
        return 1;
    }
    for (size_t i = 0; i < super_count; ++i)
    {
        if (!super_fields[i].enabled) continue;
        const SmrStratagemFieldEdit* other = NULL;
        for (size_t j = 0; j < elite_count; ++j)
            if (elite_fields[j].enabled && elite_fields[j].field == super_fields[i].field) other = &elite_fields[j];
        if (!AddResolvedStratagemEdit(mod, index, &super_fields[i], other, edits, count)) return 0;
    }
    return 1;
}

static int PlanStratagem(HfMod* mod, size_t index, SmrStratagemEffect effect,
    StratagemEdit* edits, size_t* count)
{
    *count = 0;
    const StratagemUpgrade* upgrade = &kStratagemUpgrades[index];
    if (effect == SMR_STRAT_RAILCANNON_REPEAT) return RailcannonAvailable(mod);
    if ((effect == SMR_STRAT_EAGLE_USE && !stratagem_uses_for) ||
        (effect == SMR_STRAT_EAGLE_REPEAT && !EagleFollowupAvailable(mod, upgrade->type)) ||
        (SmrIsGatlingTargeting(effect) && !GatlingAvailable(mod))) return 0;
    if (effect == SMR_STRAT_JUMP_RAPID || effect == SMR_STRAT_JUMP_RANGE)
        return PlanJumpPack(mod, index, effect, SMR_STRAT_NONE, edits, count);
    if (effect == SMR_STRAT_JUMP_ASSAULT)
        return PlanJumpPack(mod, index, SMR_STRAT_NONE, effect, edits, count);
    SmrStratagemFieldEdit fields[STRATAGEM_EDIT_LIMIT];
    const size_t fields_count = SmrStratagemFieldEdits(&stratagem_tuning, index, upgrade->type, effect, fields);
    if (!fields_count) return 0;
    for (size_t i = 0; i < fields_count; ++i)
        if (fields[i].enabled && !AddResolvedStratagemEdit(mod, index, &fields[i], NULL, edits, count)) return 0;
    if (effect == SMR_STRAT_GATLING_STEADY && edits[0].value.number > edits[1].value.number)
    {
        HF_API(mod)->log(mod, "Gatling aim_step_min would exceed aim_step_max.");
        return 0;
    }
    return 1;
}

static int CompatibleStratagemTiers(HfMod* mod, size_t index, const SmrStratagemEffect picks[SMR_TIER_COUNT],
    int validate_values)
{
    const StratagemUpgrade* upgrade = &kStratagemUpgrades[index];
    if (upgrade->type == HF_STRATAGEM_LIFT850_JUMP_PACK) return 1;
    for (size_t first = 0; first < SMR_TIER_COUNT; ++first)
    {
        SmrStratagemFieldEdit left[STRATAGEM_EDIT_LIMIT];
        const size_t left_count = SmrStratagemFieldEdits(&stratagem_tuning, index, upgrade->type, picks[first], left);
        for (size_t second = first + 1; second < SMR_TIER_COUNT; ++second)
        {
            SmrStratagemFieldEdit right[STRATAGEM_EDIT_LIMIT];
            const size_t right_count = SmrStratagemFieldEdits(&stratagem_tuning, index, upgrade->type, picks[second], right);
            for (size_t a = 0; a < left_count; ++a)
                for (size_t b = 0; b < right_count; ++b)
                {
                    if (!left[a].enabled || !right[b].enabled || left[a].field != right[b].field) continue;
                    if (left[a].operation != right[b].operation ||
                        (left[a].operation == SMR_STRAT_OP_SET && left[a].value != right[b].value))
                    {
                        HF_API(mod)->log(mod, "Stratagem tiers conflict for %s.",
                            SmrStratagemFieldSpecAt(left[a].field)->path);
                        return 0;
                    }
                    if (validate_values)
                    {
                        StratagemEdit edits[STRATAGEM_EDIT_LIMIT];
                        size_t count = 0;
                        if (!AddResolvedStratagemEdit(mod, index, &left[a], &right[b], edits, &count)) return 0;
                    }
                }
        }
    }
    return 1;
}

static int CanApplyStratagems(HfMod* mod, const SmrItemSet* equipped, const StratagemPicks* picks)
{
    StratagemPicks purchased;
    AcquireSRWLockShared(&shop_lock);
    purchased = stratagem_purchased;
    ReleaseSRWLockShared(&shop_lock);
    for (size_t i = 0; i < STRATAGEM_UPGRADE_COUNT; ++i)
    {
        SmrStratagemEffect combined[SMR_TIER_COUNT];
        int pending = 0;
        for (size_t tier = 0; tier < SMR_TIER_COUNT; ++tier)
        {
            combined[tier] = picks->rows[i][tier] ? picks->rows[i][tier] : purchased.rows[i][tier];
            pending |= picks->rows[i][tier] != SMR_STRAT_NONE;
        }
        if (!CompatibleStratagemTiers(mod, i, combined, pending)) return 0;
        for (size_t tier = 0; tier < SMR_TIER_COUNT; ++tier)
        {
            const SmrStratagemEffect effect = picks->rows[i][tier];
            if (!effect) continue;
            const StratagemUpgrade* upgrade = &kStratagemUpgrades[i];
            StratagemEdit edits[STRATAGEM_EDIT_LIMIT];
            size_t count;
            int available = stratagem_config_loaded && SmrItemSetHas(equipped, upgrade->type) &&
                effect >= upgrade->first[tier] && effect <= upgrade->last[tier];
            if (available && upgrade->type == HF_STRATAGEM_LIFT850_JUMP_PACK)
            {
                const SmrStratagemEffect elite = picks->rows[i][SMR_TIER_ELITE] ?
                    picks->rows[i][SMR_TIER_ELITE] : purchased.rows[i][SMR_TIER_ELITE];
                const SmrStratagemEffect super = picks->rows[i][SMR_TIER_SUPER] ?
                    picks->rows[i][SMR_TIER_SUPER] : purchased.rows[i][SMR_TIER_SUPER];
                available = PlanJumpPack(mod, i, elite, super, edits, &count);
            }
            else if (available) available = PlanStratagem(mod, i, effect, edits, &count);
            if (!available)
            {
                HF_API(mod)->log(mod, "%s upgrade unavailable at checkout (tier %u).",
                    SmrExtraName(upgrade->type), (unsigned)tier + 1);
                return 0;
            }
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

static void ApplyJumpPack(HfMod* mod, size_t index, const SmrStratagemEffect picks[SMR_TIER_COUNT], int preparing)
{
    const SmrStratagemEffect elite = picks[SMR_TIER_ELITE], super = picks[SMR_TIER_SUPER];
    StratagemUpgradeState* elite_active = &stratagem_active[index][SMR_TIER_ELITE];
    StratagemUpgradeState* super_active = &stratagem_active[index][SMR_TIER_SUPER];
    if ((!elite && !super) || (elite && elite_active->applied) || (super && super_active->applied)) return;
    StratagemUpgradeState* owner = elite ? elite_active : super_active;
    size_t count, applied = 0;
    if (PlanJumpPack(mod, index, elite, super, owner->edits, &count))
    {
        for (; applied < count; ++applied)
            if (!HF_API(mod)->set_live(mod, owner->edits[applied].target, owner->edits[applied].field,
                    &owner->edits[applied].value, 0)) break;
        if (applied == count)
        {
            owner->count = count;
            if (elite) elite_active->applied = 1;
            if (super) super_active->applied = 1;
            HF_API(mod)->log(mod, "Jump Pack upgrades active (Elite %u, Super %u).", (unsigned)elite, (unsigned)super);
            return;
        }
    }
    UndoStratagemEdits(mod, owner->edits, applied);
    HF_API(mod)->log(mod, "Jump Pack upgrades could not be applied; purchases retained.");
    if (!preparing) ShopMessage(mod, SMR_TEXT_STRATAGEM_APPLY_FAILED);
}

static int ApplyEagleStartingUses(HfMod* mod, uintptr_t loadout, const uint32_t* types, uint32_t slots, uint32_t type,
    int decrease)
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
        if (entry.uses == expected || (!decrease && entry.uses > expected)) return 1;
        if (!entry.uses || api->write_u32_if(mod, slot + offsetof(ExtraGrantEntry, uses), entry.uses, expected))
            return 0;
        api->log(mod, "Eagle %u starting uses: %u -> %u.", type, entry.uses, expected);
        return 1;
    }
    return 0;
}

static int AddGrantedEagleUses(HfMod* mod, uintptr_t slot, uint32_t type, int64_t change)
{
    const HfApi* api = HF_API(mod);
    ExtraGrantEntry entry;
    if (api->read(slot, &entry, sizeof entry) || entry.type != type || !entry.mission_grant || !entry.uses)
        return 0;
    const int64_t updated = (int64_t)entry.uses + change;
    if (updated < 1 || updated >= UINT32_MAX) return 0;
    if (!change) return 1;
    if (api->write_u32_if(mod, slot + offsetof(ExtraGrantEntry, uses), entry.uses, (uint32_t)updated))
        return 0;
    api->log(mod, "Extra slot Eagle %u starting uses: %u -> %u.", type, entry.uses, (unsigned)updated);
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
        if (upgrade->type == HF_STRATAGEM_LIFT850_JUMP_PACK)
        {
            if (equipped) ApplyJumpPack(mod, i, picks.rows[i], preparing);
            continue;
        }
        for (size_t tier = 0; tier < SMR_TIER_COUNT; ++tier)
        {
            const SmrStratagemEffect effect = picks.rows[i][tier];
            StratagemUpgradeState* active = &stratagem_active[i][tier];
            if (effect == SMR_STRAT_EAGLE_USE && !preparing && !granted_slot)
            {
                if (active->needs_starting_uses)
                {
                    if (equipped && ApplyEagleStartingUses(mod, loadout, types, slots, upgrade->type,
                            active->edits[0].value.number < active->edits[0].before))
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
            if (!equipped || !effect || active->applied ||
                (preparing && (effect == SMR_STRAT_RAILCANNON_REPEAT || SmrIsGatlingTargeting(effect))))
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
                    // The extra slot has cached its stock charges before this settings edit.
                    if (effect == SMR_STRAT_EAGLE_USE && granted_slot &&
                        !AddGrantedEagleUses(mod, granted_slot, upgrade->type,
                            (int64_t)edits[0].value.number - (int64_t)edits[0].before))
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
                    if (SmrIsGatlingTargeting(effect))
                        StartGatling((float)SmrStratagemEffectValue(&stratagem_tuning, i, effect, SMR_STRAT_VALUE_AMOUNT),
                            (float)SmrStratagemEffectValue(&stratagem_tuning, i, effect, SMR_STRAT_VALUE_TRACKING_SPEED),
                            effect == SMR_STRAT_GATLING_HEAVY);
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
    FinishGatling();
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
