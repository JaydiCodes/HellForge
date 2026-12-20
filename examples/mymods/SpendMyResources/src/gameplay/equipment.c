#include <float.h>
#include <math.h>

typedef struct EquipmentChange {
    const EquipmentEdit* edit;
    double percent, fixed, cap;
    int has_fixed, relative, early;
    uint32_t flags;
    HfValue value;
} EquipmentChange;

enum { EQUIPMENT_PLAN_LIMIT = SMR_MAX_EQUIPPED_TIERS * SMR_MAX_EQUIPMENT_EDITS };
static EquipmentChange equipment_active[EQUIPMENT_PLAN_LIMIT];
static size_t equipment_active_count;
static uint32_t equipment_active_items[SMR_WEAPON_UPGRADE_SLOTS];
static int equipment_config_loaded;

static int LoadEquipment(char* detail, size_t size, const SmrConfigInput* input)
{
    if (!SmrLoadEquipmentConfig(&equipment_catalogue, detail, size, input)) return 0;
    equipment_groups = SmrEquipmentGroups(equipment_catalogue, &equipment_group_count);
    memset(equipment_selected, 0, sizeof equipment_selected);
    return 1;
}

static int EquipmentSelectionOpen(void)
{
    return equipment_config_loaded && checkout_valid && upgrade_funds_ready && !shop_failed && TierSelectionOpen();
}

const SmrEquipmentGroup* SmrAllEquipment(size_t* count, int* configured)
{
    AcquireSRWLockShared(&shop_lock);
    const SmrEquipmentGroup* groups = equipment_groups;
    *count = equipment_group_count;
    *configured = equipment_config_loaded;
    ReleaseSRWLockShared(&shop_lock);
    return groups;
}

SmrEquipmentStatus SmrEquipment(void)
{
    SmrEquipmentStatus status = {0};
    AcquireSRWLockShared(&shop_lock);
    for (size_t i = 0; i < equipment_group_count; ++i)
    {
        const SmrEquipmentGroup* group = &equipment_groups[i];
        if (!ContainsPick(checkout_items, SMR_WEAPON_UPGRADE_SLOTS, group->item)) continue;
        status.tiers[status.count++] = (SmrEquipmentTierStatus){group,
            equipment_selected[i], equipment_purchased[i], EquipmentSelectionOpen() && !equipment_purchased[i]};
    }
    memcpy(status.balance, currency_amount, sizeof status.balance);
    status.configured = equipment_config_loaded;
    ReleaseSRWLockShared(&shop_lock);
    return status;
}

int SmrSelectEquipment(HfMod* mod, const SmrEquipmentGroup* group, unsigned choice)
{
    int allowed = 0, on_ship = HF_API(mod)->game_state(mod) == HF_STATE_SHIP;
    AcquireSRWLockExclusive(&shop_lock);
    int selection_open = choice ? EquipmentSelectionOpen() :
        equipment_config_loaded && checkout_valid && TierSelectionOpen();
    for (size_t i = 0; on_ship && selection_open && i < equipment_group_count; ++i)
        if (group == &equipment_groups[i] && ContainsPick(checkout_items, SMR_WEAPON_UPGRADE_SLOTS, group->item) && !equipment_purchased[i] &&
            choice <= group->count)
        {
            equipment_selected[i] = choice;
            allowed = 1;
            break;
        }
    ReleaseSRWLockExclusive(&shop_lock);
    if (!allowed) ShopMessage(mod, SMR_TEXT_EQUIPMENT_SELECTION_UNAVAILABLE);
    return allowed;
}

static int SameEquipmentField(const EquipmentEdit* a, const EquipmentEdit* b)
{
    if (a->stat_edit != b->stat_edit) return 0;
    if (a->stat_edit)
        return a->stat.resource == b->stat.resource && a->stat.record == b->stat.record &&
            a->stat.offset == b->stat.offset && !strcmp(a->stat.kind, b->stat.kind) &&
            !strcmp(a->stat.component, b->stat.component);
    return a->target == b->target && a->field.offset == b->field.offset &&
        !strcmp(a->field.component, b->field.component);
}

