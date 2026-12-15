#include <float.h>
#include <math.h>

typedef struct EquipmentChange {
    const EquipmentEdit* edit;
    double percent, fixed, cap;
    int has_fixed, relative;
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
    for (size_t i = 0; on_ship && EquipmentSelectionOpen() && i < equipment_group_count; ++i)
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
    return a->target == b->target && a->field.offset == b->field.offset &&
        !strcmp(a->field.component, b->field.component);
}

static int PlanEquipment(HfMod* mod, const uint32_t items[SMR_EQUIPMENT_SLOTS], const unsigned* pending, const unsigned* purchased,
    EquipmentChange plan[EQUIPMENT_PLAN_LIMIT], size_t* count, int* early)
{
    const HfApi* api = HF_API(mod);
    *count = 0;
    *early = 0;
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
        for (size_t j = 0; j < choice->edit_count; ++j)
        {
            const EquipmentEdit* edit = &choice->edits[j];
            size_t k = 0;
            while (k < *count && !SameEquipmentField(plan[k].edit, edit)) ++k;
            if (k == *count)
            {
                if (*count == EQUIPMENT_PLAN_LIMIT) return 0;
                plan[(*count)++] = (EquipmentChange){.edit = edit, .cap = DBL_MAX};
            }
            EquipmentChange* change = &plan[k];
            if (edit->op == SMR_EQUIPMENT_SET)
            {
                if (change->has_fixed && change->fixed != edit->value)
                {
                    api->log(mod, "Equipment upgrades set conflicting values for %s.", edit->path);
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
        }
    }
    for (size_t i = 0; i < *count; ++i)
    {
        EquipmentChange* change = &plan[i];
        const EquipmentEdit* edit = change->edit;
        const unsigned type = edit->field.type;
        HfLiveValue current;
        const int timing = api->get_live(mod, edit->target, &edit->field, &current);
        if (!timing || (change->relative && (!isfinite(current.now.number) || current.now.number < 0)))
        {
            api->log(mod, "Could not read equipment field %s.", edit->path);
            return 0;
        }
        *early |= edit->projectile || timing == HF_APPLIES_RESPAWN;
        const double original = current.now.number;
        double value = change->has_fixed ? change->fixed : original;
        if (change->percent) value += original * (change->percent / 100);
        value = fmin(value, change->cap);
        if (type != HF_TYPE_F32) value = round(value);
        const double max = type == HF_TYPE_F32 ? (double)FLT_MAX :
            type == HF_TYPE_I32 ? (double)INT32_MAX : (double)UINT32_MAX;
        if (!(value >= 0 && value <= max))
        {
            api->log(mod, "Combined equipment upgrades put %s out of range.", edit->path);
            return 0;
        }
        change->value = (HfValue){type, value};
    }
    return 1;
}

static int CanApplyEquipment(HfMod* mod, const uint32_t items[SMR_EQUIPMENT_SLOTS], const unsigned* picks)
{
    EquipmentChange plan[EQUIPMENT_PLAN_LIMIT];
    size_t count;
    int early;
    return PlanEquipment(mod, items, picks, equipment_purchased, plan, &count, &early);
}

static int EquipmentAssets(HfMod* mod, const unsigned* picks)
{
    const HfApi* api = HF_API(mod);
    int state = HF_PACKAGE_RESIDENT;
    for (size_t i = 0; i < equipment_group_count; ++i)
    {
        if (!picks[i]) continue;
        const SmrEquipmentChoice* choice = &equipment_groups[i].choices[picks[i] - 1];
        for (size_t j = 0; j < choice->edit_count; ++j)
        {
            const uint64_t package = choice->edits[j].package;
            if (!package) continue;
            const int status = api->load_package ? api->load_package(mod, package) : 0;
            if (!status) return 0;
            if (status == HF_PACKAGE_LOADING) state = status;
        }
    }
    return state;
}

static const HfValue* EquipmentUnderlyingEdit(const EquipmentEdit* edit)
{
    /* Equipment and Helldiver edits share a live-edit owner; preserve any active ammo perk on rollback. */
    for (size_t i = 0; i < helldiver_edit_count; ++i)
    {
        const HelldiverEdit* prior = &helldiver_edits[i];
        if (!prior->stat && prior->target == edit->target && prior->field->offset == edit->field.offset &&
            !strcmp(prior->field->component, edit->field.component))
            return &prior->value;
    }
    return NULL;
}

static void UndoEquipmentEdit(HfMod* mod, const EquipmentEdit* edit)
{
    const HfApi* api = HF_API(mod);
    if (!api->set_live(mod, edit->target, &edit->field, EquipmentUnderlyingEdit(edit), 0))
        api->log(mod, "Could not restore equipment field %s+%u.", edit->field.component, edit->field.offset);
}

static void UndoEquipmentEdits(HfMod* mod, size_t count)
{
    while (count) UndoEquipmentEdit(mod, equipment_active[--count].edit);
}

static int ApplyEquipmentEdit(HfMod* mod, const EquipmentChange* change)
{
    const HfApi* api = HF_API(mod);
    const EquipmentEdit* edit = change->edit;
    if (!api->set_live(mod, edit->target, &edit->field, &change->value, 0)) return 0;
    if (!edit->projectile) return 1;
    /* The loader can queue a projectile write that is not ready for the first spawn. */
    HfLiveValue applied;
    if (api->get_live(mod, edit->target, &edit->field, &applied) && applied.now.number == change->value.number) return 1;
    UndoEquipmentEdit(mod, edit);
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
