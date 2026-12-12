#include <float.h>
#include <math.h>

static unsigned equipment_applied[EQUIPMENT_GROUP_COUNT];
static int equipment_config_loaded;

static int EquipmentSelectionOpen(void)
{
    return equipment_config_loaded && checkout_valid && upgrade_funds_ready && !shop_failed && TierSelectionOpen();
}

SmrEquipmentStatus SmrEquipment(void)
{
    SmrEquipmentStatus status = {0};
    AcquireSRWLockShared(&shop_lock);
    for (size_t i = 0; i < EQUIPMENT_GROUP_COUNT; ++i)
    {
        const SmrEquipmentGroup* group = &kEquipmentGroups[i];
        if (group->primary != checkout_primary) continue;
        status.tiers[group->tier] = (SmrEquipmentTierStatus){group,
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
    for (size_t i = 0; on_ship && EquipmentSelectionOpen() && i < EQUIPMENT_GROUP_COUNT; ++i)
        if (group == &kEquipmentGroups[i] && checkout_primary == group->primary && !equipment_purchased[i] &&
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

static int ReadEquipmentValue(HfMod* mod, const EquipmentEdit* edit, HfValue* out)
{
    HfLiveValue current;
    if (!HF_API(mod)->get_live(mod, edit->target, &edit->field, &current)) return 0;
    double value = edit->value;
    if (edit->op != SMR_EQUIPMENT_SET && !(current.now.number >= 0)) return 0;
    if (edit->op == SMR_EQUIPMENT_PERCENT)
    {
        value = current.now.number * (1 + value / 100);
        if (edit->field.type != HF_TYPE_F32) value = round(value);
    }
    else if (edit->op == SMR_EQUIPMENT_CAP && current.now.number < value)
        value = current.now.number;
    const double max = edit->field.type == HF_TYPE_F32 ? (double)FLT_MAX :
        edit->field.type == HF_TYPE_I32 ? (double)INT32_MAX : (double)UINT32_MAX;
    if (!(value >= 0 && value <= max)) return 0;
    *out = (HfValue){edit->field.type, value};
    return 1;
}

static int CanApplyEquipment(HfMod* mod, uint32_t primary, const unsigned picks[EQUIPMENT_GROUP_COUNT])
{
    for (size_t i = 0; i < EQUIPMENT_GROUP_COUNT; ++i)
    {
        if (!picks[i]) continue;
        const SmrEquipmentGroup* group = &kEquipmentGroups[i];
        if (!equipment_config_loaded || primary != group->primary || picks[i] > group->count) return 0;
        const SmrEquipmentChoice* choice = &group->choices[picks[i] - 1];
        HfValue value;
        for (size_t j = 0; j < choice->edit_count; ++j)
            if (!ReadEquipmentValue(mod, &choice->edits[j], &value)) return 0;
    }
    return 1;
}

static int EquipmentAssets(HfMod* mod, const unsigned picks[EQUIPMENT_GROUP_COUNT])
{
    const HfApi* api = HF_API(mod);
    int state = HF_PACKAGE_RESIDENT;
    for (size_t i = 0; i < EQUIPMENT_GROUP_COUNT; ++i)
    {
        if (!picks[i]) continue;
        const uint64_t package = kEquipmentGroups[i].choices[picks[i] - 1].package;
        if (!package) continue;
        const int status = api->load_package ? api->load_package(mod, package) : 0;
        if (!status) return 0;
        if (status == HF_PACKAGE_LOADING) state = status;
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

static void UndoEquipmentEdits(HfMod* mod, const SmrEquipmentChoice* choice, size_t count)
{
    while (count) UndoEquipmentEdit(mod, &choice->edits[--count]);
}

static int ApplyEquipmentEdit(HfMod* mod, const EquipmentEdit* edit)
{
    const HfApi* api = HF_API(mod);
    HfValue value;
    if (!ReadEquipmentValue(mod, edit, &value))
    {
        api->log(mod, "Could not resolve equipment field %s+%u.", edit->field.component, edit->field.offset);
        return 0;
    }
    if (!api->set_live(mod, edit->target, &edit->field, &value, 0)) return 0;
    if (edit->key) return 1;
    /* The loader can queue a projectile write that is not ready for the first spawn. */
    HfLiveValue applied;
    if (api->get_live(mod, edit->target, &edit->field, &applied) && applied.now.number == value.number) return 1;
    UndoEquipmentEdit(mod, edit);
    return 0;
}

static void ApplyEquipment(HfMod* mod, uint32_t primary, int preparing)
{
    unsigned picks[EQUIPMENT_GROUP_COUNT];
    AcquireSRWLockShared(&shop_lock);
    memcpy(picks, equipment_purchased, sizeof picks);
    ReleaseSRWLockShared(&shop_lock);
    for (size_t i = 0; i < EQUIPMENT_GROUP_COUNT; ++i)
    {
        const SmrEquipmentGroup* group = &kEquipmentGroups[i];
        if (!picks[i] || group->primary != primary || equipment_applied[i]) continue;
        const SmrEquipmentChoice* choice = &group->choices[picks[i] - 1];
        if (preparing && !choice->package) continue;
        size_t j = 0;
        for (; j < choice->edit_count; ++j)
            if (!ApplyEquipmentEdit(mod, &choice->edits[j])) break;
        if (j == choice->edit_count)
        {
            equipment_applied[i] = picks[i];
            HF_API(mod)->log(mod, "Equipment upgrade active: %s - %s.", group->weapon, choice->title);
        }
        else
        {
            UndoEquipmentEdits(mod, choice, j);
            ShopMessage(mod, SMR_TEXT_EQUIPMENT_APPLY_FAILED);
        }
    }
}

static void FinishEquipment(HfMod* mod, uint32_t keep_primary, int consume)
{
    for (size_t i = 0; i < EQUIPMENT_GROUP_COUNT; ++i)
    {
        if (!equipment_applied[i] || kEquipmentGroups[i].primary == keep_primary) continue;
        const SmrEquipmentChoice* choice = &kEquipmentGroups[i].choices[equipment_applied[i] - 1];
        UndoEquipmentEdits(mod, choice, choice->edit_count);
        AcquireSRWLockExclusive(&shop_lock);
        if (consume) equipment_purchased[i] = 0;
        equipment_applied[i] = 0;
        ReleaseSRWLockExclusive(&shop_lock);
    }
}