static int EquipmentCurrent(HfMod* mod, const EquipmentEdit* edit, HfLiveValue* current)
{
    const HfApi* api = HF_API(mod);
    if (edit->stat_edit) return api->get_stat(mod, &edit->stat, current) ? HF_APPLIES_RESPAWN : 0;
    return api->get_live(mod, edit->target, &edit->field, current);
}

static int AddEquipmentChange(HfMod* mod, const EquipmentEdit* edit, EquipmentChange* plan, size_t* count)
{
    size_t i = 0;
    while (i < *count && !SameEquipmentField(plan[i].edit, edit)) ++i;
    if (i == *count)
    {
        if (*count == EQUIPMENT_PLAN_LIMIT)
        {
            HF_API(mod)->log(mod, "Too many equipment fields to apply.");
            return 0;
        }
        plan[(*count)++] = (EquipmentChange){.edit = edit, .cap = DBL_MAX};
    }
    EquipmentChange* change = &plan[i];
    change->flags |= edit->flags;
    change->early |= edit->reference || edit->projectile;
    if (edit->op == SMR_EQUIPMENT_SET)
    {
        if (change->has_fixed && change->fixed != edit->value)
        {
            HF_API(mod)->log(mod, "Equipment upgrades set conflicting values for %s.", edit->path);
            return 0;
        }
        change->has_fixed = 1;
        change->fixed = edit->value;
    }
    else
    {
        change->relative = 1;
        if (edit->op == SMR_EQUIPMENT_PERCENT) change->percent += edit->value;
        else change->cap = fmin(change->cap, edit->value);
    }
    return 1;
}

static int AddEquipmentChoice(HfMod* mod, const SmrEquipmentChoice* choice, EquipmentChange* plan, size_t* count)
{
    for (size_t i = 0; i < choice->edit_count; ++i)
        if (!AddEquipmentChange(mod, &choice->edits[i], plan, count)) return 0;
    return 1;
}

static int CollectEquipment(HfMod* mod, const uint32_t* items, const unsigned* pending, const unsigned* purchased,
    EquipmentChange* plan, size_t* count)
{
    for (size_t i = 0; i < equipment_group_count; ++i)
    {
        const SmrEquipmentGroup* group = &equipment_groups[i];
        unsigned pick = pending ? pending[i] : 0;
        const int equipped = ContainsPick(items, SMR_WEAPON_UPGRADE_SLOTS, group->item);
        if (pick && (!equipped || !equipment_config_loaded || pick > group->count)) return 0;
        if (!equipped) continue;
        if (!pick) pick = purchased[i];
        if (!pick) continue;
        const SmrEquipmentChoice* choice = &group->choices[pick - 1];
        if (!AddEquipmentChoice(mod, choice, plan, count)) return 0;
    }
    return 1;
}

static double EquipmentMinimum(unsigned type)
{
    if (type == HF_TYPE_F32) return -(double)FLT_MAX;
    if (type == HF_TYPE_I32) return (double)INT32_MIN;
    return 0;
}

static double EquipmentMaximum(unsigned type)
{
    switch (type)
    {
    case HF_TYPE_F32: return (double)FLT_MAX;
    case HF_TYPE_I32: return (double)INT32_MAX;
    case HF_TYPE_U8: return (double)UINT8_MAX;
    case HF_TYPE_U16: return (double)UINT16_MAX;
    default: return (double)UINT32_MAX;
    }
}

static int ResolveEquipmentChange(HfMod* mod, EquipmentChange* change, int* early)
{
    const EquipmentEdit* edit = change->edit;
    const unsigned type = edit->field.type;
    HfLiveValue current;
    const int timing = EquipmentCurrent(mod, edit, &current);
    if (!timing || (change->relative && !isfinite(current.now.number)))
    {
        HF_API(mod)->log(mod, "Could not read equipment field %s.", edit->path);
        return 0;
    }
    *early |= change->early || timing == HF_APPLIES_RESPAWN;
    const double original = current.now.number;
    double value = change->has_fixed ? change->fixed : original;
    if (change->percent) value += original * (change->percent / 100);
    value = fmin(value, change->cap);
    if (type != HF_TYPE_F32) value = round(value);
    if (!(value >= EquipmentMinimum(type) && value <= EquipmentMaximum(type)))
    {
        HF_API(mod)->log(mod, "Combined equipment upgrades put %s out of range.", edit->path);
        return 0;
    }
    change->value = (HfValue){type, value};
    return 1;
}

static int PlanEquipment(HfMod* mod, const uint32_t items[SMR_EQUIPMENT_SLOTS], const unsigned* pending, const unsigned* purchased,
    EquipmentChange plan[EQUIPMENT_PLAN_LIMIT], size_t* count, int* early)
{
    *count = 0;
    *early = 0;
    if (!CollectEquipment(mod, items, pending, purchased, plan, count)) return 0;
    for (size_t i = 0; i < *count; ++i)
        if (!ResolveEquipmentChange(mod, &plan[i], early)) return 0;
    return 1;
}

static int CanApplyEquipment(HfMod* mod, const uint32_t items[SMR_EQUIPMENT_SLOTS], const unsigned* picks)
{
    EquipmentChange* plan = calloc(EQUIPMENT_PLAN_LIMIT, sizeof *plan);
    if (!plan)
    {
        HF_API(mod)->log(mod, "Could not allocate the equipment upgrade plan.");
        return 0;
    }
    size_t count;
    int early;
    const int allowed = PlanEquipment(mod, items, picks, equipment_purchased, plan, &count, &early);
    free(plan);
    return allowed;
}

static int EquipmentEditAssets(HfMod* mod, const EquipmentEdit* edit)
{
    const HfApi* api = HF_API(mod);
    const uint64_t packages[] = {edit->package, edit->package2};
    int state = HF_PACKAGE_RESIDENT;
    for (size_t i = 0; i < sizeof packages / sizeof *packages; ++i)
    {
        if (!packages[i]) continue;
        const int status = api->load_package ? api->load_package(mod, packages[i]) : 0;
        if (!status) return 0;
        if (status == HF_PACKAGE_LOADING) state = status;
    }
    return state;
}

static int EquipmentAssets(HfMod* mod, const unsigned* picks)
{
    int state = HF_PACKAGE_RESIDENT;
    for (size_t i = 0; i < equipment_group_count; ++i)
    {
        if (!picks[i]) continue;
        const SmrEquipmentChoice* choice = &equipment_groups[i].choices[picks[i] - 1];
        for (size_t j = 0; j < choice->edit_count; ++j)
        {
            const int status = EquipmentEditAssets(mod, &choice->edits[j]);
            if (!status) return 0;
            if (status == HF_PACKAGE_LOADING) state = status;
        }
    }
    return state;
}

static const HelldiverEdit* EquipmentUnderlyingEdit(const EquipmentEdit* edit)
{
    for (size_t i = 0; i < helldiver_edit_count; ++i)
    {
        const HelldiverEdit* prior = &helldiver_edits[i];
        if (edit->stat_edit && prior->stat && prior->key.resource == edit->stat.resource &&
            prior->key.record == edit->stat.record && prior->key.offset == edit->stat.offset &&
            !strcmp(prior->key.kind, edit->stat.kind) && !strcmp(prior->key.component, edit->stat.component))
            return prior;
        if (!prior->stat && prior->target == edit->target && prior->field->offset == edit->field.offset &&
            !edit->stat_edit && !strcmp(prior->field->component, edit->field.component))
            return prior;
    }
    return NULL;
}

static void UndoEquipmentEdit(HfMod* mod, const EquipmentChange* change)
{
    const HfApi* api = HF_API(mod);
    const EquipmentEdit* edit = change->edit;
    const HelldiverEdit* prior = EquipmentUnderlyingEdit(edit);
    const HfValue* underlying = prior ? &prior->value : NULL;
    const uint32_t flags = change->flags | (prior ? prior->flags : 0);
    const int restored = edit->stat_edit ? api->set_stat(mod, &edit->stat, underlying, 0) :
        api->set_live(mod, edit->target, &edit->field, underlying, flags);
    if (!restored) api->log(mod, "Could not restore equipment field %s.", edit->path);
}

static void UndoEquipmentEdits(HfMod* mod, size_t count)
{
    while (count) UndoEquipmentEdit(mod, &equipment_active[--count]);
}

static int ApplyEquipmentEdit(HfMod* mod, const EquipmentChange* change)
{
    const HfApi* api = HF_API(mod);
    const EquipmentEdit* edit = change->edit;
    const int appliedOk = edit->stat_edit ? api->set_stat(mod, &edit->stat, &change->value, 0) :
        api->set_live(mod, edit->target, &edit->field, &change->value, change->flags);
    if (!appliedOk) return 0;
    if (!edit->reference && !edit->projectile) return 1;
    HfLiveValue applied;
    if (EquipmentCurrent(mod, edit, &applied) && applied.now.number == change->value.number) return 1;
    UndoEquipmentEdit(mod, change);
    return 0;
}

static void ApplyEquipment(HfMod* mod, const uint32_t items[SMR_EQUIPMENT_SLOTS], int preparing)
{
    if (equipment_active_count) return;
    unsigned picks[SMR_MAX_EQUIPMENT_GROUPS];
    AcquireSRWLockShared(&shop_lock);
    memcpy(picks, equipment_purchased, sizeof picks);
    ReleaseSRWLockShared(&shop_lock);
    size_t count;
    int early;
    if (!PlanEquipment(mod, items, NULL, picks, equipment_active, &count, &early))
    {
        ShopMessage(mod, SMR_TEXT_EQUIPMENT_APPLY_FAILED);
        return;
    }
    if (!count || (preparing && !early)) return;
    for (size_t i = 0; i < count; ++i)
        if (!ApplyEquipmentEdit(mod, &equipment_active[i]))
        {
            UndoEquipmentEdits(mod, i);
            ShopMessage(mod, SMR_TEXT_EQUIPMENT_APPLY_FAILED);
            return;
        }
    equipment_active_count = count;
    memcpy(equipment_active_items, items, sizeof equipment_active_items);
    for (size_t i = 0; i < equipment_group_count; ++i)
    {
        const SmrEquipmentGroup* group = &equipment_groups[i];
        if (picks[i] && ContainsPick(items, SMR_WEAPON_UPGRADE_SLOTS, group->item))
            HF_API(mod)->log(mod, "Equipment upgrade active: %s - %s.", group->weapon, group->choices[picks[i] - 1].title);
    }
}

static void FinishEquipment(HfMod* mod, int consume)
{
    if (!equipment_active_count) return;
    UndoEquipmentEdits(mod, equipment_active_count);
    if (consume)
    {
        AcquireSRWLockExclusive(&shop_lock);
        for (size_t i = 0; i < equipment_group_count; ++i)
            if (ContainsPick(equipment_active_items, SMR_WEAPON_UPGRADE_SLOTS, equipment_groups[i].item))
                equipment_purchased[i] = 0;
        ReleaseSRWLockExclusive(&shop_lock);
    }
    equipment_active_count = 0;
}

static void VerifyEquipment(HfMod* mod, const uint32_t items[SMR_EQUIPMENT_SLOTS])
{
    if (!equipment_active_count) return;
    int changed = 0;
    AcquireSRWLockShared(&shop_lock);
    for (size_t i = 0; i < equipment_group_count && !changed; ++i)
    {
        const uint32_t item = equipment_groups[i].item;
        changed = equipment_purchased[i] &&
            ContainsPick(items, SMR_WEAPON_UPGRADE_SLOTS, item) !=
                ContainsPick(equipment_active_items, SMR_WEAPON_UPGRADE_SLOTS, item);
    }
    ReleaseSRWLockShared(&shop_lock);
    if (changed) FinishEquipment(mod, 0);
}
