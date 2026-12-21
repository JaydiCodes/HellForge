#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/spend_my_resources.c"
#include "../src/gameplay/picker_filter.c"
#include "equipment_fixture.h"

struct HfMod { const HfApi* api; };
static HfApi api;
static HfMod mod = {&api};
static unsigned char *image, *manager, *history, *profile;
static unsigned char picker_menu[READY_SCREEN + sizeof(uintptr_t)];
static unsigned char picker_screen[READY_CARD + READY_PEER + sizeof(uint64_t)];
static unsigned char tint_wrapper[PICKER_WRAPPER_LIST + PICKER_LIST_KIND + sizeof(uint32_t)];
static HfLocalUser local;
static HfLocalUser* local_pointer = &local;
static HfClock* fixture_clock;
static uintptr_t slot_players, slot_mode;
static int package_state, grant_calls, refuse_grant;
enum { TEST_MODDED_EXTRA = 1173 };
static const uint64_t modded_extra_package = UINT64_C(0x123456789ABCDEF0);
static HfStratagemSettings modded_extra_row;
static double modded_extra_cooldown = 100;
static unsigned modded_extra_requests;
static char modded_extra_title[] = "Custom Sentry";
static uint32_t game_state = HF_STATE_SHIP;
static int local_ready = 1, pins_match = 1, remove_failed, game_module_missing;
static int relocated_remove_pin, relocated_sort_pin;
static int compatibility_mod_present, compatibility_mod_loaded, switch_layout_on_state;
static const char* compatibility_mod_id = "cowboybingus.complex-operations";
static int wallet_exists, wallet_refused, wallet_writes;
static SmrWallet stored_wallet;
#define saved_currency (stored_wallet.amount)
#define saved_wallet (saved_currency[0])
static int prices_refused, kill_rewards_refused, subscription_calls, config_file_checks;
static unsigned fixture_mission_rate = 100;
static HfEventCallback entities_ready_callback;
static HfStratagemListener stratagem_callback;
static int input_result = 1, hook_refused;
static uintptr_t last_button, last_input, unreadable_at, shadow_player_pin;
static int add_failed, add_calls;
static uint32_t session_role, refused_type;
static double orbital_cooldown = 100, barrage_cooldown = 50, support_cooldown = 80, resupply_cooldown = 160;
static double gatling_cooldown = 50;
static double eagle_cooldown = 8, second_eagle_cooldown = 10, eagle_call_in = 3, second_eagle_call_in = 4;
static double strafing_cooldown = 8, strafing_call_in = 3, strafing_uses = 3;
static double sentry_cooldown = 90, rearm_cooldown = 120, sentry_uses = 4, support_uses = 3;
static double eagle_uses = 3, second_eagle_uses = 2;
static unsigned starting_uses_writes;
static const HfField* refused_field, *unavailable_field;
static int live_sets;
static uint32_t equipment_live_flags;
static int stim_limb_refused_logs, stim_limb_unavailable_logs, player_layout_unavailable_logs;

static void SetBriefingSignature(int relocated);

#define CHECK(test) do { if (!(test)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #test); exit(1); } } while (0)
static size_t PriceIndex(const char* name)
{
    for (size_t i = 0; i < PRICE_COUNT; ++i)
        if (!strcmp(kLoadoutPrices[i].name, name)) return i;
    CHECK(0 && "Missing expected restriction.");
    return PRICE_COUNT;
}

static int Read(uintptr_t at, void* out, size_t size) { if (!at || at == unreadable_at) return 1; memcpy(out, (const void*)at, size); return 0; }
static uintptr_t Base(const char* name, size_t* size)
{
    return !game_module_missing && !strcmp(name, "game.dll") ? (uintptr_t)image : 0;
}
static const char* Build(void) { return "25480438"; }
static uint32_t State(HfMod* unused)
{
    if (switch_layout_on_state)
    {
        switch_layout_on_state = 0;
        SetBriefingSignature(1);
    }
    return game_state;
}
static void Session(HfMod* unused, HfSession* out) { out->role = session_role; }
static double* Cooldown(uint32_t type)
{
    switch (type)
    {
        case HF_STRATAGEM_ORBITAL_PRECISION_STRIKE: return &orbital_cooldown;
        case HF_STRATAGEM_ORBITAL_WALKING_BARRAGE: return &barrage_cooldown;
        case HF_STRATAGEM_ORBITAL_GATLING_BARRAGE: return &gatling_cooldown;
        case HF_STRATAGEM_MS11_SOLO_SILO: return &support_cooldown;
        case HF_STRATAGEM_RESUPPLY: return &resupply_cooldown;
        case HF_STRATAGEM_EAGLE_AIRSTRIKE: return &eagle_cooldown;
        case HF_STRATAGEM_EAGLE_500KG_BOMB: return &second_eagle_cooldown;
        case HF_STRATAGEM_EAGLE_STRAFING_RUN: return &strafing_cooldown;
        case HF_STRATAGEM_AG16_GATLING_SENTRY: return &sentry_cooldown;
        case HF_STRATAGEM_EAGLE_REARM: return &rearm_cooldown;
        case TEST_MODDED_EXTRA: return &modded_extra_cooldown;
        default: return NULL;
    }
}
/* Helldiver upgrade targets, by target and field or stat offset. */
typedef struct HelldiverValue { int stat; uint64_t target; const HfField* field; int64_t record; uint32_t offset; double now; } HelldiverValue;
static HelldiverValue helldiver_values[128];
static size_t helldiver_value_count;
static int helldiver_stat_sets_before_refusal = -1;
static const HfField fixture_stim_duration = HF_FIELD(StatusEffectSettings, duration);
static int HelldiverFixtureField(const HfField* field)
{
    if (field == &kStartingMagazines || field == &kMaxMagazines || field == &kThrowableStart || field == &kThrowableMax ||
        field == &kThrowableSupply || field == &kSprint || field == &kStamina || field == &kArmorLevel ||
        field == &kStartingRounds || field == &kSpareRounds || field == &kStartingHeatsinks || field == &kSpareHeatsinks)
        return 1;
    for (size_t i = 0; i < sizeof kMovement / sizeof kMovement[0]; ++i)
        if (field == &kMovement[i]) return 1;
    return 0;
}
static double HelldiverBase(const HelldiverValue* key)
{
    if (key->target == HF_ENTITY_SG8S_SLUGGER)
        switch (key->offset)
        {
        case offsetof(HfProjectileWeapon, fire_rate[1]): return 80;
        case offsetof(HfWeaponRounds, primary_projectile):
        case offsetof(HfWeaponRounds, alternate_projectile): return 240;
        case offsetof(HfWeaponRounds, feed_capacity_1):
        case offsetof(HfWeaponRounds, feed_capacity_2): return 8;
        case offsetof(HfWeaponRounds, starting_rounds): return 32;
        case offsetof(HfWeaponRounds, spare_rounds): return 60;
        }
    if (key->stat == 2 && key->target == HF_DAMAGE_SG8S_SLUGGER)
        switch (key->offset)
        {
        case offsetof(HfDamageInfo, standard_damage): return 330;
        case offsetof(HfDamageInfo, durable_damage): return 90;
        case offsetof(HfDamageInfo, armor_penetration):
        case offsetof(HfDamageInfo, armor_penetration) + 4: return 3;
        case offsetof(HfDamageInfo, armor_penetration) + 8: return 2;
        case offsetof(HfDamageInfo, armor_penetration) + 12: return 1;
        }
    if (key->stat || key->field == &kStartingMagazines || key->field == &kMaxMagazines) return 6;
    if (key->field == &kThrowableStart || key->field == &kThrowableMax || key->field == &kThrowableSupply) return 4;
    if (key->field == &kStartingRounds) return 72;
    if (key->field == &kSpareRounds) return 86;
    if (key->field == &kStartingHeatsinks) return 4;
    if (key->field == &kSpareHeatsinks) return 6;
    if (key->target == HF_ENTITY_LIFT860_HOVER_PACK)
    {
        if (key->field == &kHoverDuration) return 20;
        if (key->field == &kJumpRecharge) return 12;
        if (key->field == &kHoverVerticalRange) return 8;
    }
    if (key->field == &kGatlingInterval) return 0.5;
    if (key->field == &kGatlingRandomInterval) return 0.25;
    if (key->field == &kGatlingSalvos) return 6;
    if (key->field == &kGatlingAimMin) return 3;
    if (key->field == &kGatlingAimMax) return 5;
    if (key->field == &kGatlingSalvoScatter) return 6;
    if (key->field == &kGatlingScatter) return 8;
    if (key->field == &kJumpLaunchForward) return 0.4;
    if (key->field == &kJumpSustainForward) return 0.3;
    if (key->field == &kJumpSustain || key->field == &kJumpDelay) return 4;
    if (key->field == &kJumpCutoff) return 18;
    if (key->field == &kJumpLaunch) return 2;
    return 10;
}
static HelldiverValue* HelldiverFixtureValue(int stat, uint64_t target, const HfField* field, int64_t record, uint32_t offset)
{
    for (size_t i = 0; i < helldiver_value_count; ++i)
    {
        HelldiverValue* v = &helldiver_values[i];
        if (v->stat == stat && v->target == target && v->field == field && v->record == record && v->offset == offset) return v;
    }
    CHECK(helldiver_value_count < sizeof helldiver_values / sizeof helldiver_values[0]);
    HelldiverValue* v = &helldiver_values[helldiver_value_count++];
    *v = (HelldiverValue){stat, target, field, record, offset};
    v->now = HelldiverBase(v);
    return v;
}
static double HelldiverNow(uint64_t target, const HfField* field) { return HelldiverFixtureValue(0, target, field, 0, 0)->now; }
static double HelldiverStatNow(const HelldiverItem* item, int f)
{
    return HelldiverFixtureValue(1, item->resource, NULL, item->record, item->fields[f].offset)->now;
}
static int GetStat(HfMod* unused, const HfStat* stat, HfLiveValue* out)
{
    CHECK(!strcmp(stat->kind, "EntityDelta") && stat->type == HF_TYPE_U32);
    out->now.number = HelldiverFixtureValue(1, stat->resource, NULL, stat->record, stat->offset)->now;
    return 1;
}
static int SetStat(HfMod* unused, const HfStat* stat, const HfValue* value, uint32_t flags)
{
    if (value && helldiver_stat_sets_before_refusal >= 0)
    {
        if (!helldiver_stat_sets_before_refusal) return 0;
        --helldiver_stat_sets_before_refusal;
    }
    HelldiverValue* v = HelldiverFixtureValue(1, stat->resource, NULL, stat->record, stat->offset);
    if (value) CHECK(value->type == HF_TYPE_U32);
    v->now = value ? value->number : HelldiverBase(v);
    live_sets += value != NULL;
    return HF_APPLIES_RESPAWN;
}
static int EquipmentFixtureField(HfRef target, const HfField* field)
{
    return !strcmp(field->component, "DamageInfo") || !strcmp(field->component, "ExplosionSettings") ||
        !strcmp(field->component, "ProjectileSettings") ||
        (target == HF_ENTITY_SG8S_SLUGGER && (!strcmp(field->component, "WeaponRoundsComponentData") ||
            !strcmp(field->component, "ProjectileWeaponComponentData") || !strcmp(field->component, "WeaponDataComponentData")));
}
static HelldiverValue* EquipmentValue(HfRef target, uint32_t offset)
{
    return HelldiverFixtureValue(2, target, NULL, 0, offset);
}
static int StratagemFixtureField(const HfField* field)
{
    return field == &kSentryCapacity || field == &kSentryHeat || field == &kPayloadHealth || field == &kLaserDuration ||
        field == &kLaserTracking || field == &kPatriotProjectile || field == &kPatriotFireRate ||
        field == &kPatriotCapacity || field == &kGatlingInterval || field == &kGatlingRandomInterval ||
        field == &kGatlingSalvos || field == &kGatlingAimMin || field == &kGatlingAimMax ||
        field == &kGatlingSalvoScatter || field == &kGatlingScatter || field == &kJumpRecharge ||
        field == &kJumpForward || field == &kJumpLaunchForward || field == &kJumpSustainForward ||
        field == &kJumpVertical || field == &kJumpTakeoff || field == &kJumpTakeoffAlternate ||
        field == &kJumpLaunch || field == &kJumpSustain || field == &kJumpSustainThrust ||
        field == &kJumpAirAcceleration || field == &kJumpAirMaxSpeed || field == &kJumpSustainStart ||
        field == &kJumpDelay || field == &kJumpCutoff || field == &kHoverDuration || field == &kHoverVerticalRange;
}
static int GetLive(HfMod* mod, HfRef type, const HfField* field, HfLiveValue* out)
{
    if (field == unavailable_field) return 0;
    if (StratagemFixtureField(field))
    {
        out->now.number = HelldiverNow(type, field);
        return HF_APPLIES_RESPAWN;
    }
    if (EquipmentFixtureField(type, field))
    {
        out->now.number = EquipmentValue(type, field->offset)->now;
        return HF_APPLIES_NOW;
    }
    CHECK(type != 27 || strcmp(field->component, fixture_stim_duration.component) || field->offset != fixture_stim_duration.offset);
    if (HelldiverFixtureField(field))
    {
        out->now.number = HelldiverNow(type, field);
        out->now.type = field->type;
        return HF_APPLIES_RESPAWN;
    }
    double* cooldown = Cooldown((uint32_t)type);
    if (!cooldown) return 0;
    if (field == &kCooldown) out->now.number = *cooldown;
    else if (field == &kDelivery)
        out->now.number = cooldown == &orbital_cooldown ? DELIVERY_ORBITAL :
            (cooldown == &barrage_cooldown || cooldown == &gatling_cooldown) ? DELIVERY_BARRAGE :
            (cooldown == &eagle_cooldown || cooldown == &second_eagle_cooldown ||
                cooldown == &strafing_cooldown) ? DELIVERY_EAGLE : 2;
    else if (field == &kHudType)
        out->now.number = cooldown == &support_cooldown ? HUD_SUPPORT :
            cooldown == &sentry_cooldown ? HUD_DEFENSIVE : 0;
    else if (field == &kCallIn)
        out->now.number = cooldown == &eagle_cooldown ? eagle_call_in :
            cooldown == &strafing_cooldown ? strafing_call_in : second_eagle_call_in;
    else if (field == &kUses)
        out->now.number = cooldown == &sentry_cooldown ? sentry_uses : cooldown == &eagle_cooldown ? eagle_uses :
            cooldown == &second_eagle_cooldown ? second_eagle_uses :
            cooldown == &strafing_cooldown ? strafing_uses : support_uses;
    else return 0;
    return field == &kUses ? HF_APPLIES_MISSION : HF_APPLIES_NOW;
}
static int SetLive(HfMod* mod, HfRef type, const HfField* field, const HfValue* value, uint32_t flags)
{
    if (StratagemFixtureField(field))
    {
        if (value && field == refused_field) return 0;
        CHECK(!flags && (!value || value->type == field->type));
        HelldiverValue* v = HelldiverFixtureValue(0, type, field, 0, 0);
        v->now = value ? value->number : HelldiverBase(v);
        return HF_APPLIES_RESPAWN;
    }
    if (EquipmentFixtureField(type, field))
    {
        if (value && field == refused_field) return 0;
        CHECK(!value || value->type == field->type);
        equipment_live_flags = flags;
        HelldiverValue* v = EquipmentValue(type, field->offset);
        v->now = value ? value->number : HelldiverBase(v);
        return HF_APPLIES_NOW;
    }
    CHECK(type != 27 || strcmp(field->component, fixture_stim_duration.component) || field->offset != fixture_stim_duration.offset);
    if (HelldiverFixtureField(field))
    {
        HelldiverValue* v = HelldiverFixtureValue(0, type, field, 0, 0);
        CHECK(type != HELLDIVER_RESOURCE || flags == (field == &kArmorLevel ? 0 : HF_LIVE_SHARED));
        if (value && type == refused_type) return 0;
        if (value) CHECK(value->type == field->type);
        v->now = value ? value->number : HelldiverBase(v);
        live_sets += value != NULL;
        return HF_APPLIES_RESPAWN;
    }
    double* cooldown = Cooldown((uint32_t)type);
    CHECK(cooldown && !flags && type != HF_STRATAGEM_RESUPPLY);
    if (value && type == refused_type && (!refused_field || field == refused_field)) return 0;
    if (value) CHECK(value->type == field->type);
    if (field == &kCooldown)
        *cooldown = value ? value->number : cooldown == &orbital_cooldown || cooldown == &modded_extra_cooldown ? 100 :
            (cooldown == &barrage_cooldown || cooldown == &gatling_cooldown) ? 50 :
            cooldown == &support_cooldown ? 80 : cooldown == &sentry_cooldown ? 90 :
            (cooldown == &eagle_cooldown || cooldown == &strafing_cooldown) ? 8 :
            cooldown == &second_eagle_cooldown ? 10 : 120;
    else if (field == &kCallIn && cooldown == &eagle_cooldown) eagle_call_in = value ? value->number : 3;
    else if (field == &kCallIn && cooldown == &strafing_cooldown) strafing_call_in = value ? value->number : 3;
    else if (field == &kCallIn && cooldown == &second_eagle_cooldown) second_eagle_call_in = value ? value->number : 4;
    else if (field == &kUses && cooldown == &sentry_cooldown) sentry_uses = value ? value->number : 4;
    else if (field == &kUses && cooldown == &support_cooldown) support_uses = value ? value->number : 3;
    else if (field == &kUses && cooldown == &eagle_cooldown) eagle_uses = value ? value->number : 3;
    else if (field == &kUses && cooldown == &strafing_cooldown) strafing_uses = value ? value->number : 3;
    else if (field == &kUses && cooldown == &second_eagle_cooldown) second_eagle_uses = value ? value->number : 2;
    else CHECK(0 && "Unexpected edit");
    live_sets += value != NULL;
    return field == &kUses ? HF_APPLIES_MISSION : HF_APPLIES_NOW;
}
static int Matches(uintptr_t at, const char* pin)
{
    if (!pins_match) return 0;
    if (at == shadow_player_pin) return 1;
    int player_witness = 0;
    for (size_t i = 0; i < sizeof kPlayerWitnesses / sizeof kPlayerWitnesses[0]; ++i)
        player_witness |= at == (uintptr_t)image + kPlayerWitnesses[i].rva;
    if (at == (uintptr_t)image + BRIEFING_CARD_CHECK || player_witness)
    {
        const unsigned char* bytes = (const unsigned char*)at;
        for (size_t i = 0; *pin; ++i)
        {
            unsigned expected;
            if (sscanf(pin, "%2x", &expected) != 1 || bytes[i] != expected) return 0;
            pin += 2;
            if (*pin == ' ') ++pin;
            else if (*pin) return 0;
        }
        return 1;
    }
    if (at == (uintptr_t)image + 0x136F5E0)
        return (strstr(pin, "F0 2D DA 04") != NULL) == relocated_remove_pin;
    if (at == (uintptr_t)image + 0x136E6C1)
        return (strstr(pin, "F0 2D DA 04") != NULL) == relocated_sort_pin;
    return 1;
}

static int Mods(HfMod* unused, uint32_t index, HfModInfo* out)
{
    if (index == 0)
    {
        *out = (HfModInfo){sizeof *out, HF_MOD_CODE, "fixture.unrelated", "", "", 1};
        return 1;
    }
    if (index != 1 || !compatibility_mod_present) return 0;
    *out = (HfModInfo){sizeof *out, HF_MOD_CODE, compatibility_mod_id, "", "", compatibility_mod_loaded};
    return 1;
}

static void SetBriefingSignature(int relocated)
{
    static const unsigned char original[] = {
        0x48, 0x8D, 0x8B, 0x78, 0x3A, 0x05, 0x00, 0x49, 0x8B, 0xD7, 0xE8, 0x39, 0xE8, 0x42, 0x00
    };
    static const unsigned char moved[] = {
        0x48, 0x8D, 0x8B, 0xA8, 0x89, 0x27, 0x00, 0x49, 0x8B, 0xD7, 0xE8, 0x39, 0xE8, 0x42, 0x00
    };
    memcpy(image + BRIEFING_CARD_CHECK, relocated ? moved : original, sizeof original);
}

static unsigned char health_manager[0x1100], *health_manager_pointer = health_manager;
static uintptr_t Global(HfMod* unused, const char* name)
{
    if (!strcmp(name, "PlayerManager")) return (uintptr_t)&slot_players;
    if (!strcmp(name, "GameMode")) return (uintptr_t)&slot_mode;
    if (!strcmp(name, "HealthManager")) return (uintptr_t)&health_manager_pointer;
    if (!strcmp(name, "Clock")) return (uintptr_t)&fixture_clock;
    return local_ready ? (uintptr_t)&local_pointer : 0;
}
static int Subscribe(HfMod* unused, uint32_t kind, HfListener listener, void* data, int32_t priority)
{
    ++subscription_calls;
    if (kind == HF_ON_STRATAGEM) stratagem_callback = (HfStratagemListener)listener;
    return 1;
}
static int OnEvent(HfMod* unused, HfEvent event, HfEventCallback callback, void* data)
{
    if (event == HF_EVENT_ENTITIES_READY) entities_ready_callback = callback;
    return 0;
}
static int OnTick(HfMod* unused, HfTickCallback callback, void* data) { return 1; }
static int OriginalInput(uintptr_t button, uintptr_t input)
{
    last_button = button;
    last_input = input;
    return input_result;
}
static unsigned picker_appends;
static void OriginalPickerAppend(void* list, uint32_t key, uint32_t section, uint8_t enabled, uint8_t blocked)
{
    CHECK(list == image && section == 2 && enabled == 1 && blocked == 0);
    ++picker_appends;
}
static unsigned picker_frames, picker_colour_calls;
static const float* picker_frame_rgb;
static void OriginalPickerFrame(void* wrapper, float dt)
{
    ++picker_frames;
    if (picker_frame_rgb)
        memcpy((uint8_t*)wrapper + PICKER_WRAPPER_LIST + PICKER_ROW_START + PICKER_TILE_START +
            PICKER_TILE_BORDER + PICKER_ELEMENT_RGB, picker_frame_rgb, 3 * sizeof(float));
}
static void PickerColour(void* element, const float* rgb)
{
    memcpy((uint8_t*)element + PICKER_ELEMENT_RGB, rgb, 3 * sizeof(float));
    ++picker_colour_calls;
}
static void PickerImage(void* element, uint64_t image_id)
{
    memcpy((uint8_t*)element + 0x150, &image_id, sizeof image_id);
}
static void PickerOpacity(void* element, float opacity)
{
    memcpy((uint8_t*)element + 0x44, &opacity, sizeof opacity);
}
static int PickerShowsImage(const unsigned char* element, uint64_t expected, float opacity)
{
    return !memcmp(element + 0x150, &expected, sizeof expected) &&
        !memcmp(element + 0x44, &opacity, sizeof opacity);
}
static HfFn_SendMissionEndTelemetry telemetry_detour;
static int telemetry_sent, telemetry_hook_refused, telemetry_fallback_logs;
static void SendTelemetry(uint64_t player, const uint8_t* outcome, uint8_t r8, uint8_t r9) { ++telemetry_sent; }
static int Hook(HfMod* unused, uintptr_t target, void* detour, void** original)
{
    if (target == (uintptr_t)image + EAGLE_TARGET_PLAN && detour == (void*)EagleObserveTargets) return 1;
    if (target == (uintptr_t)image + PICKER_FRAME && detour == (void*)UpdatePickerTint)
    {
        *original = (void*)OriginalPickerFrame;
        return 0;
    }
    if (target == (uintptr_t)image + MISSION_END_TELEMETRY)
    {
        if (telemetry_hook_refused) return 1;
        telemetry_detour = (HfFn_SendMissionEndTelemetry)detour;
        *original = (void*)SendTelemetry;
        return 0;
    }
    CHECK(target == (uintptr_t)image + READY_INPUT && detour == (void*)ReadyInput);
    if (hook_refused) return 1;
    *original = (void*)OriginalInput;
    return 0;
}
static int HookFunction(HfMod* unused, const char* name, void* detour, void** original, int32_t priority) { return 1; }
static void MissionOutcome(const char* outcome) { telemetry_detour(0, (const uint8_t*)outcome, 0, 0); }
static const char* Logs(HfMod* unused) { return "fixture"; }
static void Log(HfMod* unused, const char* format, ...)
{
    if (!strcmp(format, "Auto-stim: limb %u healing refused.")) ++stim_limb_refused_logs;
    if (!strcmp(format, "Auto-stim: limb healing unavailable.")) ++stim_limb_unavailable_logs;
    if (!strcmp(format, "Player manager layout unavailable: instruction signatures or required mod do not match."))
        ++player_layout_unavailable_logs;
    if (strstr(format, "SendMissionEndTelemetry") && strstr(format, "reduction") && strstr(format, "full"))
        ++telemetry_fallback_logs;
    va_list arguments;
    va_start(arguments, format);
    vprintf(format, arguments);
    puts("");
    va_end(arguments);
}
static unsigned Amount(uint32_t id)
{
    unsigned amount = 0;
    CHECK(ItemRecord(&api, (uintptr_t)manager, id, &amount));
    return amount;
}
static void SetAmount(uint32_t id, unsigned amount)
{
    unsigned previous;
    uintptr_t record = ItemRecord(&api, (uintptr_t)manager, id, &previous);
    CHECK(record);
    memcpy((void*)(record + 0xB0), &amount, 4);
    uint32_t state = amount ? 2 : 1;
    memcpy((void*)(record + 0x14), &state, 4);
}
static void Remove(uintptr_t unused, uint32_t id, uint32_t amount)
{
    int currency = 0;
    for (size_t i = 0; i < CURRENCY_COUNT; ++i) currency |= id == kCurrencies[i].id;
    CHECK(currency);
    if (remove_failed) return;
    unsigned before = Amount(id);
    SetAmount(id, before > amount ? before - amount : 0);
}
static void Add(uintptr_t unused, uint32_t id, uint32_t amount, uint32_t source, const char* text, int extra)
{
    CHECK(!source && !text && !extra);
    add_calls++;
    if (add_failed == 1) return;
    unsigned before;
    uintptr_t record = ItemRecord(&api, (uintptr_t)manager, id, &before);
    CHECK(record);
    unsigned cap;
    memcpy(&cap, (const void*)(record + 0x18), sizeof cap);
    uint64_t after = (uint64_t)before + amount - (add_failed == 2 ? 1 : 0);
    unsigned limit = cap ? cap : UINT_MAX;
    SetAmount(id, after > limit ? limit : (unsigned)after);
}

int SmrOpenLedger(const char* logs, const SmrWallet* initial, SmrWallet* saved, char* result, size_t size)
{
    CHECK(!strcmp(logs, "fixture"));
    if (!wallet_exists)
    {
        stored_wallet = *initial;
        wallet_exists = 1;
    }
    *saved = stored_wallet;
    return 1;
}

int SmrWriteLedger(const SmrWallet* wallet, char* result, size_t size)
{
    CHECK(wallet_exists);
    for (size_t i = 0; i < CURRENCY_COUNT; ++i)
        CHECK(wallet->amount[i] == Amount(kCurrencies[i].id));
    ++wallet_writes;
    snprintf(result, size, "Wallet fixture %s.", wallet_refused ? "failed" : "saved");
    if (wallet_refused) return 0;
    stored_wallet = *wallet;
    return 1;
}
static void CaptureFixtureConfig(const SmrConfigInput* input, const char* text)
{
    if (input && input->capture) strcpy(input->capture, text);
}
int SmrLoadUpgradeConfig(SmrUpgradeTuning tuning[SMR_UPGRADE_COUNT], char* result, size_t size,
    const SmrConfigInput* input)
{
    tuning[SMR_UPGRADE_ORBITAL] = (SmrUpgradeTuning){.price = {2000, 10, 5, 1, 10}, .cooldown_percent = -66, .other_cooldown_percent = 50};
    tuning[SMR_UPGRADE_EAGLE] = (SmrUpgradeTuning){.price = {2000, 10, 5, 1, 10}, .other_cooldown_percent = 50,
        .cooldown_seconds = 20, .call_in_extra_seconds = 2, .rearm_seconds = 30};
    tuning[SMR_UPGRADE_DEFENSIVE] = (SmrUpgradeTuning){.price = {2000, 10, 5, 1, 10}, .cooldown_percent = -75, .other_cooldown_percent = 50};
    tuning[SMR_UPGRADE_SUPPORT] = (SmrUpgradeTuning){.price = {2000, 10, 5, 1, 13}, .cooldown_percent = -50, .other_cooldown_percent = 50};
    tuning[SMR_UPGRADE_EXTRA_SLOT] = (SmrUpgradeTuning){.price = {[REQUISITION_SLIPS] = 2000, [FORGE_CREDITS] = 50},
        .other_cooldown_percent = 10};
    CaptureFixtureConfig(input, "{}");
    return 1;
}
const SmrEquipmentGroup* SmrEquipmentGroups(const SmrEquipmentCatalogue* catalogue, size_t* count)
{
    *count = EQUIPMENT_GROUP_COUNT;
    return kEquipmentGroups;
}
int SmrLoadEquipmentConfig(SmrEquipmentCatalogue** catalogue, char* result, size_t size, const SmrConfigInput* input)
{
    const double values[][16] = {
        {225, 1000, 5, 4, 3, 100, 100, 0, 0, 0, 40, 20, 1, 2, 2, 0},
        {225, 450, 2, 2}, {450, 225, 4, 4},
        {0, 0, -15, -33, -33}, {-25, 4, 4, 4, 4}, {50, 2, 2, 2, 2}
    };
    size_t next = 0;
    for (size_t i = 0; i < EQUIPMENT_GROUP_COUNT; ++i)
    {
        SmrEquipmentGroup* group = &kEquipmentGroups[i];
        for (size_t c = 0; c < group->count; ++c, ++next)
        {
            group->choices[c].price[SUPER_SAMPLES] = 5;
            for (size_t e = 0; e < group->choices[c].edit_count; ++e)
                if (!group->choices[c].edits[e].projectile) group->choices[c].edits[e].value = values[next][e];
        }
    }
    CaptureFixtureConfig(input, "{}");
    return 1;
}
int SmrLoadStratagemConfig(SmrStratagemTuning* tuning, char* result, size_t size, const SmrConfigInput* input)
{
    *tuning = (SmrStratagemTuning){.price = {
        [SMR_TIER_PLUS] = {[COMMON_SAMPLES] = 15}, [SMR_TIER_ELITE] = {[RARE_SAMPLES] = 10},
        [SMR_TIER_SUPER] = {[SUPER_SAMPLES] = 5}},
        .ammo_percent = 20, .health_percent = 25, .laser_bonus_percent = 33, .laser_penalty_percent = 15,
        .eagle_call_in_extra_seconds = 2, .eagle_follow_up_delay_ms = 750, .railcannon_follow_up_delay_ms = 2000,
        .eagle_follow_up_distance_min = 3, .eagle_follow_up_distance_max = 6,
        .eagle_follow_up_angle_min_degrees = 6, .eagle_follow_up_angle_max_degrees = 12,
        .eagle_uses = 1};
    CaptureFixtureConfig(input, "{}");
    return 1;
}
int SmrLoadHelldiverConfig(SmrHelldiverTuning tuning[SMR_PERK_COUNT], char* result, size_t size,
    const SmrConfigInput* input)
{
    const SmrHelldiverTuning plus = {.price = {[COMMON_SAMPLES] = 50}}, elite = {.price = {[RARE_SAMPLES] = 25}},
        super = {.price = {[SUPER_SAMPLES] = 5}};
    tuning[SMR_PERK_PRIMARY_TRADEOFF] = plus;
    tuning[SMR_PERK_PRIMARY_TRADEOFF].primary_ammo_percent = -50;
    tuning[SMR_PERK_PRIMARY_TRADEOFF].secondary_ammo_percent = 50;
    tuning[SMR_PERK_SECONDARY_TRADEOFF] = plus;
    tuning[SMR_PERK_SECONDARY_TRADEOFF].secondary_ammo_percent = -50;
    tuning[SMR_PERK_SECONDARY_TRADEOFF].primary_ammo_percent = 50;
    tuning[SMR_PERK_GRENADE_KIT] = plus;
    tuning[SMR_PERK_GRENADE_KIT].throwables_percent = -50;
    tuning[SMR_PERK_GRENADE_KIT].armor_percent = -10;
    tuning[SMR_PERK_GRENADE_KIT].primary_ammo_percent = 33;
    tuning[SMR_PERK_GRENADE_KIT].secondary_ammo_percent = 33;
    tuning[SMR_PERK_ARMORED] = elite;
    tuning[SMR_PERK_ARMORED].armor_percent = 25;
    tuning[SMR_PERK_ARMORED].primary_ammo_percent = -10;
    tuning[SMR_PERK_ARMORED].secondary_ammo_percent = -10;
    tuning[SMR_PERK_SPRINTER] = elite;
    tuning[SMR_PERK_SPRINTER].sprint_percent = 10;
    tuning[SMR_PERK_SPRINTER].stamina_percent = -25;
    tuning[SMR_PERK_ENDURANCE] = elite;
    tuning[SMR_PERK_ENDURANCE].stamina_percent = 25;
    tuning[SMR_PERK_ENDURANCE].sprint_percent = -10;
    tuning[SMR_PERK_AUTO_STIM] = super;
    tuning[SMR_PERK_AUTO_STIM].health_percent = 20;
    tuning[SMR_PERK_AUTO_STIM].cooldown_seconds = 30;
    tuning[SMR_PERK_AUTO_STIM].armor_percent = -10;
    tuning[SMR_PERK_FIELD_MEDIC] = super;
    tuning[SMR_PERK_FIELD_MEDIC].movement_percent = -10;
    tuning[SMR_PERK_FIELD_MEDIC].armor_percent = -10;
    tuning[SMR_PERK_FIELD_MEDIC].heal_per_second = 1;
    tuning[SMR_PERK_HELLNAUT] = super;
    tuning[SMR_PERK_HELLNAUT].armor_percent = 33;
    tuning[SMR_PERK_HELLNAUT].movement_percent = -5;
    tuning[SMR_PERK_HELLNAUT].sprint_percent = -5;
    tuning[SMR_PERK_HELLNAUT].stamina_percent = -5;
    tuning[SMR_PERK_HELLNAUT].armor_level = 2;
    tuning[SMR_PERK_HELLNAUT].has_armor_level = 1;
    CaptureFixtureConfig(input, "{}");
    return 1;
}

int SmrLoadPrices(const char* const* names, unsigned* prices, size_t count, char* result, size_t size,
    const SmrConfigInput* input)
{
    if (prices_refused)
    {
        snprintf(result, size, "Synthetic invalid price file.");
        return 0;
    }
    CHECK(count == PRICE_COUNT);
    for (size_t i = 0; i < count; ++i)
    {
        CHECK(!strcmp(names[i], kLoadoutPrices[i].name));
        /* Use the fixture's prices, independently of the price blueprint. */
        prices[i] = i == PriceIndex("R-36 Eruptor") ? (input && input->text ? atoi(input->text) : 750) :
            i == PriceIndex("MS-11 Solo Silo") ? 2000 : i < 62 ? 500 : 0;
    }
    CaptureFixtureConfig(input, "750");
    return 1;
}
void SmrEnsureConfigFiles(HfMod* mod) { ++config_file_checks; }
static int config_attention;
const char* SmrConfigAttention(void) { return config_attention ? "Cannot repair prices.json." : ""; }
void SmrAcknowledgeConfigAttention(void) { config_attention = 0; }
int SmrLoadExchangeRates(unsigned points[CURRENCY_COUNT], char* result, size_t size, const SmrConfigInput* input)
{
    const unsigned common = input && input->text ? (unsigned)atoi(input->text) : 50;
    if (!common)
    {
        snprintf(result, size, "Invalid fixture exchange points.");
        return 0;
    }
    const unsigned configured[CURRENCY_COUNT] = {1, common, 75, 200, 750};
    memcpy(points, configured, sizeof configured);
    CaptureFixtureConfig(input, "50");
    return 1;
}
int SmrLoadMissionRewards(unsigned* rate, char* result, size_t size, const SmrConfigInput* input)
{
    *rate = input && input->text ? (unsigned)atoi(input->text) : fixture_mission_rate;
    char text[32];
    snprintf(text, sizeof text, "%u", fixture_mission_rate);
    CaptureFixtureConfig(input, text);
    return 1;
}
int SmrLoadModdedContent(HfMod* mod, AccessItem* items, const char** item_keys, size_t* item_count,
    unsigned* declared_prices, SmrModdedEnemy* enemies, size_t* enemy_count, unsigned* declared_rewards,
    const char* const* builtin_enemy_names,
    size_t builtin_enemy_count, char* result, size_t size)
{
    return 1;
}

static size_t EnemyNamed(const char* name)
{
    for (size_t i = 0; i < ENEMY_COUNT; ++i)
        if (!strcmp(kEnemies[i].name, name)) return i;
    CHECK(0 && "Missing expected enemy.");
    return 0;
}
int SmrLoadKillRewards(const char* const* names, unsigned* values, size_t count, char* result, size_t size,
    const SmrConfigInput* input)
{
    if (kill_rewards_refused)
    {
        snprintf(result, size, "Synthetic invalid kill rewards.");
        return 0;
    }
    CHECK(count == ENEMY_COUNT);
    for (size_t i = 0; i < count; ++i)
    {
        CHECK(!strcmp(names[i], kEnemies[i].name));
        values[i] = !strcmp(names[i], "Bile Titan - Strider") ? 500 : !strcmp(names[i], "Charger") ? 100 :
            !strcmp(names[i], "Stalker") ? 0 : SMR_KILL_DEFAULT_VALUE;
    }
    CaptureFixtureConfig(input, "{}");
    return 1;
}
int SmrLoadLiveValues(int prices, const char* const* names, unsigned* values, size_t count,
    size_t builtin_count, const char* const* modded_enemy_titles, char* result, size_t size, const SmrConfigInput* input)
{
    return prices ? SmrLoadPrices(names, values, count, result, size, input) :
        SmrLoadKillRewards(names, values, count, result, size, input);
}
static int GearCheckout(unsigned* total, int* pending)
{
    unsigned price[CURRENCY_COUNT];
    SmrCheckoutAction action = SmrCheckout(total, price, pending);
    for (size_t i = 0; i < CURRENCY_COUNT; ++i) CHECK(!price[i]);
    return action == SMR_CHECKOUT_PURCHASE;
}
static void Tick(void) { ShopTick(&mod, 1.0f / 60.0f, NULL); }
static void WaitFor(int state)
{
    ULONGLONG deadline = GetTickCount64() + 10000;
    for (;;)
    {
        Tick();
        AcquireSRWLockShared(&shop_lock);
        int now = charge.state;
        ReleaseSRWLockShared(&shop_lock);
        if (now == state) break;
        CHECK(GetTickCount64() < deadline);
        Sleep(5);
    }
}
static void Put32(unsigned char* at, uint32_t value) { memcpy(at, &value, 4); }
static void PutPointer(unsigned offset, void* pointer) { memcpy(image + offset, &pointer, sizeof pointer); }

static void SetPlayerSignatures(int relocated)
{
    static const struct { unsigned rva; const char* bytes; } fixture[] = {
        {0x5409CA, "48 6B C2 38 0F 57 C0 0F 11 84 18 C8 02 00 00"},
        {0x62C72B, "45 85 D2 74 17 4C 8D 89 C8 02 00 00"},
        {0x6094D7, "48 6B C2 38 42 83 BC 20 E0 02 00 00"},
        {0x5408F3, "4C 89 94 18 E0 02 00 00"},
        {0x54086A, "41 8D 40 01 83 F8 04"},
        {0x54093A, "FF C0 83 F8 04"},
        {0x60CA9A, "FF C0 83 F8 04"},
        {0x60CBB7, "41 8D 40 01 83 F8 04"},
        {0x62C721, "41 8B C0 44 8B 91 84 00 00 00"},
        {0x54094C, "80 3A 00 8B 83 84 00 00 00"},
        {0xACC622, "41 3B 86 84 00 00 00"},
        {0x62C751, "48 8B 8C C1 E8 00 00 00"},
        {0x5408FB, "48 89 94 CB E8 00 00 00"},
        {0xACC638, "49 8B 84 C6 E8 00 00 00"},
        {0xACC665, "48 C1 E0 05 4D 03 E6 42 8B 94 30 A8 03 00 00"}
    };
    for (size_t i = 0; i < sizeof fixture / sizeof fixture[0]; ++i)
    {
        const char* bytes = fixture[i].bytes;
        size_t at = fixture[i].rva;
        while (*bytes)
        {
            unsigned value;
            CHECK(sscanf(bytes, "%2x", &value) == 1);
            image[at++] = (uint8_t)value;
            bytes += 2;
            if (*bytes == ' ') ++bytes;
            else CHECK(!*bytes);
        }
    }
    if (relocated)
    {
        Put32(image + 0x5409D5, 0x878);
        Put32(image + 0x62C733, 0x878);
        Put32(image + 0x6094DF, 0x890);
        Put32(image + 0x5408F7, 0x890);
        image[0x540870] = image[0x54093E] = image[0x60CA9E] = image[0x60CBBD] = 8;
    }
}

static void SetFollowupPlayer(uint8_t* players, uint32_t peer_offset, uint32_t index, uint64_t peer,
    uint8_t* descriptor, uint32_t player, uint32_t network)
{
    Put32(descriptor + 8, player);
    const uintptr_t address = (uintptr_t)descriptor;
    memcpy(players + PLAYER_SLOT_DESCRIPTOR + index * sizeof address, &address, sizeof address);
    memcpy(players + peer_offset + index * PLAYER_SLOT_PEER_STRIDE, &peer, sizeof peer);
    Put32(players + PLAYER_SLOT_AVATAR_NETWORK + index * PLAYER_SLOT_AVATAR_STRIDE, network);
}

static uintptr_t picker_refused_write;
static int WriteU32If(HfMod* unused, uintptr_t at, uint32_t expected, uint32_t value)
{
    uint32_t actual;
    if (at == picker_refused_write || Read(at, &actual, sizeof actual) || actual != expected) return 1;
    Put32((unsigned char*)at, value);
    ++starting_uses_writes;
    return 0;
}

static uint32_t NativeStartingUses(uintptr_t customization, uint64_t peer, uint32_t type, char flag)
{
    CHECK(customization == (uintptr_t)manager && peer == local.peer && !flag);
    if (type == HF_STRATAGEM_EAGLE_AIRSTRIKE) return (uint32_t)eagle_uses + 1;
    if (type == HF_STRATAGEM_EAGLE_STRAFING_RUN) return (uint32_t)strafing_uses + 1;
    CHECK(type == HF_STRATAGEM_EAGLE_500KG_BOMB);
    return (uint32_t)second_eagle_uses;
}

static unsigned char* PickerCard(void) { return picker_screen + READY_CARD; }
static void SetPickerSelection(unsigned char* loadout)
{
    memcpy(PickerCard() + READY_SELECTION, &loadout, sizeof loadout);
}
static void Pick(uint32_t primary, uint32_t stratagem)
{
    Put32(profile + 0x40, primary);
    Put32(history + LOADOUT, primary);
    Put32(history + LOADOUT + WEAPON_STRIDE, HF_ITEM_P2_PEACEMAKER);
    Put32(history + LOADOUT + 2 * WEAPON_STRIDE, HF_ITEM_G12_HIGH_EXPLOSIVE);
    Put32(history + LOADOUT + STRATAGEM_COUNT, stratagem ? 1 : 0);
    Put32(history + LOADOUT + STRATAGEM_SLOTS, stratagem);
    Put32(profile + 0x4C, stratagem ? 0x4FB52679u : 0);
}

static void OpenCheckout(void)
{
    if (CheckoutGate() == CHECKOUT_OPEN) return;
    SmrFinishCheckout(0);
    InterlockedExchange(&checkout_gate, CHECKOUT_REQUESTED);
    CHECK(SmrTakeCheckoutRequest());
}

static int BuyCheckout(void) { return SmrConfirmCheckout(&mod, SMR_CHECKOUT_PURCHASE); }

static int BuyItem(size_t i)
{
    if (i >= PRICE_COUNT) return 0;
    if (charge.state == CHARGE_IDLE)
    {
        OpenCheckout();
        Pick(i == 0 ? HF_ITEM_R36_ERUPTOR : HF_ITEM_AR23_LIBERATOR,
            i == PriceIndex("MS-11 Solo Silo") ? HF_STRATAGEM_MS11_SOLO_SILO : 0);
        memset(&checkout_equipped, 0, sizeof checkout_equipped);
        checkout_valid = ReadEquippedItems(&mod, &checkout_equipped, checkout_items, &checkout_stratagems);
    }
    return BuyCheckout();
}

static int ReadyWithoutPurchase(uintptr_t button, uintptr_t input)
{
    int result = ReadyInput(button, input);
    if (!SmrTakeCheckoutRequest()) return result;
    CHECK(result == 0);
    if (!SmrConfirmCheckout(&mod, SMR_CHECKOUT_CONTINUE))
    {
        SmrFinishCheckout(0);
        return 0;
    }
    SmrFinishCheckout(1);
    return ReadyInput(button, input);
}

static void TestReadyGate(void)
{
    size_t silo = PriceIndex("MS-11 Solo Silo");
    uintptr_t button = (uintptr_t)PickerCard() + READY_BUTTON;
    Pick(HF_ITEM_AR23_LIBERATOR, HF_STRATAGEM_MS11_SOLO_SILO);
    Put32(history + LOADOUT + STRATAGEM_COUNT, 4);
    unsigned char before[LOADOUT + STRATAGEM_COUNT + 4];
    memcpy(before, history, sizeof before);
    unsigned balance_before = wallet;
    CHECK(!ReadyInput(button, 1234));
    CHECK(SmrTakeCheckoutRequest() && !SmrTakeCheckoutRequest());
    CHECK(!ReadyInput(button, 1234) && !SmrTakeCheckoutRequest()); /* Can't bypass or reopen the active shop. */
    unsigned total;
    int pending;
    CHECK(GearCheckout(&total, &pending) && total == kLoadoutPrices[silo].requisition && !pending);
    CHECK(!SmrConfirmCheckout(&mod, SMR_CHECKOUT_CONTINUE)); /* Gear access is still unpaid. */
    SmrFinishCheckout(0);
    CHECK(!SmrTakeCheckoutRequest());
    CHECK(!ReadyInput(button, 1234) && SmrTakeCheckoutRequest()); /* Cancel requires a new press. */
    SmrFinishCheckout(0);
    CHECK(!memcmp(before, history, sizeof before) && wallet == balance_before && !access[0] && !access[silo]);
    CHECK(last_button == button && last_input == 1234);
    CHECK(*(uint32_t*)(history + LOADOUT + STRATAGEM_COUNT) == 4);
    access[silo] = 1;
    CHECK(ReadyWithoutPurchase(button, 1234) == 1);
    access[silo] = 0;
    CHECK(ReadyInput(button + 8, 1234) == 1);
    Put32(picker_menu, 0);
    CHECK(ReadyInput(button, 1234) == 1);
    Put32(picker_menu, 11);
    input_result = 0;
    CHECK(!ReadyInput(button, 1234));
    input_result = 2;
    CHECK(ReadyInput(button, 1234) == 2);
    input_result = 1;
    Pick(HF_ITEM_AR23_LIBERATOR, 0);
    SmrItemSet free_selection;
    CHECK(ReadEquippedItems(&mod, &free_selection, NULL, NULL));
    CHECK(SmrItemSetEqual(&free_selection, &(SmrItemSet){0}));
    extra_pick = kLoadoutPrices[PriceIndex("A/ARC-3 Tesla Tower")].id;
    upgrade_selected = SMR_UPGRADE_EXTRA_SLOT;
    SmrItemSet free_extra = WithExtraAccess(free_selection);
    CHECK(SmrItemSetEqual(&free_extra, &free_selection));
    extra_pick = 0;
    upgrade_selected = SMR_UPGRADE_NONE;
    CHECK(ReadyWithoutPurchase(button, 1234) == 1);
    Put32(history + RECORD_STRIDE + LOADOUT + STRATAGEM_COUNT, 1);
    Put32(history + RECORD_STRIDE + LOADOUT + STRATAGEM_SLOTS, HF_STRATAGEM_MS11_SOLO_SILO);
    CHECK(ReadyWithoutPurchase(button, 1234) == 1);
    Pick(HF_ITEM_R36_ERUPTOR, 0);
    CHECK(!ReadyWithoutPurchase(button, 1234));
    access[0] = 1;
    CHECK(ReadyWithoutPurchase(button, 1234) == 1);
    access[0] = 0;
    local_ready = 0;
    CHECK(!ReadyInput(button, 1234));
    local_ready = 1;
    unreadable_at = (uintptr_t)history + LOADOUT + STRATAGEM_COUNT;
    CHECK(!ReadyInput(button, 1234) && !SmrTakeCheckoutRequest());
    unreadable_at = 0;
    Put32(history + LOADOUT + STRATAGEM_COUNT, MAX_STRATAGEMS + 1);
    CHECK(!ReadyInput(button, 1234) && !SmrTakeCheckoutRequest());
    Pick(HF_ITEM_R36_ERUPTOR, 0);
    access[0] = 1;
    CHECK(!ReadyInput(button, 1234) && SmrTakeCheckoutRequest());
    CHECK(SmrConfirmCheckout(&mod, SMR_CHECKOUT_CONTINUE) && SmrCheckoutComplete());
    input_result = 0;
    CHECK(!ReadyInput(button, 1234)); /* Still awaiting checkout closure. */
    SmrFinishCheckout(1);
    CHECK(!ReadyInput(button + 8, 1234) && CheckoutGate() == CHECKOUT_RESUME);
    CHECK(ReadyInput(button, 1234) == 1 && CheckoutGate() == CHECKOUT_IDLE);
    CHECK(!ReadyInput(button, 1234)); /* Never toggle Ready twice. */
    OpenCheckout();
    CHECK(SmrConfirmCheckout(&mod, SMR_CHECKOUT_CONTINUE));
    SmrFinishCheckout(1);
    Pick(HF_ITEM_AR23_LIBERATOR, 0);
    CHECK(!ReadyInput(button, 1234) && CheckoutGate() == CHECKOUT_IDLE);
    OpenCheckout();
    CHECK(SmrConfirmCheckout(&mod, SMR_CHECKOUT_CONTINUE));
    SmrFinishCheckout(1);
    Put32(picker_menu, 0);
    CHECK(!ReadyInput(button, 1234) && CheckoutGate() == CHECKOUT_IDLE);
    Put32(picker_menu, 11);
    access[0] = 0;
    input_result = 1;
    ready_input_original = NULL;
    pins_match = 0;
    CHECK(!InstallReadyGate(&mod) && !ready_input_original);
    pins_match = 1;
    hook_refused = 1;
    CHECK(!InstallReadyGate(&mod) && !ready_input_original && shop_failed);
    shop_failed = 0;
    hook_refused = 0;
    CHECK(InstallReadyGate(&mod));
    puts("PASS Ready gate: unpurchased selections blocked; purchased, other-player and unrelated inputs preserved");
    Pick(HF_ITEM_AR23_LIBERATOR, 0);
    Tick();
}

static void TestBriefingCompatibility(void)
{
    enum { COMPLEX_CARD = 0x2789A8 };
    size_t silo = PriceIndex("MS-11 Solo Silo");
    unsigned char* screen = calloc(1, COMPLEX_CARD + READY_PEER + sizeof(uint64_t));
    CHECK(screen);
    unsigned char* original = screen + READY_CARD;
    unsigned char* moved = screen + COMPLEX_CARD;
    unsigned char moved_loadout[STRATAGEM_COUNT + sizeof(uint32_t)] = {0};
    unsigned char* original_selection = history + LOADOUT;
    unsigned char* moved_selection = moved_loadout;
    memcpy(original + READY_SELECTION, &original_selection, sizeof original_selection);
    memcpy(moved + READY_SELECTION, &moved_selection, sizeof moved_selection);
    memcpy(original + READY_PEER, &local.peer, sizeof local.peer);
    memcpy(moved + READY_PEER, &local.peer, sizeof local.peer);
    uintptr_t screen_pointer = (uintptr_t)screen;
    memcpy(picker_menu + READY_SCREEN, &screen_pointer, sizeof screen_pointer);
    uintptr_t original_button = (uintptr_t)original + READY_BUTTON, moved_button = (uintptr_t)moved + READY_BUTTON;
    Put32(moved_loadout, HF_ITEM_AR23_LIBERATOR);

    compatibility_mod_present = compatibility_mod_loaded = 1;
    SetBriefingSignature(0);
    Pick(HF_ITEM_R36_ERUPTOR, HF_STRATAGEM_MS11_SOLO_SILO);
    Tick();
    wallet_writes = 0;
    SmrLoadoutQuote quote;
    CHECK(SmrQuoteLoadout(&mod, &quote) && quote.total == 2750 && quote.balance_ready && quote.balance == 5000);

    SetBriefingSignature(1);
    compatibility_mod_present = 0;
    CHECK(!SmrQuoteLoadout(&mod, &quote));
    compatibility_mod_present = 1;
    compatibility_mod_loaded = 0;
    CHECK(!SmrQuoteLoadout(&mod, &quote));
    Tick();
    unsigned balance;
    CHECK(!SmrBalance(&balance) && !shop_failed);
    compatibility_mod_loaded = 1;
    compatibility_mod_id = "fixture.unrelated";
    CHECK(!SmrQuoteLoadout(&mod, &quote));
    compatibility_mod_id = NULL;
    CHECK(!SmrQuoteLoadout(&mod, &quote));
    compatibility_mod_id = "cowboybingus.complex-operations";
    api.mods = NULL;
    CHECK(!SmrQuoteLoadout(&mod, &quote));
    api.mods = Mods;
    uint32_t api_size = api.size;
    api.size = offsetof(HfApi, mods);
    CHECK(!SmrQuoteLoadout(&mod, &quote));
    api.size = api_size;
    Tick();
    CHECK(SmrBalance(&balance) && balance == 5000);
    CHECK(SmrQuoteLoadout(&mod, &quote) && quote.total == 0);

    uint64_t other = local.peer + 1;
    memcpy(moved + READY_PEER, &other, sizeof other);
    CHECK(!SmrQuoteLoadout(&mod, &quote));
    CHECK(!ReadyInput(moved_button, 1234) && !SmrTakeCheckoutRequest());
    memcpy(moved + READY_PEER, &local.peer, sizeof local.peer);
    CHECK(ReadyInput(original_button, 1234) == 1);
    CHECK(!ReadyInput(moved_button, 1234) && SmrTakeCheckoutRequest());
    CHECK(SmrConfirmCheckout(&mod, SMR_CHECKOUT_CONTINUE));
    SmrFinishCheckout(1);
    CHECK(ReadyInput(moved_button, 1234) == 1 && CheckoutGate() == CHECKOUT_IDLE);

    SetBriefingSignature(0);
    Tick();
    CHECK(!ReadyInput(original_button, 1234) && SmrTakeCheckoutRequest());
    unsigned total;
    int pending;
    CHECK(GearCheckout(&total, &pending) && total == 2750 && !pending);
    CHECK(BuyCheckout() && charge.state == CHARGE_QUEUED);
    SetBriefingSignature(1);
    Tick();
    CHECK(charge.state == CHARGE_IDLE && !shop_failed && !access[0] && !access[silo] &&
        !wallet_writes && Amount(REQUISITION) == 5000);
    SmrFinishCheckout(0);

    Put32(moved_loadout, HF_ITEM_R36_ERUPTOR);
    Put32(moved_loadout + STRATAGEM_COUNT, 1);
    Put32(moved_loadout + STRATAGEM_SLOTS, HF_STRATAGEM_MS11_SOLO_SILO);
    SetBriefingSignature(0);
    Tick();
    CHECK(!ReadyInput(original_button, 1234) && SmrTakeCheckoutRequest());
    CHECK(BuyCheckout());
    switch_layout_on_state = 1;
    ProcessPurchase(&mod, (uintptr_t)manager, 1, 5000, CHARGE_QUEUED);
    CHECK(!switch_layout_on_state && charge.state == CHARGE_IDLE && !wallet_writes &&
        Amount(REQUISITION) == 5000 && !access[0] && !access[silo]);
    SmrFinishCheckout(0);

    Tick();
    CHECK(!ReadyInput(moved_button, 1234) && SmrTakeCheckoutRequest());
    CHECK(BuyCheckout());
    image[BRIEFING_CARD_CHECK + 14] ^= 1;
    Tick();
    CHECK(!shop_failed && !SmrBalance(&balance) && charge.state == CHARGE_IDLE &&
        CheckoutGate() == CHECKOUT_OPEN && !wallet_writes && Amount(REQUISITION) == 5000);
    CHECK(!SmrQuoteLoadout(&mod, &quote));

    SetBriefingSignature(1);
    Tick();
    CHECK(SmrBalance(&balance) && balance == 5000);
    CHECK(SmrQuoteLoadout(&mod, &quote) && quote.total == 2750);
    CHECK(GearCheckout(&total, &pending) && total == 2750 && !pending);
    CHECK(BuyCheckout());
    Tick();
    CHECK(access[0] && access[silo] && saved_wallet == 2250 && Amount(REQUISITION) == 2250 &&
        wallet_writes == 1 && SmrCheckoutComplete());
    SmrFinishCheckout(1);
    image[BRIEFING_CARD_CHECK + 14] ^= 1;
    CHECK(!ReadyInput(moved_button, 1234) && CheckoutGate() == CHECKOUT_IDLE && !SmrBalance(&balance));
    SetBriefingSignature(1);
    Tick();
    CHECK(!ReadyInput(moved_button, 1234) && SmrTakeCheckoutRequest());
    CHECK(SmrConfirmCheckout(&mod, SMR_CHECKOUT_CONTINUE));
    SmrFinishCheckout(1);
    CHECK(ReadyInput(moved_button, 1234) == 1 && CheckoutGate() == CHECKOUT_IDLE && wallet_writes == 1);

    access[0] = access[silo] = 0;
    SmrFinishCheckout(0);
    SetBriefingSignature(0);
    compatibility_mod_present = compatibility_mod_loaded = 0;
    screen_pointer = (uintptr_t)picker_screen;
    memcpy(picker_menu + READY_SCREEN, &screen_pointer, sizeof screen_pointer);
    SetAmount(REQUISITION, 5000);
    Pick(HF_ITEM_AR23_LIBERATOR, 0);
    Tick();
    wallet_writes = 0;
    free(screen);
    puts("PASS briefing compatibility: verified layouts, mod identity, late changes and safe checkout recovery");
}

static void TestLoadoutRefresh(void)
{
    SmrLoadoutQuote quote;
    Pick(HF_ITEM_R36_ERUPTOR, HF_STRATAGEM_MS11_SOLO_SILO);
    Tick();
    CHECK(SmrQuoteLoadout(&mod, &quote) && quote.total == 2750);

    /* The picker reopens before any new game tick or change to the committed PlayerHistory. */
    Put32(picker_menu, 0);
    CHECK(!SmrQuoteLoadout(&mod, &quote));
    SetPickerSelection(NULL);
    Put32(picker_menu, 11);
    CHECK(SmrLoadoutOpen(&mod) && !SmrQuoteLoadout(&mod, &quote) && !quote.count);
    unsigned char current[STRATAGEM_COUNT + sizeof(uint32_t)] = {0};
    Put32(current, HF_ITEM_AR23_LIBERATOR);
    SetPickerSelection(current);
    CHECK(SmrQuoteLoadout(&mod, &quote) && quote.total == 0 && quote.count == 0);
    Put32(current + STRATAGEM_COUNT, 1);
    Put32(current + STRATAGEM_SLOTS, HF_STRATAGEM_EAGLE_500KG_BOMB);
    CHECK(SmrQuoteLoadout(&mod, &quote) && quote.total == 500 && quote.count == 1 &&
        !strcmp(quote.items[0].name, "Eagle 500kg Bomb"));
    const uint64_t other = local.peer + 1;
    memcpy(PickerCard() + READY_PEER, &other, sizeof other);
    CHECK(!SmrQuoteLoadout(&mod, &quote) && !quote.count);
    memcpy(PickerCard() + READY_PEER, &local.peer, sizeof local.peer);

    uintptr_t button = (uintptr_t)PickerCard() + READY_BUTTON;
    CHECK(!ReadyInput(button, 1234) && SmrTakeCheckoutRequest());
    unsigned total;
    int pending;
    CHECK(GearCheckout(&total, &pending) && total == 500 && !pending);
    CHECK(BuyCheckout());
    Tick();
    size_t bomb = PriceIndex("Eagle 500kg Bomb");
    CHECK(SmrCheckoutComplete() && access[bomb] && !access[0] && !access[PriceIndex("MS-11 Solo Silo")] &&
        saved_wallet == 4500 && Amount(REQUISITION) == 4500 && wallet_writes == 1);
    SmrFinishCheckout(0);

    access[bomb] = 0;
    SetAmount(REQUISITION, 5000);
    SetPickerSelection(history + LOADOUT);
    Pick(HF_ITEM_AR23_LIBERATOR, 0);
    Tick();
    wallet_writes = 0;
    puts("PASS loadout refresh: open picker quotes current selections immediately and checkout ignores stale mission history");
}

static void ResetExchange(void)
{
    SmrFinishCheckout(0);
    const unsigned amounts[] = {10000, 100, 100, 50, 100}, caps[] = {50000, 500, 250, 100, 0};
    for (size_t i = 0; i < CURRENCY_COUNT; ++i)
    {
        SetAmount(kCurrencies[i].id, amounts[i]);
        unsigned ignored;
        uintptr_t record = ItemRecord(&api, (uintptr_t)manager, kCurrencies[i].id, &ignored);
        Put32((unsigned char*)record + 0x18, caps[i]);
    }
    Pick(HF_ITEM_AR23_LIBERATOR, 0);
    shop_failed = remove_failed = add_failed = wallet_refused = 0;
    game_state = HF_STATE_SHIP;
    Tick();
    wallet_writes = add_calls = 0;
}

static void TestExchanges(void)
{
    unsigned debit, credit;
    const unsigned points[] = {1, 50, 75, 200, 750};
    CHECK(CURRENCY_COUNT == 5);
    CHECK(SmrExchangeQuote(COMMON_SAMPLES, RARE_SAMPLES, 2, &debit, &credit) && debit == 6 && credit == 4);
    for (size_t from = 0; from < CURRENCY_COUNT; ++from)
        for (size_t to = 0; to < CURRENCY_COUNT; ++to)
        {
            if (from == to) { CHECK(!SmrExchangeQuote(from, to, 1, &debit, &credit)); continue; }
            ResetExchange();
            CHECK(SmrExchangeQuote(from, to, 1, &debit, &credit));
            CHECK((uint64_t)debit * points[from] == (uint64_t)credit * points[to]);
            unsigned before_from = saved_currency[from], before_to = saved_currency[to];
            CHECK(SmrExchange(&mod, from, to, 1));
            CHECK(!SmrExchange(&mod, from, to, 1) && wallet_writes == 0);
            CHECK(!BuyItem(0));
            SmrCurrency item;
            CHECK(SmrCurrencyItem(from, &item) && item.points == points[from] && item.pending);
            Tick();
            CHECK(!exchange.pending && !shop_failed && wallet_writes == 1 && add_calls == 1);
            CHECK(saved_currency[from] == before_from - debit && saved_currency[to] == before_to + credit);
            CHECK(Amount(kCurrencies[from].id) == saved_currency[from] && Amount(kCurrencies[to].id) == saved_currency[to]);
            CHECK(!SmrCheckoutComplete());
            for (size_t i = 0; i < PRICE_COUNT; ++i) CHECK(!access[i]);
        }
    ResetExchange();
    CHECK(SmrExchangeQuote(3, 4, 1, &debit, &credit) && debit == 15 && credit == 4);
    CHECK(!SmrExchangeQuote(0, CURRENCY_COUNT, 1, &debit, &credit));
    CHECK(!SmrExchangeQuote(0, 1, 0, &debit, &credit));
    CHECK(!SmrExchangeQuote(0, 4, UINT_MAX, &debit, &credit));
    CHECK(!SmrExchange(&mod, 0, 4, 0));
    CHECK(!SmrExchange(&mod, 0, 4, 21));
    CHECK(!SmrExchange(&mod, 4, 3, 4)); /* 60 super would exceed 100. */
    CHECK(!SmrExchange(&mod, 4, 0, 54)); /* 40,500 Req would exceed 50,000. */
    CHECK(!SmrExchange(&mod, 4, 1, 27)); /* 405 common would exceed 500. */
    CHECK(!SmrExchange(&mod, 4, 2, 16)); /* 160 rare would exceed 250. */
    SetAmount(kCurrencies[3].id, 55);
    Tick();
    CHECK(SmrExchange(&mod, 4, 3, 3)); /* Exactly at the cap is allowed. */
    Tick();
    CHECK(Amount(kCurrencies[3].id) == 100);
    ResetExchange();
    SetAmount(REQUISITION, 101);
    Tick();
    CHECK(SmrExchange(&mod, 0, 1, 2));
    Tick();
    CHECK(Amount(REQUISITION) == 1 && saved_currency[0] == 1); /* Remainder retained. */
    ResetExchange();
    SetAmount(kCurrencies[4].id, 0);
    Tick();
    CHECK(SmrExchange(&mod, 0, 4, 1));
    Tick();
    CHECK(Amount(kCurrencies[4].id) == 1 && saved_currency[4] == 1);
    ResetExchange();
    SetAmount(kCurrencies[4].id, UINT_MAX);
    Tick();
    CHECK(!SmrExchange(&mod, 0, 4, 1)); /* Uncapped currencies still cannot overflow. */
    ResetExchange();
    CHECK(SmrExchange(&mod, 0, 4, 2));
    game_state = HF_STATE_MISSION;
    Tick();
    CHECK(!exchange.pending && !wallet_writes && !add_calls && Amount(REQUISITION) == 10000);
    CHECK(!SmrExchange(&mod, 0, 4, 1));
    ResetExchange();
    charge.state = CHARGE_QUEUED;
    CHECK(!SmrExchange(&mod, 0, 4, 1));
    charge.state = CHARGE_IDLE;
    CHECK(SmrExchange(&mod, 0, 4, 2));
    SetAmount(REQUISITION, 999);
    Tick();
    CHECK(!exchange.pending && wallet_writes == 1 && !add_calls && saved_wallet == 999);
    ResetExchange();
    CHECK(SmrExchange(&mod, 4, 3, 1));
    SetAmount(kCurrencies[3].id, 100);
    Tick();
    CHECK(!exchange.pending && wallet_writes == 1 && saved_currency[3] == 100 && Amount(kCurrencies[4].id) == 100);
    ResetExchange();
    unsigned ignored;
    uintptr_t capped = ItemRecord(&api, (uintptr_t)manager, kCurrencies[3].id, &ignored);
    CHECK(SmrExchange(&mod, 4, 3, 1));
    Put32((unsigned char*)capped + 0x18, 50);
    Tick();
    CHECK(!exchange.pending && !wallet_writes && Amount(kCurrencies[4].id) == 100);
    ResetExchange();
    uintptr_t record = ItemRecord(&api, (uintptr_t)manager, kCurrencies[4].id, &ignored);
    unreadable_at = record + 0x18;
    Tick();
    CHECK(!SmrExchange(&mod, 0, 4, 1));
    unreadable_at = 0;
    ResetExchange();
    for (int failure = 0; failure < 4; ++failure)
    {
        ResetExchange();
        remove_failed = failure == 0;
        add_failed = failure == 1 ? 1 : (failure == 3 ? 2 : 0);
        wallet_refused = failure == 2;
        CHECK(SmrExchange(&mod, 0, 4, 1));
        Tick();
        CHECK(shop_failed && !inventory_ready && !exchange_ready && !exchange.pending);
        CHECK(add_calls == (failure == 0 ? 0 : 1));
        CHECK(wallet_writes == (failure == 2 ? 1 : 0));
        CHECK(saved_currency[0] == 10000 && saved_currency[4] == 100);
        CHECK(!SmrExchange(&mod, 0, 4, 1));
        CHECK(!BuyItem(0));
    }
    ResetExchange();
    SetAmount(REQUISITION, 5000);
    Tick();
    wallet_writes = 0;
    puts("PASS exchanges: all 20 pairs, exact batches, remainders, caps, ship-only, stale balance/cap checks, shared transaction exclusion and partial failures");
}

static void TestDestroyer(void)
{
    ResetExchange();
    SetAmount(REQUISITION, 5000);
    Tick();
    wallet_writes = 0;
    const uint32_t credit_id = kCurrencies[FORGE_CREDITS].id, common_id = kCurrencies[COMMON_SAMPLES].id;
    const uint32_t rare_id = kCurrencies[RARE_SAMPLES].id, super_id = kCurrencies[SUPER_SAMPLES].id;
    const uint32_t picks[] = {HF_STRATAGEM_ORBITAL_PRECISION_STRIKE, HF_STRATAGEM_ORBITAL_WALKING_BARRAGE,
        HF_STRATAGEM_MS11_SOLO_SILO, HF_STRATAGEM_ORBITAL_PRECISION_STRIKE, HF_STRATAGEM_RESUPPLY,
        HF_STRATAGEM_DROPOFF_HELLBOMB};
    Put32(history + LOADOUT + STRATAGEM_COUNT, sizeof picks / sizeof picks[0]);
    for (size_t i = 0; i < sizeof picks / sizeof picks[0]; ++i)
        Put32(history + LOADOUT + STRATAGEM_SLOTS + i * STRATAGEM_STRIDE, picks[i]);
    CHECK(!SmrSelectUpgrade(&mod, SMR_UPGRADE_ORBITAL, 0));
    OpenCheckout();
    session_role = HF_SESSION_HOST;
    CHECK(SmrDestroyer(&mod).available && SmrSelectUpgrade(&mod, SMR_UPGRADE_ORBITAL, 0));
    CHECK(SmrSelectUpgrade(&mod, SMR_UPGRADE_NONE, 0));
    Tick();
    unsigned total, price[CURRENCY_COUNT];
    const unsigned orbital_price[CURRENCY_COUNT] = {2000, 10, 5, 1, 10};
    int pending;
    CHECK(SmrSelectUpgrade(&mod, SMR_UPGRADE_SUPPORT, 0));
    CHECK(SmrCheckout(&total, price, &pending) == SMR_CHECKOUT_PURCHASE && total == 2500 && price[FORGE_CREDITS] == 13);
    CHECK(SmrSelectUpgrade(&mod, SMR_UPGRADE_NONE, 0) && GearCheckout(&total, &pending) && total == 2500);
    CHECK(SmrSelectUpgrade(&mod, SMR_UPGRADE_ORBITAL, 0));
    CHECK(SmrCheckout(&total, price, &pending) == SMR_CHECKOUT_PURCHASE && total == 2500 && !pending &&
        !memcmp(price, orbital_price, sizeof price));
    CHECK(!SmrDestroyer(&mod).purchased && Amount(REQUISITION) == 5000 && Amount(credit_id) == 100 && !wallet_writes);
    SmrFinishCheckout(0);
    CHECK(GearCheckout(&total, &pending));

    Pick(HF_ITEM_AR23_LIBERATOR, picks[0]);
    Tick();
    OpenCheckout();
    CHECK(SmrSelectUpgrade(&mod, SMR_UPGRADE_ORBITAL, 0));
    CHECK(SmrCheckout(&total, price, &pending) == SMR_CHECKOUT_PURCHASE && !total && price[FORGE_CREDITS] == 10 && !pending);
    CHECK(BuyCheckout() && !SmrExchange(&mod, 0, FORGE_CREDITS, 1));
    CHECK(!SmrSelectUpgrade(&mod, SMR_UPGRADE_EAGLE, 0) && !SmrSelectUpgrade(&mod, SMR_UPGRADE_NONE, 0));
    Tick();
    CHECK(SmrDestroyer(&mod).purchased == SMR_UPGRADE_ORBITAL && SmrCheckoutComplete() && !live_sets);
    CHECK(Amount(credit_id) == 90 && saved_currency[FORGE_CREDITS] == 90);
    CHECK(Amount(common_id) == 90 && Amount(rare_id) == 95 && Amount(super_id) == 49);
    CHECK(saved_currency[COMMON_SAMPLES] == 90 && saved_currency[RARE_SAMPLES] == 95 &&
        saved_currency[SUPER_SAMPLES] == 49 && SmrDestroyer(&mod).balance[SUPER_SAMPLES] == 49);
    CHECK(Amount(REQUISITION) == 3000 && saved_wallet == 3000 && wallet_writes == 1 &&
        SmrDestroyer(&mod).balance[REQUISITION_SLIPS] == 3000);
    SmrFinishCheckout(0);
    Put32(history + LOADOUT + STRATAGEM_COUNT, sizeof picks / sizeof picks[0]);
    for (size_t i = 0; i < sizeof picks / sizeof picks[0]; ++i)
        Put32(history + LOADOUT + STRATAGEM_SLOTS + i * STRATAGEM_STRIDE, picks[i]);

    refused_type = picks[1];
    MissionStart(&mod, NULL, NULL);
    CHECK(!upgraded_count && orbital_cooldown == 100 && barrage_cooldown == 50 && support_cooldown == 80);
    MissionEnd(&mod, NULL, NULL);
    CHECK(upgrade_purchased == SMR_UPGRADE_ORBITAL);
    refused_type = 0;
    live_sets = 0;
    MissionStart(&mod, NULL, NULL);
    CHECK(upgraded_count == 3 && live_sets == 3);
    CHECK(orbital_cooldown == 34 && barrage_cooldown == 17 && support_cooldown == 120);
    CHECK(resupply_cooldown == 160);
    HfPlayerEvent spawn = {0};
    spawn.local = 1;
    PlayerSpawn(&mod, &spawn, NULL);
    CHECK(live_sets == 3 && Amount(credit_id) == 90);
    MissionEnd(&mod, NULL, NULL);
    CHECK(!upgrade_purchased && !upgraded_count);
    CHECK(orbital_cooldown == 100 && barrage_cooldown == 50 && support_cooldown == 80);
    MissionStart(&mod, NULL, NULL);
    CHECK(live_sets == 3);
    MissionEnd(&mod, NULL, NULL);

    Tick();
    OpenCheckout();
    CHECK(SmrSelectUpgrade(&mod, SMR_UPGRADE_SUPPORT, 0));
    SetAmount(REQUISITION, 4499);
    Tick();
    CHECK(SmrCheckout(&total, price, &pending) == SMR_CHECKOUT_BLOCKED && total == 2500 &&
        price[REQUISITION_SLIPS] == 2000 && !pending && !BuyCheckout());
    SetAmount(REQUISITION, 4500);
    Tick();
    CHECK(SmrCheckout(&total, price, &pending) == SMR_CHECKOUT_PURCHASE && price[FORGE_CREDITS] == 13);
    upgrade_tuning[SMR_UPGRADE_SUPPORT].price[REQUISITION_SLIPS] = UINT32_MAX;
    CHECK(SmrCheckout(&total, price, &pending) == SMR_CHECKOUT_BLOCKED && !BuyCheckout());
    upgrade_tuning[SMR_UPGRADE_SUPPORT].price[REQUISITION_SLIPS] = 2000;

    CHECK(BuyCheckout());
    SetAmount(REQUISITION, 4499);
    Tick();
    CHECK(charge.state == CHARGE_IDLE && !SmrCheckoutComplete() && !upgrade_purchased &&
        Amount(REQUISITION) == 4499 && Amount(credit_id) == 90);
    SetAmount(REQUISITION, 4500);
    SetAmount(credit_id, 12);
    Tick();
    CHECK(SmrCheckout(&total, price, &pending) == SMR_CHECKOUT_BLOCKED && price[FORGE_CREDITS] == 13 && !BuyCheckout());
    SetAmount(credit_id, 90);
    SetAmount(super_id, 0);
    Tick();
    CHECK(SmrCheckout(&total, price, &pending) == SMR_CHECKOUT_BLOCKED && price[SUPER_SAMPLES] == 1 && !BuyCheckout());
    SetAmount(super_id, 49);
    Tick();
    unsigned requisition = Amount(REQUISITION);
    CHECK(BuyCheckout());
    SetAmount(rare_id, 4);
    Tick();
    CHECK(charge.state == CHARGE_IDLE && !shop_failed && !upgrade_purchased && !SmrCheckoutComplete() &&
        upgrade_selected == SMR_UPGRADE_SUPPORT);
    CHECK(Amount(REQUISITION) == requisition && Amount(credit_id) == 90 && Amount(common_id) == 90 &&
        Amount(rare_id) == 4 && Amount(super_id) == 49);
    SetAmount(rare_id, 95);
    Tick();
    CHECK(BuyCheckout());
    wallet_writes = 0;
    wallet_refused = 1;
    Tick();
    size_t silo = PriceIndex("MS-11 Solo Silo");
    CHECK(shop_failed && !upgrade_purchased && !access[silo] && !SmrCheckoutComplete());
    CHECK(wallet_writes == 1 && Amount(credit_id) == 77 && saved_currency[FORGE_CREDITS] == 90 &&
        Amount(REQUISITION) == saved_wallet - 4500);
    CHECK(Amount(common_id) == 80 && Amount(rare_id) == 90 && Amount(super_id) == 48 &&
        saved_currency[COMMON_SAMPLES] == 90 && saved_currency[RARE_SAMPLES] == 95 && saved_currency[SUPER_SAMPLES] == 49);
    ResetExchange();
    SetAmount(REQUISITION, 4000);
    Pick(HF_ITEM_AR23_LIBERATOR, picks[2]);
    Tick();
    OpenCheckout();
    CHECK(SmrSelectUpgrade(&mod, SMR_UPGRADE_SUPPORT, 0) && BuyCheckout());
    wallet_writes = 0;
    Tick();
    CHECK(upgrade_purchased == SMR_UPGRADE_SUPPORT && access[silo] && SmrCheckoutComplete() && wallet_writes == 1);
    CHECK(Amount(credit_id) == 87 && saved_currency[FORGE_CREDITS] == 87 &&
        Amount(REQUISITION) == 0 && saved_wallet == 0);
    CHECK(Amount(common_id) == 90 && Amount(rare_id) == 95 && Amount(super_id) == 49 &&
        saved_currency[COMMON_SAMPLES] == 90 && saved_currency[RARE_SAMPLES] == 95 && saved_currency[SUPER_SAMPLES] == 49);
    const HfStateEvent prepare = {{0}, HF_STATE_SHIP, HF_STATE_PREPARE_MISSION};
    UpgradeStateChanged(&mod, &prepare, NULL);
    MissionStart(&mod, NULL, NULL);
    MissionEnd(&mod, NULL, NULL);
    CHECK(!upgrade_purchased);
    SmrFinishCheckout(0);
    ResetExchange();
    session_role = HF_SESSION_SOLO;
    puts("PASS destroyer: free selection, combined Req costs, funds recheck, rollback, and one-mission cooldowns");
}

static void TestUpgradeEffects(void)
{
    const uint32_t picks[] = {HF_STRATAGEM_EAGLE_AIRSTRIKE, HF_STRATAGEM_EAGLE_500KG_BOMB,
        HF_STRATAGEM_AG16_GATLING_SENTRY, HF_STRATAGEM_MS11_SOLO_SILO, HF_STRATAGEM_ORBITAL_PRECISION_STRIKE};
    Put32(history + LOADOUT + STRATAGEM_COUNT, sizeof picks / sizeof picks[0]);
    for (size_t i = 0; i < sizeof picks / sizeof picks[0]; ++i)
        Put32(history + LOADOUT + STRATAGEM_SLOTS + i * STRATAGEM_STRIDE, picks[i]);
    const HfStateEvent prepare = {{0}, HF_STATE_SHIP, HF_STATE_PREPARE_MISSION};
    const HfStateEvent abort = {{0}, HF_STATE_PREPARE_MISSION, HF_STATE_SHIP};

    upgrade_purchased = SMR_UPGRADE_DEFENSIVE;
    refused_type = HF_STRATAGEM_AG16_GATLING_SENTRY;
    refused_field = &kUses;
    UpgradeStateChanged(&mod, &prepare, NULL);
    CHECK(!upgraded_count && sentry_cooldown == 90 && sentry_uses == 4 && eagle_cooldown == 8);
    CHECK(upgrade_purchased == SMR_UPGRADE_DEFENSIVE);
    refused_type = 0;
    refused_field = NULL;
    UpgradeStateChanged(&mod, &prepare, NULL);
    CHECK(sentry_cooldown == 22.5 && sentry_uses == UINT32_MAX);
    UpgradeStateChanged(&mod, &abort, NULL);
    CHECK(!upgraded_count && sentry_cooldown == 90 && sentry_uses == 4 && rearm_cooldown == 120);
    CHECK(upgrade_purchased == SMR_UPGRADE_DEFENSIVE);
    MissionStart(&mod, NULL, NULL);
    MissionEnd(&mod, NULL, NULL);
    CHECK(upgrade_purchased == SMR_UPGRADE_DEFENSIVE && !upgraded_count && sentry_uses == 4);

    for (SmrUpgrade choice = SMR_UPGRADE_ORBITAL; choice <= SMR_UPGRADE_SUPPORT; ++choice)
    {
        live_sets = 0;
        upgrade_purchased = choice;
        UpgradeStateChanged(&mod, &prepare, NULL);
        const int eagle = choice == SMR_UPGRADE_EAGLE;
        const int defensive = choice == SMR_UPGRADE_DEFENSIVE;
        const int support = choice == SMR_UPGRADE_SUPPORT;
        CHECK(rearm_cooldown == (eagle ? 30 : 180));
        CHECK(eagle_cooldown == (eagle ? 20 : 12) && eagle_call_in == (eagle ? 5 : 3));
        CHECK(second_eagle_cooldown == (eagle ? 20 : 15) && second_eagle_call_in == (eagle ? 6 : 4));
        CHECK(sentry_cooldown == (defensive ? 22.5 : 135) && sentry_uses == (defensive ? UINT32_MAX : 4));
        CHECK(support_cooldown == (support ? 40 : 120) && support_uses == (support ? UINT32_MAX : 3));
        CHECK(orbital_cooldown == (choice == SMR_UPGRADE_ORBITAL ? 34 : 150));
        int expected = 6 + (eagle ? 2 : defensive || support);
        MissionStart(&mod, NULL, NULL);
        CHECK(live_sets == expected && upgraded_count == (size_t)expected);
        MissionEnd(&mod, NULL, NULL);
        CHECK(!upgrade_purchased && !upgraded_count && rearm_cooldown == 120 && orbital_cooldown == 100);
        CHECK(eagle_cooldown == 8 && eagle_call_in == 3 && second_eagle_cooldown == 10 && second_eagle_call_in == 4);
        CHECK(sentry_cooldown == 90 && sentry_uses == 4 && support_cooldown == 80 && support_uses == 3);
    }
    upgrade_tuning[SMR_UPGRADE_EAGLE] = (SmrUpgradeTuning){.price = {[FORGE_CREDITS] = 7}, .other_cooldown_percent = -25,
        .cooldown_seconds = 5.5, .call_in_extra_seconds = 0.5, .rearm_seconds = 15};
    upgrade_purchased = SMR_UPGRADE_EAGLE;
    UpgradeStateChanged(&mod, &prepare, NULL);
    CHECK(eagle_cooldown == 5.5 && eagle_call_in == 3.5 && rearm_cooldown == 15 && orbital_cooldown == 75);
    MissionEnd(&mod, NULL, NULL);
    puts("PASS destroyer effects: percentage cooldowns, unlimited uses, shared rearm, failed or aborted prep, and mission cleanup");
}

static unsigned char health_buckets[32], health_descriptor[24], health_record[0x1B8], health_ext[0x1C];
static void* health_descriptors[1];
static int heal_calls, refuse_heal, refused_limb = -1;
static int limb_heal_calls[HF_LIMB_RIGHT_LEG + 1];
static float last_heal_amount;
static int Heal(HfMod* unused, float amount)
{
    if (refuse_heal) return 0;
    heal_calls++;
    last_heal_amount = amount;
    int32_t health, max;
    memcpy(&health, health_record + 0x14, sizeof health);
    memcpy(&max, health_ext + 0x14, sizeof max);
    Put32(health_record + 0x14, (uint32_t)fminf((float)max, health + amount));
    return HF_ACT_DONE;
}
static int HealLimb(HfMod* unused, uint32_t limb)
{
    CHECK(limb <= HF_LIMB_RIGHT_LEG && *(int32_t*)(health_record + 0x14) == 500);
    ++limb_heal_calls[limb];
    if ((int)limb == refused_limb) return 0;
    uint32_t injuries;
    memcpy(&injuries, health_record + 0x20, sizeof injuries);
    Put32(health_record + 0x20, injuries & ~(3u << (2 * limb)));
    return HF_ACT_DONE;
}
static const HelldiverItem* HelldiverItemFor(uint32_t id, uint8_t slot)
{
    for (size_t i = 0; i < sizeof kHelldiverItems / sizeof kHelldiverItems[0]; ++i)
        if (kHelldiverItems[i].id == id && kHelldiverItems[i].slot == slot) return &kHelldiverItems[i];
    return NULL;
}

static double ItemCount(uint32_t id, uint8_t slot, int f)
{
    const HelldiverItem* item = HelldiverItemFor(id, slot);
    CHECK(item && f < item->count);
    return item->delta ? HelldiverStatNow(item, f) :
        HelldiverNow(item->resource, HelldiverComponentField(&item->fields[f]));
}
static int Near(double a, double b) { return a > b - 1e-6 && a < b + 1e-6; }
static uint32_t Weapon(int slot) { return *(uint32_t*)(history + LOADOUT + slot * WEAPON_STRIDE); }
static ULONGLONG stim_clock_now;
static ULONGLONG WINAPI StimClock(void) { return stim_clock_now; }

static void TestHelldiverAmmo(void)
{
    size_t before = helldiver_value_count;
    unsigned char loadout[3 * WEAPON_STRIDE] = {0};
    Put32(loadout, HF_ITEM_SG8_PUNISHER);
    Put32(loadout + WEAPON_STRIDE, HF_ITEM_LAS58);
    helldiver_purchased[SMR_TIER_PLUS] = SMR_PERK_PRIMARY_TRADEOFF;
    ApplyHelldiver(&mod, (uintptr_t)loadout);
    CHECK(helldiver_applied && helldiver_edit_count == 4);
    CHECK(HelldiverNow(HF_ENTITY_SG8_PUNISHER, &kStartingRounds) == 36 &&
        HelldiverNow(HF_ENTITY_SG8_PUNISHER, &kSpareRounds) == 43 &&
        HelldiverNow(HF_ENTITY_LAS58, &kStartingHeatsinks) == 6 &&
        HelldiverNow(HF_ENTITY_LAS58, &kSpareHeatsinks) == 9);
    CHECK(FinishHelldiver(&mod) && HelldiverNow(HF_ENTITY_SG8_PUNISHER, &kStartingRounds) == 72 &&
        HelldiverNow(HF_ENTITY_SG8_PUNISHER, &kSpareRounds) == 86);

    helldiver_purchased[SMR_TIER_PLUS] = SMR_PERK_SECONDARY_TRADEOFF;
    ApplyHelldiver(&mod, (uintptr_t)loadout);
    CHECK(helldiver_applied && helldiver_edit_count == 4);
    CHECK(HelldiverNow(HF_ENTITY_LAS58, &kStartingHeatsinks) == 2 &&
        HelldiverNow(HF_ENTITY_LAS58, &kSpareHeatsinks) == 3 &&
        HelldiverNow(HF_ENTITY_SG8_PUNISHER, &kStartingRounds) == 108 &&
        HelldiverNow(HF_ENTITY_SG8_PUNISHER, &kSpareRounds) == 129);
    CHECK(FinishHelldiver(&mod) && HelldiverNow(HF_ENTITY_LAS58, &kStartingHeatsinks) == 4 &&
        HelldiverNow(HF_ENTITY_LAS58, &kSpareHeatsinks) == 6);

    Put32(loadout, HF_ITEM_LAS5_SCYTHE);
    Put32(loadout + WEAPON_STRIDE, 0);
    const SmrHelldiverPerk tradeoffs[] = {SMR_PERK_PRIMARY_TRADEOFF, SMR_PERK_SECONDARY_TRADEOFF};
    const double heatsinks[] = {3, 9};
    for (size_t perk = 0; perk < sizeof tradeoffs / sizeof tradeoffs[0]; ++perk)
    {
        helldiver_purchased[SMR_TIER_PLUS] = tradeoffs[perk];
        ApplyHelldiver(&mod, (uintptr_t)loadout);
        CHECK(helldiver_applied && helldiver_edit_count == 6);
        for (size_t i = 0; i < helldiver_edit_count; ++i)
        {
            const HelldiverEdit* edit = &helldiver_edits[i];
            CHECK(edit->stat && (!strcmp(edit->key.component, "266:84") || !strcmp(edit->key.component, "266:92")));
            CHECK(HelldiverFixtureValue(1, edit->key.resource, NULL, edit->key.record, edit->key.offset)->now == heatsinks[perk]);
        }
        CHECK(FinishHelldiver(&mod));
    }
    for (size_t i = before; i < helldiver_value_count; ++i)
        CHECK(helldiver_values[i].now == HelldiverBase(&helldiver_values[i]));
    helldiver_value_count = before;
    helldiver_purchased[SMR_TIER_PLUS] = SMR_PERK_NONE;
}

static void TestHelldiver(void)
{
    auto_stim_clock = StimClock;
    stim_clock_now = 10000;
    const uint32_t avatar = 77;
    uintptr_t buckets = (uintptr_t)health_buckets, records = (uintptr_t)health_record, ext = (uintptr_t)health_ext;
    void* descriptors = health_descriptors;
    memset(health_buckets, 0xFF, sizeof health_buckets);
    Put32(health_buckets + (avatar % 4) * 8, avatar);
    Put32(health_buckets + (avatar % 4) * 8 + 4, 0);
    memcpy(health_manager + 0x1030, &buckets, sizeof buckets);
    Put32(health_manager + 0x1038, 4);
    Put32(health_manager + 0x103C, 0xFFFFFFFFu);
    Put32(health_manager + 0x1040, 1);
    Put32(health_manager + 0x1020, 1);
    health_descriptors[0] = health_descriptor;
    Put32(health_descriptor + 8, avatar);
    memcpy(health_manager + 0x1048, &descriptors, sizeof descriptors);
    memcpy(health_manager + 0x1058, &records, sizeof records);
    memcpy(health_manager + 0x1060, &ext, sizeof ext);
    Put32(health_ext + 0x14, 500);
    Put32(health_record + 0x14, 500);
    CHECK(HelldiverItemFor(HF_ITEM_AR23_LIBERATOR, 0) && HelldiverItemFor(HF_ITEM_P2_PEACEMAKER, 1) &&
        HelldiverItemFor(HF_ITEM_G12_HIGH_EXPLOSIVE, 2));

    ResetExchange();
    const uint32_t common_id = kCurrencies[COMMON_SAMPLES].id, rare_id = kCurrencies[RARE_SAMPLES].id,
        super_id = kCurrencies[SUPER_SAMPLES].id, credit_id = kCurrencies[FORGE_CREDITS].id;
    SetAmount(REQUISITION, 5000);
    SetAmount(common_id, 100);
    SetAmount(rare_id, 100);
    SetAmount(super_id, 50);
    Pick(HF_ITEM_AR23_LIBERATOR, 0);
    Tick();
    unsigned credits = Amount(credit_id), total, price[CURRENCY_COUNT];
    int pending;
    CHECK(!SmrSelectHelldiver(&mod, SMR_TIER_PLUS, SMR_PERK_PRIMARY_TRADEOFF));
    OpenCheckout();
    session_role = HF_SESSION_HOST;
    CHECK(SmrHelldiver(&mod).available[SMR_TIER_PLUS] &&
        SmrSelectHelldiver(&mod, SMR_TIER_PLUS, SMR_PERK_PRIMARY_TRADEOFF));
    CHECK(!SmrSelectHelldiver(&mod, SMR_TIER_PLUS, SMR_PERK_ARMORED));
    CHECK(SmrHelldiver(&mod).available[SMR_TIER_SUPER]);
    CHECK(SmrSelectHelldiver(&mod, SMR_TIER_PLUS, SMR_PERK_GRENADE_KIT) &&
        SmrSelectHelldiver(&mod, SMR_TIER_ELITE, SMR_PERK_ARMORED) &&
        SmrSelectHelldiver(&mod, SMR_TIER_SUPER, SMR_PERK_AUTO_STIM));
    CHECK(SmrSelectHelldiver(&mod, SMR_TIER_PLUS, SMR_PERK_PRIMARY_TRADEOFF));
    SmrHelldiverStatus status = SmrHelldiver(&mod);
    CHECK(status.selected[SMR_TIER_PLUS] == SMR_PERK_PRIMARY_TRADEOFF && status.selected[SMR_TIER_ELITE] == SMR_PERK_ARMORED &&
        status.selected[SMR_TIER_SUPER] == SMR_PERK_AUTO_STIM);
    CHECK(SmrCheckout(&total, price, &pending) == SMR_CHECKOUT_PURCHASE && !total && !pending &&
        price[COMMON_SAMPLES] == 50 && price[RARE_SAMPLES] == 25 && price[SUPER_SAMPLES] == 5 &&
        !price[REQUISITION_SLIPS] && !price[FORGE_CREDITS]);
    CHECK(SmrSelectUpgrade(&mod, SMR_UPGRADE_ORBITAL, 0));
    CHECK(SmrCheckout(&total, price, &pending) == SMR_CHECKOUT_PURCHASE && price[REQUISITION_SLIPS] == 2000 &&
        price[COMMON_SAMPLES] == 60 && price[RARE_SAMPLES] == 30 && price[SUPER_SAMPLES] == 6 && price[FORGE_CREDITS] == 10);
    CHECK(SmrSelectUpgrade(&mod, SMR_UPGRADE_NONE, 0));
    SetAmount(super_id, 4);
    Tick();
    CHECK(SmrCheckout(&total, price, &pending) == SMR_CHECKOUT_BLOCKED && !BuyCheckout());
    SetAmount(super_id, 50);
    Tick();
    CHECK(BuyCheckout());
    Tick();
    status = SmrHelldiver(&mod);
    CHECK(SmrCheckoutComplete() && status.purchased[SMR_TIER_PLUS] == SMR_PERK_PRIMARY_TRADEOFF &&
        status.purchased[SMR_TIER_ELITE] == SMR_PERK_ARMORED && status.purchased[SMR_TIER_SUPER] == SMR_PERK_AUTO_STIM &&
        !status.selected[SMR_TIER_PLUS] && !status.selected[SMR_TIER_ELITE] && !status.selected[SMR_TIER_SUPER]);
    CHECK(Amount(common_id) == 50 && Amount(rare_id) == 75 && Amount(super_id) == 45 && Amount(credit_id) == credits &&
        Amount(REQUISITION) == 5000);
    CHECK(saved_currency[COMMON_SAMPLES] == 50 && saved_currency[RARE_SAMPLES] == 75 && saved_currency[SUPER_SAMPLES] == 45);
    SmrFinishCheckout(0);
    OpenCheckout();
    status = SmrHelldiver(&mod);
    CHECK(!status.available[SMR_TIER_PLUS] && !SmrSelectHelldiver(&mod, SMR_TIER_PLUS, SMR_PERK_GRENADE_KIT));
    SmrFinishCheckout(0);

    const HfStateEvent prepare = {{0}, HF_STATE_SHIP, HF_STATE_PREPARE_MISSION};
    const HfStateEvent abort = {{0}, HF_STATE_PREPARE_MISSION, HF_STATE_SHIP};
    helldiver_stat_sets_before_refusal = 1;
    UpgradeStateChanged(&mod, &prepare, NULL);
    CHECK(!helldiver_applied && !helldiver_edit_count && Weapon(0) == HF_ITEM_AR23_LIBERATOR &&
        Weapon(1) == HF_ITEM_P2_PEACEMAKER && ItemCount(HF_ITEM_AR23_LIBERATOR, 0, 0) == 6 &&
        ItemCount(HF_ITEM_P2_PEACEMAKER, 1, 0) == 6);
    helldiver_stat_sets_before_refusal = -1;
    UpgradeStateChanged(&mod, &abort, NULL);
    CHECK(helldiver_purchased[SMR_TIER_SUPER] == SMR_PERK_AUTO_STIM);

    UpgradeStateChanged(&mod, &prepare, NULL);
    CHECK(helldiver_applied && Weapon(0) == HF_ITEM_AR23_LIBERATOR && Weapon(1) == HF_ITEM_P2_PEACEMAKER);
    CHECK(ItemCount(HF_ITEM_P2_PEACEMAKER, 1, 0) == 8 && ItemCount(HF_ITEM_P2_PEACEMAKER, 1, 1) == 8 &&
        ItemCount(HF_ITEM_AR23_LIBERATOR, 0, 0) == 3 && ItemCount(HF_ITEM_AR23_LIBERATOR, 0, 1) == 3);
    CHECK(Near(HelldiverNow(HELLDIVER_RESOURCE, &kSprint), 10));
    UpgradeStateChanged(&mod, &abort, NULL);
    CHECK(!helldiver_applied && Weapon(0) == HF_ITEM_AR23_LIBERATOR && Weapon(1) == HF_ITEM_P2_PEACEMAKER &&
        ItemCount(HF_ITEM_AR23_LIBERATOR, 0, 0) == 6 && ItemCount(HF_ITEM_P2_PEACEMAKER, 1, 0) == 6);

    UpgradeStateChanged(&mod, &prepare, NULL);
    MissionStart(&mod, NULL, NULL);
    CHECK(helldiver_applied && !waiting_for_spawn && Weapon(0) == HF_ITEM_AR23_LIBERATOR &&
        Weapon(1) == HF_ITEM_P2_PEACEMAKER);
    CHECK(!SmrGetAutoStimView().visible);
    game_state = HF_STATE_MISSION;
    HfWeaponEvent weapon = {0};
    weapon.avatar = avatar;
    HelldiverWeapon(&mod, &weapon, NULL);
    HfDamagePreEvent hit = {0};
    hit.damage.target = avatar;
    hit.damage.amount = 100;
    HelldiverDamagePre(&mod, &hit, NULL);
    CHECK(Near(hit.damage.amount, 89) && !hit.cancel);
    hit.damage.amount = -1;
    HelldiverDamagePre(&mod, &hit, NULL);
    CHECK(hit.damage.amount == -1);
    hit.damage.target = avatar + 1;
    hit.damage.amount = 100;
    HelldiverDamagePre(&mod, &hit, NULL);
    CHECK(hit.damage.amount == 100);
    Put32(health_record + 0x14, 120);
    HelldiverTick(&mod, 0.1f);
    CHECK(!heal_calls);
    Put32(health_record + 0x14, 90);
    uint32_t all_injured = 0;
    for (uint32_t limb = HF_LIMB_HEAD; limb <= HF_LIMB_RIGHT_LEG; ++limb)
        all_injured |= 2u << (2 * limb);
    Put32(health_record + 0x20, all_injured);
    refuse_heal = 1;
    HelldiverTick(&mod, 0.1f);
    CHECK(!heal_calls && !SmrGetAutoStimView().visible && *(uint32_t*)(health_record + 0x20) == all_injured);
    for (uint32_t limb = HF_LIMB_HEAD; limb <= HF_LIMB_RIGHT_LEG; ++limb) CHECK(!limb_heal_calls[limb]);
    refuse_heal = 0;
    HelldiverTick(&mod, 0.1f);
    CHECK(heal_calls == 1 && *(int32_t*)(health_record + 0x14) == 500);
    CHECK(!*(uint32_t*)(health_record + 0x20));
    for (uint32_t limb = HF_LIMB_HEAD; limb <= HF_LIMB_RIGHT_LEG; ++limb) CHECK(limb_heal_calls[limb] == 1);
    SmrAutoStimView stim = SmrGetAutoStimView();
    CHECK(stim.visible && stim.cooldown_progress == 0 && stim.ready_progress == 0);
    Put32(health_record + 0x14, 90);
    HelldiverTick(&mod, 40);
    CHECK(heal_calls == 1);
    stim = SmrGetAutoStimView();
    CHECK(stim.visible && stim.cooldown_progress == 0 && stim.ready_progress == 0);
    stim_clock_now += 10000;
    stim = SmrGetAutoStimView();
    CHECK(stim.visible && Near(stim.cooldown_progress, 1.0 / 3.0) && stim.ready_progress == 0);
    stim_clock_now += 19999;
    HelldiverTick(&mod, 40);
    CHECK(heal_calls == 1);
    stim = SmrGetAutoStimView();
    CHECK(stim.visible && stim.cooldown_progress < 1 && stim.cooldown_progress > 0.99);
    Put32(health_record + 0x19C, 1);
    stim_clock_now += 1;
    HelldiverTick(&mod, 0.1f);
    stim = SmrGetAutoStimView();
    CHECK(stim.visible && stim.cooldown_progress == 1 && stim.ready_progress == 0);
    stim_clock_now += 500;
    stim = SmrGetAutoStimView();
    CHECK(stim.visible && stim.ready_progress > 0.49 && stim.ready_progress < 0.51);
    stim_clock_now += 500;
    CHECK(!SmrGetAutoStimView().visible);
    Put32(health_record + 0x19C, 0);
    Put32(health_record + 0x20, all_injured);
    refused_limb = HF_LIMB_LEFT_ARM;
    HelldiverTick(&mod, 0.1f);
    CHECK(heal_calls == 2);
    CHECK(*(uint32_t*)(health_record + 0x20) == (2u << (2 * HF_LIMB_LEFT_ARM)) && stim_limb_refused_logs == 1);
    for (uint32_t limb = HF_LIMB_HEAD; limb <= HF_LIMB_RIGHT_LEG; ++limb) CHECK(limb_heal_calls[limb] == 2);
    refused_limb = -1;
    stim = SmrGetAutoStimView();
    CHECK(stim.visible && stim.cooldown_progress == 0 && stim.ready_progress == 0);
    MissionEnd(&mod, NULL, NULL);
    CHECK(!SmrGetAutoStimView().visible);
    CHECK(!helldiver_applied && !helldiver_purchased[SMR_TIER_PLUS] && !helldiver_purchased[SMR_TIER_ELITE] &&
        !helldiver_purchased[SMR_TIER_SUPER] && Weapon(0) == HF_ITEM_AR23_LIBERATOR &&
        Weapon(1) == HF_ITEM_P2_PEACEMAKER && ItemCount(HF_ITEM_AR23_LIBERATOR, 0, 0) == 6 &&
        ItemCount(HF_ITEM_P2_PEACEMAKER, 1, 0) == 6);
    hit.damage.target = avatar;
    HelldiverDamagePre(&mod, &hit, NULL);
    CHECK(hit.damage.amount == 100);

    game_state = HF_STATE_SHIP;
    helldiver_purchased[SMR_TIER_PLUS] = SMR_PERK_SECONDARY_TRADEOFF;
    MissionStart(&mod, NULL, NULL);
    CHECK(helldiver_applied && Weapon(0) == HF_ITEM_AR23_LIBERATOR && Weapon(1) == HF_ITEM_P2_PEACEMAKER);
    CHECK(ItemCount(HF_ITEM_AR23_LIBERATOR, 0, 0) == 9 && ItemCount(HF_ITEM_AR23_LIBERATOR, 0, 1) == 9 &&
        ItemCount(HF_ITEM_P2_PEACEMAKER, 1, 0) == 3 && ItemCount(HF_ITEM_P2_PEACEMAKER, 1, 1) == 3);
    MissionEnd(&mod, NULL, NULL);
    CHECK(!helldiver_purchased[SMR_TIER_PLUS] && ItemCount(HF_ITEM_AR23_LIBERATOR, 0, 0) == 6 &&
        ItemCount(HF_ITEM_P2_PEACEMAKER, 1, 0) == 6);

    helldiver_purchased[SMR_TIER_PLUS] = SMR_PERK_GRENADE_KIT;
    helldiver_purchased[SMR_TIER_ELITE] = SMR_PERK_ARMORED;
    UpgradeStateChanged(&mod, &prepare, NULL);
    CHECK(helldiver_applied && ItemCount(HF_ITEM_AR23_LIBERATOR, 0, 0) == 7 &&
        ItemCount(HF_ITEM_P2_PEACEMAKER, 1, 0) == 7);
    MissionStart(&mod, NULL, NULL);
    game_state = HF_STATE_MISSION;
    HelldiverWeapon(&mod, &weapon, NULL);
    hit.damage.amount = 100;
    HelldiverDamagePre(&mod, &hit, NULL);
    CHECK(hit.damage.amount == 89);
    MissionEnd(&mod, NULL, NULL);
    game_state = HF_STATE_SHIP;
    CHECK(!helldiver_applied && !helldiver_purchased[SMR_TIER_PLUS] &&
        ItemCount(HF_ITEM_AR23_LIBERATOR, 0, 0) == 6 && ItemCount(HF_ITEM_P2_PEACEMAKER, 1, 0) == 6);

    helldiver_purchased[SMR_TIER_PLUS] = SMR_PERK_GRENADE_KIT;
    helldiver_purchased[SMR_TIER_ELITE] = SMR_PERK_SPRINTER;
    helldiver_purchased[SMR_TIER_SUPER] = SMR_PERK_FIELD_MEDIC;
    UpgradeStateChanged(&mod, &prepare, NULL);
    CHECK(helldiver_applied && Weapon(0) == HF_ITEM_AR23_LIBERATOR && Weapon(1) == HF_ITEM_P2_PEACEMAKER);
    CHECK(ItemCount(HF_ITEM_AR23_LIBERATOR, 0, 0) == 8 && ItemCount(HF_ITEM_AR23_LIBERATOR, 0, 1) == 8 &&
        ItemCount(HF_ITEM_P2_PEACEMAKER, 1, 0) == 8 && ItemCount(HF_ITEM_P2_PEACEMAKER, 1, 1) == 8 &&
        ItemCount(HF_ITEM_G12_HIGH_EXPLOSIVE, 2, 0) == 2 &&
        ItemCount(HF_ITEM_G12_HIGH_EXPLOSIVE, 2, 1) == 2 && ItemCount(HF_ITEM_G12_HIGH_EXPLOSIVE, 2, 2) == 2);
    CHECK(Near(HelldiverNow(HELLDIVER_RESOURCE, &kSprint), 9.9) &&
        Near(HelldiverNow(HELLDIVER_RESOURCE, &kStamina), 7.5) && Near(HelldiverNow(HELLDIVER_RESOURCE, &kMovement[0]), 9));
    MissionStart(&mod, NULL, NULL);
    game_state = HF_STATE_MISSION;
    HelldiverWeapon(&mod, &weapon, NULL);
    hit.damage.target = avatar;
    hit.damage.amount = 100;
    HelldiverDamagePre(&mod, &hit, NULL);
    CHECK(hit.damage.amount == 123);
    Put32(health_record + 0x14, 490);
    const uint32_t injured_word = 2u << (2 * HF_LIMB_LEFT_LEG);
    Put32(health_record + 0x20, injured_word);
    HelldiverTick(&mod, 0.75f);
    CHECK(heal_calls == 2 && *(int32_t*)(health_record + 0x14) == 490);
    HelldiverTick(&mod, 0.25f);
    CHECK(heal_calls == 3 && last_heal_amount == 1 && *(int32_t*)(health_record + 0x14) == 491);
    CHECK(*(uint32_t*)(health_record + 0x20) == injured_word);
    for (uint32_t limb = HF_LIMB_HEAD; limb <= HF_LIMB_RIGHT_LEG; ++limb) CHECK(limb_heal_calls[limb] == 2);
    HelldiverTick(&mod, 1.5f);
    CHECK(heal_calls == 4 && last_heal_amount == 1 && *(int32_t*)(health_record + 0x14) == 492);
    HelldiverTick(&mod, 0.5f);
    CHECK(heal_calls == 5 && last_heal_amount == 1 && *(int32_t*)(health_record + 0x14) == 493);
    HelldiverTick(&mod, 2);
    CHECK(heal_calls == 6 && last_heal_amount == 2 && *(int32_t*)(health_record + 0x14) == 495);
    Put32(health_record + 0x14, 499);
    HelldiverTick(&mod, 2);
    CHECK(heal_calls == 7 && *(int32_t*)(health_record + 0x14) == 500);
    HelldiverTick(&mod, 10);
    CHECK(heal_calls == 7);
    Put32(health_record + 0x14, 490);
    HelldiverTick(&mod, 0.75f);
    CHECK(heal_calls == 7);
    Put32(health_record + 0x19C, 1);
    HelldiverTick(&mod, 1);
    CHECK(heal_calls == 7);
    Put32(health_record + 0x19C, 2);
    HelldiverTick(&mod, 1);
    CHECK(heal_calls == 7);
    Put32(health_record + 0x19C, 0);
    HelldiverTick(&mod, 0.75f);
    CHECK(heal_calls == 7);
    HelldiverTick(&mod, 0.25f);
    CHECK(heal_calls == 8 && last_heal_amount == 1 && *(int32_t*)(health_record + 0x14) == 491);
    MissionEnd(&mod, NULL, NULL);
    HelldiverTick(&mod, 2);
    CHECK(heal_calls == 8);
    game_state = HF_STATE_SHIP;
    CHECK(!helldiver_purchased[SMR_TIER_SUPER] && ItemCount(HF_ITEM_G12_HIGH_EXPLOSIVE, 2, 0) == 4 &&
        Near(HelldiverNow(HELLDIVER_RESOURCE, &kSprint), 10) && Near(HelldiverNow(HELLDIVER_RESOURCE, &kMovement[0]), 10));
    hit.damage.amount = 100;
    HelldiverDamagePre(&mod, &hit, NULL);
    CHECK(Near(hit.damage.amount, 100));

    /* A configured heal rate pays out fractional HP over successive ticks. */
    helldiver_tuning[SMR_PERK_FIELD_MEDIC].heal_per_second = 2.5;
    helldiver_purchased[SMR_TIER_SUPER] = SMR_PERK_FIELD_MEDIC;
    UpgradeStateChanged(&mod, &prepare, NULL);
    MissionStart(&mod, NULL, NULL);
    game_state = HF_STATE_MISSION;
    HelldiverWeapon(&mod, &weapon, NULL);
    Put32(health_record + 0x14, 490);
    HelldiverTick(&mod, 1);
    CHECK(heal_calls == 9 && last_heal_amount == 2 && *(int32_t*)(health_record + 0x14) == 492);
    HelldiverTick(&mod, 0.2f);
    CHECK(heal_calls == 10 && last_heal_amount == 1 && *(int32_t*)(health_record + 0x14) == 493);
    MissionEnd(&mod, NULL, NULL);
    game_state = HF_STATE_SHIP;
    helldiver_tuning[SMR_PERK_FIELD_MEDIC].heal_per_second = 1;
    helldiver_purchased[SMR_TIER_SUPER] = SMR_PERK_HELLNAUT;
    UpgradeStateChanged(&mod, &prepare, NULL);
    CHECK(helldiver_applied && Near(HelldiverNow(HELLDIVER_RESOURCE, &kArmorLevel), 2));
    UpgradeStateChanged(&mod, &abort, NULL);
    CHECK(!helldiver_applied && Near(HelldiverNow(HELLDIVER_RESOURCE, &kArmorLevel), 10));

    for (int scenario = 0; scenario < 3; ++scenario)
    {
        const ULONGLONG cooldown_ms = scenario == 0 ? 30000 : scenario == 1 ? 250 : 0;
        helldiver_tuning[SMR_PERK_AUTO_STIM].cooldown_seconds = (double)cooldown_ms / 1000;
        helldiver_purchased[SMR_TIER_SUPER] = SMR_PERK_AUTO_STIM;
        UpgradeStateChanged(&mod, &prepare, NULL);
        MissionStart(&mod, NULL, NULL);
        game_state = HF_STATE_MISSION;
        HelldiverWeapon(&mod, &weapon, NULL);
        stim_clock_now = 0;
        Put32(health_record + 0x14, 90);
        int before = heal_calls;
        if (scenario == 0) api.heal_limb = NULL;
        HelldiverTick(&mod, 0.1f);
        CHECK(heal_calls == before + 1);
        if (scenario == 0)
        {
            CHECK(stim_limb_unavailable_logs == 1);
            api.heal_limb = HealLimb;
        }
        Put32(health_record + 0x14, 90);
        if (cooldown_ms)
        {
            stim_clock_now = cooldown_ms - 1;
            HelldiverTick(&mod, 40);
            stim = SmrGetAutoStimView();
            CHECK(heal_calls == before + 1 && stim.visible && stim.cooldown_progress < 1);
            stim_clock_now = cooldown_ms;
        }
        stim = SmrGetAutoStimView();
        CHECK(stim.visible && stim.cooldown_progress == 1 && stim.ready_progress == 0);
        HelldiverTick(&mod, 0.1f);
        CHECK(heal_calls == before + 2);
        MissionEnd(&mod, NULL, NULL);
        CHECK(!SmrGetAutoStimView().visible);
        game_state = HF_STATE_SHIP;
    }
    helldiver_tuning[SMR_PERK_AUTO_STIM].cooldown_seconds = 30;
    helldiver_purchased[SMR_TIER_SUPER] = SMR_PERK_NONE;
    ResetExchange();
    session_role = HF_SESSION_SOLO;
    auto_stim_clock = GetTickCount64;
    puts("PASS helldiver: one stacked perk per tier, combined sample prices, mission apply, ammo trade-offs, "
        "damage scaling, auto-stim, field medic and one-mission use");
}

static int bolt_package_state;
static int LoadBoltPackage(HfMod* unused, uint64_t package)
{
    CHECK(package == UINT64_C(0x9514615D563612F1));
    return bolt_package_state;
}

static void TestSluggerUpgrades(void)
{
    ResetExchange();
    Pick(HF_ITEM_SG8S_SLUGGER, 0);
    access[PriceIndex("SG-8S Slugger")] = 1;
    Tick();
    OpenCheckout();
    const SmrEquipmentGroup* slugger = SmrEquipment().tiers[0].group;
    CHECK(slugger && slugger->item == HF_ITEM_SG8S_SLUGGER && slugger->count == 3);
    const uint32_t samples = kCurrencies[SUPER_SAMPLES].id;
    const unsigned balance = Amount(samples);
    api.load_package = LoadBoltPackage;
    CHECK(SmrSelectEquipment(&mod, slugger, 1) && BuyCheckout());
    Tick();
    CHECK(!CheckoutPending() && Amount(samples) == balance && !wallet_writes);
    bolt_package_state = HF_PACKAGE_LOADING;
    CHECK(BuyCheckout());
    Tick();
    CHECK(CheckoutPending() && !SmrCheckoutComplete() && Amount(samples) == balance && !wallet_writes);
    bolt_package_state = HF_PACKAGE_RESIDENT;
    Tick();
    CHECK(SmrCheckoutComplete() && Amount(samples) == balance - 5 && wallet_writes == 1);
    api.load_package = NULL;

    const HfStateEvent prepare = {.from = HF_STATE_SHIP, .to = HF_STATE_PREPARE_MISSION};
    const HfStateEvent abort = {.from = HF_STATE_PREPARE_MISSION, .to = HF_STATE_SHIP};
    HelldiverValue* projectile = EquipmentValue(HF_ENTITY_SG8S_SLUGGER, offsetof(HfWeaponRounds, primary_projectile));
    HelldiverValue* alternate = EquipmentValue(HF_ENTITY_SG8S_SLUGGER, offsetof(HfWeaponRounds, alternate_projectile));
    HelldiverValue* fire_rate = EquipmentValue(HF_ENTITY_SG8S_SLUGGER, offsetof(HfProjectileWeapon, fire_rate[1]));
    HelldiverValue* feed = EquipmentValue(HF_ENTITY_SG8S_SLUGGER, offsetof(HfWeaponRounds, feed_capacity_1));
    HelldiverValue* second_feed = EquipmentValue(HF_ENTITY_SG8S_SLUGGER, offsetof(HfWeaponRounds, feed_capacity_2));
    HelldiverValue* start = EquipmentValue(HF_ENTITY_SG8S_SLUGGER, offsetof(HfWeaponRounds, starting_rounds));
    HelldiverValue* spare = EquipmentValue(HF_ENTITY_SG8S_SLUGGER, offsetof(HfWeaponRounds, spare_rounds));
    game_state = HF_STATE_PREPARE_MISSION;
    refused_field = &kSluggerBolt[1].field;
    UpgradeStateChanged(&mod, &prepare, NULL);
    CHECK(projectile->now == 240 && alternate->now == 240);
    refused_field = NULL;
    UpgradeStateChanged(&mod, &prepare, NULL);
    CHECK(projectile->now == HF_PROJECTILE_P40K_BOLT_PISTOL && alternate->now == projectile->now &&
        Near(fire_rate->now, 68) && feed->now == 8 && second_feed->now == 8 && start->now == 21 && spare->now == 40);
    UpgradeStateChanged(&mod, &abort, NULL);
    CHECK(projectile->now == 240 && alternate->now == 240 && fire_rate->now == 80 && start->now == 32 && spare->now == 60);
    CHECK(SmrEquipment().tiers[0].purchased == 1);

    helldiver_purchased[SMR_TIER_PLUS] = SMR_PERK_SECONDARY_TRADEOFF;
    refused_field = &kSluggerBolt[4].field;
    UpgradeStateChanged(&mod, &prepare, NULL);
    CHECK(projectile->now == 240 && alternate->now == 240 && fire_rate->now == 80 && start->now == 48 && spare->now == 90);
    refused_field = NULL;
    UpgradeStateChanged(&mod, &prepare, NULL);
    game_state = HF_STATE_MISSION;
    MissionStart(&mod, NULL, NULL);
    CHECK(projectile->now == HF_PROJECTILE_P40K_BOLT_PISTOL && alternate->now == projectile->now &&
        Near(fire_rate->now, 68) && feed->now == 8 && second_feed->now == 8 && start->now == 32 && spare->now == 60);
    MissionEnd(&mod, NULL, NULL);
    CHECK(!SmrEquipment().tiers[0].purchased &&
        projectile->now == 240 && alternate->now == 240 && fire_rate->now == 80 &&
        feed->now == 8 && second_feed->now == 8 && start->now == 32 && spare->now == 60);

    const uint32_t ap = offsetof(HfDamageInfo, armor_penetration);
    HelldiverValue* durable = EquipmentValue(HF_DAMAGE_SG8S_SLUGGER, offsetof(HfDamageInfo, durable_damage));
    for (unsigned choice = 2; choice <= 3; ++choice)
    {
        ResetExchange();
        Pick(HF_ITEM_SG8S_SLUGGER, 0);
        access[PriceIndex("SG-8S Slugger")] = 1;
        Tick();
        OpenCheckout();
        CHECK(SmrSelectEquipment(&mod, slugger, choice) && BuyCheckout());
        Tick();
        CHECK(SmrCheckoutComplete() && Amount(samples) == balance - 5);
        MissionStart(&mod, NULL, NULL);
        CHECK(durable->now == (choice == 2 ? 68 : 135) && projectile->now == 240 && alternate->now == 240 &&
            feed->now == 8 && second_feed->now == 8);
        CHECK(EquipmentValue(HF_DAMAGE_SG8S_SLUGGER, offsetof(HfDamageInfo, standard_damage))->now == 330);
        CHECK(EquipmentValue(HF_DAMAGE_SG8S_SLUGGER, ap)->now == (choice == 2 ? 4 : 2));
        CHECK(EquipmentValue(HF_DAMAGE_SG8S_SLUGGER, ap + 4)->now == (choice == 2 ? 3 : 2));
        CHECK(EquipmentValue(HF_DAMAGE_SG8S_SLUGGER, ap + 8)->now == 2);
        CHECK(EquipmentValue(HF_DAMAGE_SG8S_SLUGGER, ap + 12)->now == 1);
        MissionEnd(&mod, NULL, NULL);
        CHECK(!SmrEquipment().tiers[0].purchased && durable->now == 90 &&
            EquipmentValue(HF_DAMAGE_SG8S_SLUGGER, ap)->now == 3 &&
            EquipmentValue(HF_DAMAGE_SG8S_SLUGGER, ap + 4)->now == 3);
    }
    ResetExchange();
    puts("PASS Slugger: asset-gated Bolt checkout, matching projectiles in both eight-round feeds, and rollback");
}

static void TestEquipmentStack(void)
{
    ResetExchange();
    EquipmentEdit plus[] = {kSluggerAp[0]}, elite[] = {kSluggerAp[0]};
    plus[0].value = 33;
    elite[0].value = 15;
    SmrEquipmentChoice plusOptions[] = {{"plus", "Plus", "", plus, 1, {[COMMON_SAMPLES] = 2}}};
    SmrEquipmentChoice eliteOptions[] = {{"elite", "Elite", "", elite, 1, {[RARE_SAMPLES] = 3}}};
    const SmrEquipmentGroup groups[] = {
        {HF_ITEM_SG8S_SLUGGER, "SG-8S Slugger", "Plus", plusOptions, 1, SMR_TIER_PLUS},
        {HF_ITEM_SG8S_SLUGGER, "SG-8S Slugger", "Elite", eliteOptions, 1, SMR_TIER_ELITE},
        kEquipmentGroups[2]
    };
    equipment_groups = groups;
    equipment_group_count = sizeof groups / sizeof *groups;
    Pick(HF_ITEM_SG8S_SLUGGER, 0);
    access[PriceIndex("SG-8S Slugger")] = 1;
    Tick();
    OpenCheckout();
    CHECK(SmrEquipment().count == 3);
    CHECK(SmrSelectEquipment(&mod, &groups[0], 1) && SmrSelectEquipment(&mod, &groups[1], 1) &&
        SmrSelectEquipment(&mod, &groups[2], 2));
    unsigned gear, price[CURRENCY_COUNT];
    int pending;
    CHECK(SmrCheckout(&gear, price, &pending) == SMR_CHECKOUT_PURCHASE &&
        price[COMMON_SAMPLES] == 2 && price[RARE_SAMPLES] == 3 && price[SUPER_SAMPLES] == 5);
    CHECK(BuyCheckout());
    Tick();
    CHECK(SmrCheckoutComplete());
    MissionStart(&mod, NULL, NULL);
    HelldiverValue* durable = EquipmentValue(HF_DAMAGE_SG8S_SLUGGER, offsetof(HfDamageInfo, durable_damage));
    CHECK(durable->now == 111); /* 90 + 90 * (33 + 15 - 25) / 100, rounded once. */
    MissionStart(&mod, NULL, NULL);
    CHECK(durable->now == 111);
    MissionEnd(&mod, NULL, NULL);
    CHECK(durable->now == 90 && !SmrEquipment().tiers[0].purchased && !SmrEquipment().tiers[1].purchased &&
        !SmrEquipment().tiers[2].purchased);
    equipment_groups = kEquipmentGroups;
    equipment_group_count = EQUIPMENT_GROUP_COUNT;
}

static void TestEquipmentSlots(void)
{
    ResetExchange();
    EquipmentEdit pistol = {HF_DAMAGE_P2_PEACEMAKER, HF_FIELD(DamageInfo, standard_damage), "damage.standard_damage",
        50, SMR_EQUIPMENT_PERCENT};
    EquipmentEdit grenade = {HF_EXPLOSION_G12_HIGH_EXPLOSIVE_DETONATION, HF_FIELD(ExplosionSettings, outer_radius),
        "explosion.outer_radius", 8, SMR_EQUIPMENT_SET};
    SmrEquipmentChoice pistolPlus = {"plus", "Plus", "", &pistol, 1, {[COMMON_SAMPLES] = 2}};
    SmrEquipmentChoice pistolElite = {"elite", "Elite", "", &pistol, 1, {[RARE_SAMPLES] = 3}};
    SmrEquipmentChoice grenadeSuper = {"super", "Super", "", &grenade, 1, {[SUPER_SAMPLES] = 4}};
    const SmrEquipmentGroup groups[] = {
        kEquipmentGroups[0],
        {HF_ITEM_P2_PEACEMAKER, "P-2 Peacemaker", "Plus", &pistolPlus, 1, SMR_TIER_PLUS},
        {HF_ITEM_P2_PEACEMAKER, "P-2 Peacemaker", "Elite", &pistolElite, 1, SMR_TIER_ELITE},
        {HF_ITEM_G12_HIGH_EXPLOSIVE, "G-12 High Explosive", "Super", &grenadeSuper, 1, SMR_TIER_SUPER}
    };
    equipment_groups = groups;
    equipment_group_count = sizeof groups / sizeof *groups;
    Pick(HF_ITEM_R36_ERUPTOR, 0);
    const size_t grenadePrice = PriceIndex("G-12 High Explosive");
    const unsigned oldGrenadePrice = kLoadoutPrices[grenadePrice].requisition;
    kLoadoutPrices[grenadePrice].requisition = 500;
    access[grenadePrice] = 0;
    access[PriceIndex("R-36 Eruptor")] = access[PriceIndex("P-2 Peacemaker")] = access[PriceIndex("P-4 Senator")] = 1;
    Tick();
    OpenCheckout();
    CHECK(SmrEquipment().count == 3 && !SmrSelectEquipment(&mod, &groups[3], 1));
    for (size_t i = 0; i < 3; ++i) CHECK(SmrSelectEquipment(&mod, &groups[i], 1));
    const int writes = wallet_writes;
    CHECK(BuyCheckout());
    unsigned char* secondary = history + LOADOUT + WEAPON_STRIDE;
    Put32(secondary, HF_ITEM_P4_SENATOR);
    Tick();
    CHECK(wallet_writes == writes && !SmrCheckoutComplete());
    SmrEquipmentStatus status = SmrEquipment();
    CHECK(status.count == 1 && status.tiers[0].selected);
    Put32(secondary, HF_ITEM_P2_PEACEMAKER);
    Tick();
    CHECK(!SmrEquipment().tiers[1].selected && !SmrEquipment().tiers[2].selected);
    CHECK(SmrSelectEquipment(&mod, &groups[1], 1) && SmrSelectEquipment(&mod, &groups[2], 1));
    unsigned gear, price[CURRENCY_COUNT];
    int pending;
    CHECK(SmrCheckout(&gear, price, &pending) == SMR_CHECKOUT_PURCHASE && gear == 500 &&
        price[COMMON_SAMPLES] == 2 && price[RARE_SAMPLES] == 3 && price[SUPER_SAMPLES] == 5);
    CHECK(BuyCheckout());
    Tick();
    CHECK(SmrCheckoutComplete() && access[grenadePrice]);
    equipment_purchased[3] = 1;
    HelldiverValue* damage = EquipmentValue(pistol.target, pistol.field.offset);
    HelldiverValue* radius = EquipmentValue(grenade.target, grenade.field.offset);
    const double baseDamage = damage->now, baseRadius = radius->now;
    Put32(secondary, HF_ITEM_P4_SENATOR);
    MissionStart(&mod, NULL, NULL);
    CHECK(radius->now == baseRadius && damage->now == baseDamage);
    MissionEnd(&mod, NULL, NULL);
    CHECK(!equipment_purchased[0] && equipment_purchased[1] && equipment_purchased[2] && equipment_purchased[3]);
    Put32(secondary, HF_ITEM_P2_PEACEMAKER);
    MissionStart(&mod, NULL, NULL);
    CHECK(damage->now == 2 * baseDamage && radius->now == baseRadius);
    MissionEnd(&mod, NULL, NULL);
    CHECK(damage->now == baseDamage && !equipment_purchased[1] && !equipment_purchased[2]);
    equipment_purchased[3] = 0;
    kLoadoutPrices[grenadePrice].requisition = oldGrenadePrice;
    equipment_groups = kEquipmentGroups;
    equipment_group_count = EQUIPMENT_GROUP_COUNT;
    ResetExchange();
    puts("PASS equipment slots: weapon upgrades only, throwable access unchanged, and matched deployment and expiry.");
}

static unsigned imported_package_calls;
static int LoadImportedPackage(HfMod* unused, uint64_t package)
{
    CHECK((imported_package_calls == 0 && package == 101) || (imported_package_calls == 1 && package == 202));
    ++imported_package_calls;
    return HF_PACKAGE_RESIDENT;
}

static void TestImportedEquipment(void)
{
    EquipmentEdit edits[2] = {0};
    edits[0].target = HF_ENTITY_SG8S_SLUGGER;
    edits[0].field = (HfField)HF_FIELD(WeaponData, sway);
    edits[0].path = "weapon.sway";
    edits[0].value = -1.1;
    edits[0].flags = HF_LIVE_SHARED;
    edits[1].path = "attachment.magazine.spare_magazines";
    edits[1].value = 5;
    edits[1].field.type = HF_TYPE_U32;
    edits[1].stat_edit = 1;
    edits[1].stat = (HfStat){"EntityDelta", "5:148", UINT64_C(0xD246831EFD370FA8), 187, 174725, HF_TYPE_U32};
    EquipmentEdit legacy = edits[0];
    legacy.flags = 0;
    SmrEquipmentChoice choices[] = {{"legacy", "Legacy", "", &legacy, 1, {0}}, {"import", "Imported", "", edits, 2, {0}}};
    SmrEquipmentGroup groups[] = {
        {HF_ITEM_SG8S_SLUGGER, "Slugger", "Plus", &choices[0], 1, SMR_TIER_PLUS},
        {HF_ITEM_SG8S_SLUGGER, "Slugger", "Elite", &choices[1], 1, SMR_TIER_ELITE}
    };
    equipment_groups = groups;
    equipment_group_count = 2;
    memset(equipment_purchased, 0, sizeof equipment_purchased);
    equipment_purchased[0] = equipment_purchased[1] = 1;

    edits[1].package = 101;
    edits[1].package2 = 202;
    api.load_package = LoadImportedPackage;
    const unsigned picks[] = {1, 1};
    CHECK(EquipmentAssets(&mod, picks) == HF_PACKAGE_RESIDENT && imported_package_calls == 2);
    api.load_package = NULL;
    edits[1].package = edits[1].package2 = 0;

    const HfValue prior = HF_U32(12);
    helldiver_stat_sets_before_refusal = -1;
    CHECK(SetStat(&mod, &edits[1].stat, &prior, 0));
    helldiver_edits[0] = (HelldiverEdit){.stat = 1, .key = edits[1].stat, .value = prior};
    helldiver_edit_count = 1;
    const uint32_t items[SMR_EQUIPMENT_SLOTS] = {HF_ITEM_SG8S_SLUGGER};
    HelldiverValue* sway = EquipmentValue(edits[0].target, edits[0].field.offset);
    HelldiverValue* magazine = HelldiverFixtureValue(1, edits[1].stat.resource, NULL, edits[1].stat.record, edits[1].stat.offset);
    const double original = sway->now;

    edits[0].projectile = 1;
    choices[1].edit_count = 1;
    EquipmentChange* plan = calloc(EQUIPMENT_PLAN_LIMIT, sizeof *plan);
    size_t plan_count;
    int early;
    CHECK(plan && PlanEquipment(&mod, items, NULL, equipment_purchased, plan, &plan_count, &early) &&
        plan_count == 1 && early);
    free(plan);
    choices[1].edit_count = 2;
    edits[0].projectile = 0;

    helldiver_stat_sets_before_refusal = 0;
    ApplyEquipment(&mod, items, 1);
    CHECK(!equipment_active_count && sway->now == original && magazine->now == 12 && equipment_live_flags == HF_LIVE_SHARED);
    helldiver_stat_sets_before_refusal = -1;
    ApplyEquipment(&mod, items, 1);
    CHECK(equipment_active_count == 2 && Near(sway->now, -1.1) && magazine->now == 5 &&
        equipment_live_flags == HF_LIVE_SHARED);
    FinishEquipment(&mod, 0);
    CHECK(sway->now == original && magazine->now == 12 && equipment_live_flags == HF_LIVE_SHARED);
    helldiver_edit_count = 0;
    CHECK(SetStat(&mod, &edits[1].stat, NULL, 0));
    equipment_purchased[0] = equipment_purchased[1] = 0;
    equipment_groups = kEquipmentGroups;
    equipment_group_count = EQUIPMENT_GROUP_COUNT;
    puts("PASS imported equipment: shared live fields, stat edits, package preloading, failure rollback and perk restoration.");
}

static void TestEquipment(void)
{
    ResetExchange();
    OpenCheckout();
    SmrEquipmentStatus status = SmrEquipment();
    for (int t = 0; t < SMR_TIER_COUNT; ++t) CHECK(!status.tiers[t].group);

    unsigned char picker[STRATAGEM_COUNT + sizeof(uint32_t)] = {0};
    Put32(picker, HF_ITEM_R36_ERUPTOR);
    SetPickerSelection(picker);
    Tick();
    status = SmrEquipment();
    const SmrEquipmentGroup* eruptor = status.tiers[0].group;
    CHECK(eruptor && eruptor->item == HF_ITEM_R36_ERUPTOR && status.count == 1 &&
        SmrSelectEquipment(&mod, eruptor, 1));
    CHECK(eruptor->count == 1 && !strcmp(eruptor->choices[0].title, "APHE") &&
        !SmrSelectEquipment(&mod, eruptor, 2));
    Put32(picker, HF_ITEM_R4_HYENA);
    Tick();
    status = SmrEquipment();
    const SmrEquipmentGroup* hyena = status.tiers[0].group;
    CHECK(hyena && hyena->item == HF_ITEM_R4_HYENA && !status.tiers[0].selected &&
        !SmrSelectEquipment(&mod, eruptor, 1));
    CHECK(hyena->count == 2 && !strcmp(hyena->choices[0].title, "FDI") &&
        !strcmp(hyena->choices[1].title, "API"));
    CHECK(!SmrSelectEquipment(&mod, hyena, 3) && !SmrEquipment().tiers[0].selected);
    equipment_config_loaded = 0;
    CHECK(!SmrEquipment().configured && !SmrEquipment().tiers[0].available &&
        !SmrSelectEquipment(&mod, hyena, 1));
    equipment_config_loaded = 1;
    kHyenaSuper[1].price[SUPER_SAMPLES] = 7;
    CHECK(SmrSelectEquipment(&mod, hyena, 1));
    CHECK(SmrSelectHelldiver(&mod, SMR_TIER_SUPER, SMR_PERK_FIELD_MEDIC));
    unsigned total, price[CURRENCY_COUNT];
    int pending;
    CHECK(SmrCheckout(&total, price, &pending) == SMR_CHECKOUT_PURCHASE && price[SUPER_SAMPLES] == 10);
    CHECK(SmrSelectEquipment(&mod, hyena, 2));
    CHECK(SmrCheckout(&total, price, &pending) == SMR_CHECKOUT_PURCHASE && price[SUPER_SAMPLES] == 12);
    kHyenaSuper[1].price[SUPER_SAMPLES] = 5;
    CHECK(SmrSelectHelldiver(&mod, SMR_TIER_SUPER, SMR_PERK_NONE));
    const uint32_t samples = kCurrencies[SUPER_SAMPLES].id;
    SetAmount(samples, 4);
    Tick();
    CHECK(!BuyCheckout());
    SetAmount(samples, 5);
    Tick();
    const int writes_before = wallet_writes;
    /* Switching between two paid weapons doesn't change the unpaid gear mask. */
    access[PriceIndex("R-36 Eruptor")] = access[PriceIndex("R-4 Hyena")] = 1;
    CHECK(BuyCheckout());
    Put32(picker, HF_ITEM_R36_ERUPTOR);
    Tick();
    CHECK(!SmrCheckoutComplete() && wallet_writes == writes_before && Amount(samples) == 5);
    CHECK(SmrSelectEquipment(&mod, eruptor, 1) && BuyCheckout());
    Tick();
    CHECK(SmrCheckoutComplete() && wallet_writes == writes_before + 1 && !Amount(samples));
    SmrFinishCheckout(0);

    /* The briefing card and deployed primary need not agree. Only a matching deployment spends the purchase. */
    SetPickerSelection(history + LOADOUT);
    MissionStart(&mod, NULL, NULL);
    MissionEnd(&mod, NULL, NULL);
    Pick(HF_ITEM_R36_ERUPTOR, 0);
    Tick();
    CHECK(SmrEquipment().tiers[0].purchased == 1);
    refused_field = &kAphe[5].field;
    MissionStart(&mod, NULL, NULL);
    CHECK(EquipmentValue(HF_DAMAGE_R36_ERUPTOR, offsetof(HfDamageInfo, durable_damage))->now == 6);
    MissionEnd(&mod, NULL, NULL);
    CHECK(SmrEquipment().tiers[0].purchased == 1);
    refused_field = NULL;
    kAphe[1].value = 1234;
    kAphe[13].value = 2.75;
    MissionStart(&mod, NULL, NULL);
    CHECK(EquipmentValue(HF_DAMAGE_R36_ERUPTOR, offsetof(HfDamageInfo, durable_damage))->now == 1234);
    CHECK(EquipmentValue(HF_DAMAGE_R36_ERUPTOR, offsetof(HfDamageInfo, armor_penetration) + sizeof(uint32_t))->now == 4);
    CHECK(EquipmentValue(HF_DAMAGE_R36_ERUPTOR, offsetof(HfDamageInfo, armor_penetration) + 2 * sizeof(uint32_t))->now == 3);
    CHECK(EquipmentValue(HF_DAMAGE_R36_ERUPTOR_IMPACT, offsetof(HfDamageInfo, standard_damage))->now == 100);
    CHECK(EquipmentValue(HF_EXPLOSION_R36_ERUPTOR_IMPACT, offsetof(HfExplosionSettings, outer_radius))->now == 2.75);
    MissionEnd(&mod, NULL, NULL);
    CHECK(!SmrEquipment().tiers[0].purchased &&
        EquipmentValue(HF_DAMAGE_R36_ERUPTOR, offsetof(HfDamageInfo, armor_penetration) + sizeof(uint32_t))->now == 6 &&
        EquipmentValue(HF_DAMAGE_R36_ERUPTOR, offsetof(HfDamageInfo, armor_penetration) + 2 * sizeof(uint32_t))->now == 6 &&
        EquipmentValue(HF_EXPLOSION_R36_ERUPTOR_IMPACT, offsetof(HfExplosionSettings, outer_radius))->now == 6);
    kAphe[1].value = 1000;
    kAphe[13].value = 2;

    ResetExchange();
    Pick(HF_ITEM_R4_HYENA, 0);
    Tick();
    OpenCheckout();
    CHECK(SmrSelectEquipment(&mod, hyena, 2) && BuyCheckout());
    Tick();
    MissionStart(&mod, NULL, NULL);
    CHECK(EquipmentValue(HF_DAMAGE_R4_HYENA, offsetof(HfDamageInfo, standard_damage))->now == 450);
    MissionEnd(&mod, NULL, NULL);
    CHECK(!SmrEquipment().tiers[0].purchased &&
        EquipmentValue(HF_DAMAGE_R4_HYENA, offsetof(HfDamageInfo, standard_damage))->now == 6);
    ResetExchange();
    puts("PASS equipment: equipped primary filtering, stacked prices, revalidation, deployment, rollback and expiry");
    TestSluggerUpgrades();
    TestEquipmentStack();
    TestEquipmentSlots();
    TestImportedEquipment();
}

static bool SlotOwned(uintptr_t inventory, uint32_t type)
{
    CHECK(inventory == (uintptr_t)manager);
    return type != HF_STRATAGEM_AG16_GATLING_SENTRY;
}

static uint32_t SlotPackages(uint64_t* out, uint32_t type, uint32_t unused, uint32_t level)
{
    if (type == TEST_MODDED_EXTRA)
    {
        CHECK(!unused && !level);
        out[0] = modded_extra_package;
        return 1;
    }
    if (type == HF_STRATAGEM_EAGLE_500KG_BOMB)
    {
        CHECK(!unused && !level);
        out[0] = 103;
        return 1;
    }
    CHECK(type == HF_STRATAGEM_MS11_SOLO_SILO && unused == 0 && (level == 0 || level == 2));
    out[0] = 101;
    if (level == 2) out[1] = 102;
    return level == 2 ? 2 : 1;
}

static int LoadPackage(HfMod* unused, uint64_t package)
{
    if (package == modded_extra_package)
    {
        ++modded_extra_requests;
        return package_state;
    }
    CHECK(package == 101 || package == 102 || package == 103);
    return package == 101 && package_state ? HF_PACKAGE_RESIDENT : package_state;
}

static void SlotGrant(uintptr_t owner, uint32_t player, const ExtraGrantEntry* entry, uint32_t count)
{
    CHECK(owner == (uintptr_t)history && player == 193 && count >= 1 && count <= 2);
    grant_calls++;
    if (refuse_grant) return;
    uint32_t slots;
    memcpy(&slots, history + LOADOUT + STRATAGEM_COUNT, sizeof slots);
    CHECK(slots + count <= EXTRA_MISSION_LIMIT);
    for (uint32_t i = 0; i < count; ++i)
    {
        HfStratagemSettings row;
        CHECK(entry[i].mission_grant == 1 && !entry[i].override_uses && !entry[i].uses &&
            ExtraRow(&api, entry[i].type, &row));
        unsigned char* at = history + LOADOUT + STRATAGEM_SLOTS + STRATAGEM_STRIDE * (slots + i);
        memcpy(at, &entry[i], sizeof entry[i]);
        Put32(at + 4, row.uses);
    }
    Put32(history + LOADOUT + STRATAGEM_COUNT, slots + count);
}

static void SetStratagemFieldOverride(size_t row, SmrStratagemEffect effect, SmrStratagemField field,
    SmrStratagemOp operation, double value)
{
    for (unsigned i = 0; i < stratagem_tuning.field_override_count; ++i)
    {
        SmrStratagemFieldOverride* existing = &stratagem_tuning.field_overrides[i];
        if (existing->row == row && existing->effect == effect && existing->field == field)
        {
            existing->operation = (uint8_t)operation;
            existing->value = value;
            return;
        }
    }
    CHECK(stratagem_tuning.field_override_count < SMR_MAX_STRATAGEM_FIELD_OVERRIDES);
    stratagem_tuning.field_overrides[stratagem_tuning.field_override_count++] =
        (SmrStratagemFieldOverride){value, (uint8_t)row, (uint8_t)effect, (uint8_t)field, (uint8_t)operation};
}

static void TestExtraEagle(void)
{
    const uint32_t eagle = HF_STRATAGEM_EAGLE_500KG_BOMB, credit_id = kCurrencies[FORGE_CREDITS].id;
    const size_t bomb = PriceIndex("Eagle 500kg Bomb");
    const int was_listening = eagle_listening;
    eagle_listening = 1;
    ResetExchange();
    Pick(HF_ITEM_AR23_LIBERATOR, HF_STRATAGEM_ORBITAL_PRECISION_STRIKE);
    RefreshExtraOptions(&mod);
    Tick();
    OpenCheckout();
    CHECK(!SmrStratagems().count);
    CHECK(SmrSelectUpgrade(&mod, SMR_UPGRADE_EXTRA_SLOT, eagle));
    SmrStratagemStatus status = SmrStratagems();
    CHECK(status.count == 1 && status.rows[0].type == eagle && status.rows[0].eagle_repeat_available);
    CHECK(SmrSelectStratagem(&mod, eagle, SMR_TIER_ELITE, SMR_STRAT_EAGLE_USE));
    SmrItem extra_item;
    CHECK(SmrShopItem(bomb, &extra_item) && extra_item.selected);
    CHECK(SmrSelectUpgrade(&mod, SMR_UPGRADE_NONE, 0) && !extra_pick &&
        !SmrStratagems().count && !StratagemPicksAny(&stratagem_selected));
    CHECK(SmrShopItem(bomb, &extra_item) && !extra_item.selected);
    unsigned gear, price[CURRENCY_COUNT];
    int pending;
    SmrCheckout(&gear, price, &pending);
    for (size_t i = 0; i < CURRENCY_COUNT; ++i) CHECK(!price[i]);
    CHECK(SmrSelectUpgrade(&mod, SMR_UPGRADE_EXTRA_SLOT, eagle) &&
        SmrSelectStratagem(&mod, eagle, SMR_TIER_ELITE, SMR_STRAT_EAGLE_USE));
    CHECK(SmrSelectUpgrade(&mod, SMR_UPGRADE_EXTRA_SLOT, HF_STRATAGEM_MS11_SOLO_SILO));
    CHECK(!SmrStratagems().count);
    CHECK(SmrSelectUpgrade(&mod, SMR_UPGRADE_EXTRA_SLOT, eagle));
    status = SmrStratagems();
    CHECK(status.count == 1 && status.rows[0].selected[SMR_TIER_ELITE] == SMR_STRAT_NONE);
    CHECK(SmrSelectStratagem(&mod, eagle, SMR_TIER_ELITE, SMR_STRAT_EAGLE_USE));
    CHECK(BuyCheckout());
    Tick();
    CHECK(SmrCheckoutComplete() && upgrade_purchased == SMR_UPGRADE_EXTRA_SLOT && access[bomb] &&
        Amount(REQUISITION) == 7500 && Amount(credit_id) == 50 && Amount(kCurrencies[RARE_SAMPLES].id) == 90);
    CHECK(ResumeReady(&mod, (uintptr_t)PickerCard()));
    CHECK(SmrStratagems().rows[0].purchased[SMR_TIER_ELITE] == SMR_STRAT_EAGLE_USE);
    OpenCheckout();
    CHECK(SmrSelectStratagem(&mod, eagle, SMR_TIER_SUPER, SMR_STRAT_EAGLE_REPEAT));
    CHECK(SmrClearUpgradeSelection(&mod) && upgrade_purchased == SMR_UPGRADE_EXTRA_SLOT && extra_pick == eagle &&
        SmrStratagems().rows[0].purchased[SMR_TIER_ELITE] == SMR_STRAT_EAGLE_USE &&
        !SmrStratagems().rows[0].selected[SMR_TIER_SUPER]);
    CHECK(SmrSelectStratagem(&mod, eagle, SMR_TIER_SUPER, SMR_STRAT_EAGLE_REPEAT) && BuyCheckout());
    package_state = 0;
    Tick();
    CHECK(!SmrCheckoutComplete() && Amount(kCurrencies[SUPER_SAMPLES].id) == 50);
    package_state = HF_PACKAGE_RESIDENT;
    CHECK(BuyCheckout());
    Tick();
    CHECK(SmrCheckoutComplete() && ResumeReady(&mod, (uintptr_t)PickerCard()) &&
        Amount(credit_id) == 50 && Amount(kCurrencies[SUPER_SAMPLES].id) == 45);
    SmrFinishCheckout(0);

    game_state = HF_STATE_MISSION;
    static const struct { uint32_t count, has_rearm, added; } cases[] = {
        {15, 0, 0}, {14, 0, 2}, {15, 1, 1}, {14, 1, 1}
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; ++i)
    {
        const uint32_t count = cases[i].count;
        ExtraGrantEntry initial[EXTRA_MISSION_LIMIT] = {{.type = HF_STRATAGEM_ORBITAL_PRECISION_STRIKE}};
        for (uint32_t j = 1; j < count; ++j)
            initial[j] = (ExtraGrantEntry){.type = HF_STRATAGEM_RESUPPLY, .mission_grant = 1};
        if (cases[i].has_rearm)
        {
            initial[1] = (ExtraGrantEntry){.type = HF_STRATAGEM_EAGLE_AIRSTRIKE, .uses = 2};
            initial[2] = (ExtraGrantEntry){.type = HF_STRATAGEM_EAGLE_REARM, .uses = UINT32_MAX, .mission_grant = 1};
            upgrade_purchased = SMR_UPGRADE_EXTRA_SLOT;
            extra_pick = eagle;
            access[bomb] = 1;
        }
        if (i == 3)
        {
            const size_t index = status.rows[0].config_index;
            stratagem_purchased.rows[index][SMR_TIER_ELITE] = SMR_STRAT_EAGLE_USE;
            SetStratagemFieldOverride(index, SMR_STRAT_EAGLE_USE, SMR_FIELD_USES, SMR_STRAT_OP_SET, 1);
        }
        unsigned char* slots = history + LOADOUT + STRATAGEM_SLOTS;
        memcpy(slots, initial, sizeof initial);
        Put32(history + LOADOUT + STRATAGEM_COUNT, count);
        const int calls = grant_calls;
        MissionStart(&mod, NULL, NULL);
        CHECK(second_eagle_uses == 2);
        for (int tick = 0; tick < 4; ++tick) ExtraSlotTick(&mod, 1);
        CHECK(!memcmp(initial, slots, count * sizeof initial[0]));
        uint32_t picks[MAX_STRATAGEMS], after;
        CHECK(ReadStratagems(&api, (uintptr_t)history + LOADOUT, picks, &after) && after == count + cases[i].added);
        if (cases[i].added)
        {
            CHECK(grant_calls == calls + 1 && deployed_access[bomb] && picks[after - 1] == eagle);
            if (!cases[i].has_rearm) CHECK(picks[count] == HF_STRATAGEM_EAGLE_REARM);
            ExtraGrantEntry granted;
            memcpy(&granted, slots + (after - 1) * sizeof granted, sizeof granted);
            const unsigned uses = i == 3 ? 1 : cases[i].has_rearm ? 2 : 3;
            CHECK(granted.uses == uses && granted.mission_grant == 1 && second_eagle_uses == uses);
            CHECK(second_eagle_call_in == (cases[i].has_rearm ? 4 : 6));
            CHECK(eagle_delay[eagle] == (cases[i].has_rearm ? 0 : 750));
            CHECK(second_eagle_cooldown == 11 && rearm_cooldown == 132 && upgraded_count == 3 + cases[i].has_rearm);
        }
        else CHECK(grant_calls == calls && !upgraded_count && !deployed_access[bomb]);
        MissionEnd(&mod, NULL, NULL);
        CHECK(second_eagle_cooldown == 10 && rearm_cooldown == 120 && !upgraded_count && second_eagle_uses == 2);
        CHECK(second_eagle_call_in == 4 && !eagle_delay[eagle]);
        CHECK(StratagemPicksAny(&stratagem_purchased) == !cases[i].added);
        CHECK(cases[i].added ? !upgrade_purchased && !extra_pick && !access[bomb] :
            upgrade_purchased == SMR_UPGRADE_EXTRA_SLOT && extra_pick == eagle && access[bomb]);
    }
    stratagem_tuning.field_override_count = 0;
    eagle_listening = was_listening;
    puts("PASS extra Eagles: upgrade checkout, capacity, shared Rearm, starting charges, and cleanup");
}

static void TestUpgradeLoadouts(void)
{
    ResetExchange();
    const uint32_t eagle = HF_STRATAGEM_EAGLE_AIRSTRIKE;
    Pick(HF_ITEM_R4_HYENA, eagle);
    Tick();
    OpenCheckout();
    const SmrEquipmentGroup* hyena = SmrEquipment().tiers[0].group;
    CHECK(hyena && SmrSelectUpgrade(&mod, SMR_UPGRADE_ORBITAL, 0) &&
        SmrSelectHelldiver(&mod, SMR_TIER_PLUS, SMR_PERK_PRIMARY_TRADEOFF) &&
        SmrSelectEquipment(&mod, hyena, 1));
    SmrSavedEquipmentPick equipment[] = {
        {HF_ITEM_R4_HYENA, SMR_TIER_SUPER, "API"},
        {HF_ITEM_R36_ERUPTOR, SMR_TIER_SUPER, "no-longer-present"}
    };
    SmrSavedStratagemPick stratagems[] = {
        {eagle, SMR_TIER_ELITE, SMR_STRAT_EAGLE_USE},
        {HF_STRATAGEM_ORBITAL_LASER, SMR_TIER_SUPER, SMR_STRAT_LASER_DAMAGE}
    };
    SmrSavedUpgrades saved = {
        .destroyer = SMR_UPGRADE_SUPPORT,
        .helldiver = {[SMR_TIER_PLUS] = SMR_PERK_GRENADE_KIT},
        .equipment = equipment, .equipment_count = 2,
        .stratagems = stratagems, .stratagem_count = 2
    };
    unsigned skipped, total, price[CURRENCY_COUNT];
    int pending;
    upgrade_funds_ready = 0;
    CHECK(SmrApplyUpgradeLoadout(&mod, &saved, &skipped) && !skipped);
    CHECK(upgrade_selected == SMR_UPGRADE_SUPPORT && helldiver_selected[SMR_TIER_PLUS] == SMR_PERK_GRENADE_KIT &&
        SmrEquipment().tiers[0].selected == 2 && SmrStratagems().rows[0].selected[SMR_TIER_ELITE] == SMR_STRAT_EAGLE_USE);
    CHECK(SmrCheckout(&total, price, &pending) == SMR_CHECKOUT_BLOCKED && !wallet_writes);
    const unsigned gear_cost = total;
    CHECK(SmrSelectEquipment(&mod, hyena, 0) && SmrSelectStratagem(&mod, eagle, SMR_TIER_ELITE, SMR_STRAT_NONE));
    CHECK(!SmrEquipment().tiers[0].selected && !SmrStratagems().rows[0].selected[SMR_TIER_ELITE]);
    CHECK(!SmrSelectEquipment(&mod, hyena, 2) &&
        !SmrSelectStratagem(&mod, eagle, SMR_TIER_ELITE, SMR_STRAT_EAGLE_USE));
    CHECK(SmrApplyUpgradeLoadout(&mod, &saved, &skipped) && !skipped);
    charge.state = CHARGE_QUEUED;
    CHECK(!SmrClearUpgradeSelection(&mod) && upgrade_selected == SMR_UPGRADE_SUPPORT &&
        SmrEquipment().tiers[0].selected == 2 && SmrStratagems().rows[0].selected[SMR_TIER_ELITE] == SMR_STRAT_EAGLE_USE);
    charge.state = CHARGE_IDLE;
    wallet_adjusting = 1;
    CHECK(!SmrClearUpgradeSelection(&mod) && upgrade_selected == SMR_UPGRADE_SUPPORT);
    wallet_adjusting = 0;
    game_state = HF_STATE_MISSION;
    CHECK(!SmrClearUpgradeSelection(&mod) && upgrade_selected == SMR_UPGRADE_SUPPORT);
    game_state = HF_STATE_SHIP;
    shop_failed = 1;
    CHECK(SmrClearUpgradeSelection(&mod) && !upgrade_selected && !helldiver_selected[SMR_TIER_PLUS] &&
        !SmrEquipment().tiers[0].selected && !SmrStratagems().rows[0].selected[SMR_TIER_ELITE] && !wallet_writes);
    shop_failed = 0;
    SmrCheckout(&total, price, &pending);
    CHECK(total == gear_cost && !pending);
    for (size_t i = 0; i < CURRENCY_COUNT; ++i) CHECK(!price[i]);
    CHECK(SmrApplyUpgradeLoadout(&mod, &saved, &skipped) && !skipped);
    upgrade_funds_ready = 1;
    CHECK(SmrCheckout(&total, price, &pending) == SMR_CHECKOUT_PURCHASE && !pending && !wallet_writes);

    equipment[0].choice = "removed";
    stratagems[0] = (SmrSavedStratagemPick){eagle, SMR_TIER_SUPER, SMR_STRAT_EAGLE_REPEAT};
    eagle_checkout_available = (SmrItemSet){0};
    CHECK(SmrApplyUpgradeLoadout(&mod, &saved, &skipped) && skipped == 2 &&
        !SmrEquipment().tiers[0].selected && !SmrStratagems().rows[0].selected[SMR_TIER_ELITE] &&
        !SmrStratagems().rows[0].selected[SMR_TIER_SUPER]);

    equipment[0].choice = "API";
    stratagems[0] = (SmrSavedStratagemPick){eagle, SMR_TIER_ELITE, SMR_STRAT_EAGLE_USE};
    const size_t eagle_row = SmrStratagems().rows[0].config_index;
    upgrade_purchased = SMR_UPGRADE_ORBITAL;
    helldiver_purchased[SMR_TIER_PLUS] = SMR_PERK_PRIMARY_TRADEOFF;
    equipment_purchased[1] = 1;
    stratagem_purchased.rows[eagle_row][SMR_TIER_ELITE] = SMR_STRAT_EAGLE_USE;
    CHECK(SmrApplyUpgradeLoadout(&mod, &saved, &skipped) && skipped == 3 &&
        upgrade_purchased == SMR_UPGRADE_ORBITAL && !upgrade_selected &&
        helldiver_purchased[SMR_TIER_PLUS] == SMR_PERK_PRIMARY_TRADEOFF &&
        equipment_purchased[1] == 1 && stratagem_purchased.rows[eagle_row][SMR_TIER_ELITE] == SMR_STRAT_EAGLE_USE &&
        !wallet_writes);
    CHECK(SmrSelectHelldiver(&mod, SMR_TIER_SUPER, SMR_PERK_AUTO_STIM) && SmrClearUpgradeSelection(&mod) &&
        !helldiver_selected[SMR_TIER_SUPER] && upgrade_purchased == SMR_UPGRADE_ORBITAL &&
        helldiver_purchased[SMR_TIER_PLUS] == SMR_PERK_PRIMARY_TRADEOFF && equipment_purchased[1] == 1 &&
        stratagem_purchased.rows[eagle_row][SMR_TIER_ELITE] == SMR_STRAT_EAGLE_USE);
    upgrade_purchased = SMR_UPGRADE_NONE;
    helldiver_purchased[SMR_TIER_PLUS] = SMR_PERK_NONE;
    equipment_purchased[1] = 0;
    stratagem_purchased.rows[eagle_row][SMR_TIER_ELITE] = SMR_STRAT_NONE;
    SmrRequestExtraCatalogue();
    shop_failed = 1;
    int catalogue_ready = 0;
    SmrExtraBrowseChoice choice;
    CHECK(!SmrExtraCatalogue(&choice, 1, &catalogue_ready) && catalogue_ready < 0);
    shop_failed = 0;
    ResetExchange();
    puts("PASS upgrade loadouts: replacement, unavailable choices, purchased preservation and manual purchase gate.");
}

static void TestStratagems(void)
{
    ResetExchange();
    const uint32_t eagle = HF_STRATAGEM_EAGLE_AIRSTRIKE, other = HF_STRATAGEM_EAGLE_500KG_BOMB,
        sentry = HF_STRATAGEM_AG16_GATLING_SENTRY, laser = HF_STRATAGEM_ORBITAL_LASER;
    const size_t sentry_access = PriceIndex("A/G-16 Gatling Sentry");
    const uint32_t picks[] = {eagle, other, sentry, laser};
    for (size_t i = 0; i < PRICE_COUNT; ++i)
        if (kLoadoutPrices[i].kind == PRICE_STRATAGEM && ContainsPick(picks, 4, kLoadoutPrices[i].id)) access[i] = 1;
    Pick(HF_ITEM_AR23_LIBERATOR, eagle);
    unsigned char* loadout = history + LOADOUT;
    for (size_t i = 1; i < 4; ++i) Put32(loadout + STRATAGEM_SLOTS + i * STRATAGEM_STRIDE, picks[i]);
    Put32(loadout + STRATAGEM_COUNT, 4);
    unsigned char* eagle_left = loadout + STRATAGEM_SLOTS + offsetof(ExtraGrantEntry, uses);
    unsigned char* other_left = eagle_left + STRATAGEM_STRIDE;
    unsigned char* remote_left = eagle_left + RECORD_STRIDE;
    Put32(eagle_left, 4);
    Put32(remote_left - offsetof(ExtraGrantEntry, uses), eagle);
    Put32(remote_left, 4);
    Tick();
    OpenCheckout();
    CHECK(SmrStratagems().count == 4);
    const SmrStratagemStatus status_before = SmrStratagems();
    size_t eagle_index = 0, laser_index = 0, sentry_index = 0;
    for (size_t i = 0; i < status_before.count; ++i)
    {
        if (status_before.rows[i].type == eagle) eagle_index = status_before.rows[i].config_index;
        if (status_before.rows[i].type == laser) laser_index = status_before.rows[i].config_index;
        if (status_before.rows[i].type == sentry) sentry_index = status_before.rows[i].config_index;
    }
    stratagem_tuning.sample_costs[eagle_index][SMR_STRAT_EAGLE_USE] = (SmrSampleOverride){4, 1};
    stratagem_tuning.sample_costs[laser_index][SMR_STRAT_LASER_TRACKING] = (SmrSampleOverride){0, 1};
    stratagem_tuning.effects[eagle_index][SMR_STRAT_EAGLE_USE] = (SmrStratagemOverrides){{2}, 1u << SMR_STRAT_VALUE_AMOUNT};
    stratagem_tuning.effects[sentry_index][SMR_STRAT_AMMO] = (SmrStratagemOverrides){{50}, 1u << SMR_STRAT_VALUE_AMOUNT};
    stratagem_tuning.effects[laser_index][SMR_STRAT_LASER_TRACKING] = (SmrStratagemOverrides){
        .values = {[SMR_STRAT_VALUE_AMOUNT] = 50, [SMR_STRAT_VALUE_DURATION] = 0},
        .set = (1u << SMR_STRAT_VALUE_AMOUNT) | (1u << SMR_STRAT_VALUE_DURATION)};
    CHECK(!SmrSelectStratagem(&mod, HF_STRATAGEM_ORBITAL_RAILCANNON_STRIKE, SMR_TIER_SUPER, SMR_STRAT_LASER_DAMAGE));
    CHECK(SmrSelectStratagem(&mod, sentry, SMR_TIER_PLUS, SMR_STRAT_AMMO));
    CHECK(SmrSelectStratagem(&mod, sentry, SMR_TIER_ELITE, SMR_STRAT_HEALTH));
    CHECK(SmrSelectStratagem(&mod, eagle, SMR_TIER_ELITE, SMR_STRAT_EAGLE_USE));
    CHECK(SmrSelectStratagem(&mod, other, SMR_TIER_ELITE, SMR_STRAT_EAGLE_USE));
    CHECK(SmrSelectStratagem(&mod, laser, SMR_TIER_SUPER, SMR_STRAT_LASER_DAMAGE));
    unsigned gear, price[CURRENCY_COUNT];
    int pending;
    CHECK(SmrCheckout(&gear, price, &pending) == SMR_CHECKOUT_PURCHASE && price[SUPER_SAMPLES] == 5);
    CHECK(SmrSelectStratagem(&mod, laser, SMR_TIER_SUPER, SMR_STRAT_LASER_TRACKING));
    CHECK(SmrCheckout(&gear, price, &pending) == SMR_CHECKOUT_PURCHASE && !gear && !pending);
    CHECK(price[COMMON_SAMPLES] == 15 && price[RARE_SAMPLES] == 24 && !price[SUPER_SAMPLES]);
    CHECK(BuyCheckout());
    Put32(loadout + STRATAGEM_SLOTS + 2 * STRATAGEM_STRIDE, 0);
    Tick();
    CHECK(!SmrCheckoutComplete() && !wallet_writes);
    Put32(loadout + STRATAGEM_SLOTS + 2 * STRATAGEM_STRIDE, sentry);
    Tick();
    CHECK(SmrCheckout(&gear, price, &pending) == SMR_CHECKOUT_PURCHASE && !price[COMMON_SAMPLES] &&
        price[RARE_SAMPLES] == 14 && !price[SUPER_SAMPLES]);
    CHECK(SmrSelectStratagem(&mod, sentry, SMR_TIER_PLUS, SMR_STRAT_AMMO));
    CHECK(SmrSelectStratagem(&mod, sentry, SMR_TIER_ELITE, SMR_STRAT_HEALTH) && BuyCheckout());
    Tick();
    CHECK(SmrCheckoutComplete() && wallet_writes == 1 && Amount(kCurrencies[COMMON_SAMPLES].id) == 85 &&
        Amount(kCurrencies[RARE_SAMPLES].id) == 76 && Amount(kCurrencies[SUPER_SAMPLES].id) == 50);

    const HfStateEvent prepare = {.from = HF_STATE_SHIP, .to = HF_STATE_PREPARE_MISSION};
    const HfStateEvent cancel = {.from = HF_STATE_PREPARE_MISSION, .to = HF_STATE_SHIP};
    const HfRef laser_payload = UINT64_C(0xEC3575E7A93793BB), sentry_payload = HF_ENTITY_GATLING_SENTRY;
    game_state = HF_STATE_PREPARE_MISSION;
    UpgradeStateChanged(&mod, &prepare, NULL);
    CHECK(eagle_uses == 5 && second_eagle_uses == 3);
    CHECK(HelldiverNow(sentry_payload, &kSentryCapacity) == 15 && HelldiverNow(sentry_payload, &kPayloadHealth) == 13);
    CHECK(fabs(HelldiverNow(laser_payload, &kLaserTracking) - 13.3) < 0.0001 &&
        HelldiverNow(laser_payload, &kLaserDuration) == 10 && EquipmentValue(ORBITAL_LASER_DAMAGE, 4)->now == 9);
    UpgradeStateChanged(&mod, &cancel, NULL);
    CHECK(eagle_uses == 3 && second_eagle_uses == 2 && HelldiverNow(sentry_payload, &kSentryCapacity) == 10);
    CHECK(*(uint32_t*)eagle_left == 4);
    CHECK(StratagemPicksAny(&stratagem_purchased));

    refused_field = &kLaserDurable;
    UpgradeStateChanged(&mod, &prepare, NULL);
    Put32(other_left, 3);
    const unsigned before_start = starting_uses_writes;
    game_state = HF_STATE_MISSION;
    MissionStart(&mod, NULL, NULL);
    CHECK(*(uint32_t*)eagle_left == 6 && *(uint32_t*)other_left == 3 && *(uint32_t*)remote_left == 4);
    CHECK(starting_uses_writes == before_start + 1 && eagle_uses == 5 && second_eagle_uses == 3);
    Put32(eagle_left, 5);
    const HfPlayerEvent respawn = {.local = 1, .peer = local.peer};
    PlayerSpawn(&mod, &respawn, NULL);
    CHECK(*(uint32_t*)eagle_left == 5 && starting_uses_writes == before_start + 1);
    CHECK(HelldiverNow(laser_payload, &kLaserTracking) == 10 && EquipmentValue(ORBITAL_LASER_DAMAGE, 4)->now == 6);
    MissionEnd(&mod, NULL, NULL);
    CHECK(!access[sentry_access] && eagle_uses == 3 && second_eagle_uses == 2 &&
        HelldiverNow(sentry_payload, &kPayloadHealth) == 10);
    SmrStratagemStatus status = SmrStratagems();
    for (size_t i = 0; i < status.count; ++i)
        CHECK(status.rows[i].purchased[SMR_TIER_PLUS] == SMR_STRAT_NONE &&
            status.rows[i].purchased[SMR_TIER_ELITE] == SMR_STRAT_NONE &&
            status.rows[i].purchased[SMR_TIER_SUPER] == (status.rows[i].type == laser ? SMR_STRAT_LASER_TRACKING : SMR_STRAT_NONE));
    refused_field = NULL;
    MissionStart(&mod, NULL, NULL);
    MissionEnd(&mod, NULL, NULL);
    CHECK(!StratagemPicksAny(&stratagem_purchased));
    stratagem_tuning.sample_costs[eagle_index][SMR_STRAT_EAGLE_USE] = (SmrSampleOverride){0};
    stratagem_tuning.sample_costs[laser_index][SMR_STRAT_LASER_TRACKING] = (SmrSampleOverride){0};
    memset(stratagem_tuning.effects, 0, sizeof stratagem_tuning.effects);
    ResetExchange();
    puts("PASS stratagems: stacked tiers, starting and refill Eagle uses, checkout revalidation and rollback.");
}

static void TestEagleFieldDecrease(void)
{
    ResetExchange();
    const uint32_t eagle = HF_STRATAGEM_EAGLE_AIRSTRIKE;
    access[PriceIndex("Eagle Airstrike")] = 1;
    Pick(HF_ITEM_AR23_LIBERATOR, eagle);
    unsigned char* slot = history + LOADOUT + STRATAGEM_SLOTS;
    const ExtraGrantEntry initial = {.type = eagle, .uses = 4};
    memcpy(slot, &initial, sizeof initial);
    Tick();
    OpenCheckout();
    const SmrStratagemStatus status = SmrStratagems();
    CHECK(status.count == 1 && status.rows[0].type == eagle);
    SetStratagemFieldOverride(status.rows[0].config_index, SMR_STRAT_EAGLE_USE, SMR_FIELD_USES, SMR_STRAT_OP_SET, 1);
    CHECK(SmrSelectStratagem(&mod, eagle, SMR_TIER_ELITE, SMR_STRAT_EAGLE_USE) && BuyCheckout());
    Tick();
    CHECK(SmrCheckoutComplete());
    const HfStateEvent prepare = {.from = HF_STATE_SHIP, .to = HF_STATE_PREPARE_MISSION};
    game_state = HF_STATE_PREPARE_MISSION;
    UpgradeStateChanged(&mod, &prepare, NULL);
    CHECK(eagle_uses == 1);
    game_state = HF_STATE_MISSION;
    MissionStart(&mod, NULL, NULL);
    ExtraGrantEntry deployed;
    memcpy(&deployed, slot, sizeof deployed);
    CHECK(deployed.uses == 2 && !deployed.mission_grant);
    const HfPlayerEvent respawn = {.local = 1, .peer = local.peer};
    PlayerSpawn(&mod, &respawn, NULL);
    memcpy(&deployed, slot, sizeof deployed);
    CHECK(deployed.uses == 2);
    MissionEnd(&mod, NULL, NULL);
    CHECK(eagle_uses == 3 && !StratagemPicksAny(&stratagem_purchased));
    stratagem_tuning.field_override_count = 0;
    ResetExchange();
    puts("PASS Eagle field decrease: native starting charges, respawn, and restoration.");
}

static void TestStratagemFieldTargets(void)
{
    size_t sentry = 0, gatling = 0;
    while (sentry < STRATAGEM_UPGRADE_COUNT &&
        kStratagemUpgrades[sentry].type != HF_STRATAGEM_ALAS98_LASER_SENTRY) ++sentry;
    while (gatling < STRATAGEM_UPGRADE_COUNT &&
        kStratagemUpgrades[gatling].type != HF_STRATAGEM_ORBITAL_GATLING_BARRAGE) ++gatling;
    CHECK(sentry < STRATAGEM_UPGRADE_COUNT && gatling < STRATAGEM_UPGRADE_COUNT);
    HelldiverValue* live = HelldiverFixtureValue(0, kStratagemUpgrades[sentry].payload, &kSentryHeat, 0, 0);
    live->now = 17;
    StratagemEdit edits[STRATAGEM_EDIT_LIMIT];
    size_t count;
    CHECK(PlanStratagem(&mod, sentry, SMR_STRAT_AMMO, edits, &count) && count == 1 &&
        edits[0].target == kStratagemUpgrades[sentry].payload && edits[0].field == &kSentryHeat &&
        fabs(edits[0].value.number - 20.4) < 0.0001);
    SetStratagemFieldOverride(sentry, SMR_STRAT_AMMO, SMR_FIELD_SENTRY_HEAT, SMR_STRAT_OP_CAP, 15);
    CHECK(PlanStratagem(&mod, sentry, SMR_STRAT_AMMO, edits, &count) && edits[0].value.number == 15);
    live->now = HelldiverBase(live);
    stratagem_tuning.field_override_count = 0;
    SetStratagemFieldOverride(gatling, SMR_STRAT_GATLING_COOLDOWN, SMR_FIELD_GATLING_SALVOS, SMR_STRAT_OP_PERCENT, -99);
    CHECK(PlanStratagem(&mod, gatling, SMR_STRAT_GATLING_COOLDOWN, edits, &count) &&
        edits[0].field == &kGatlingSalvos && edits[0].value.number == 1);
    SetStratagemFieldOverride(gatling, SMR_STRAT_GATLING_COOLDOWN, SMR_FIELD_GATLING_SALVOS, SMR_STRAT_OP_ADD, -10);
    CHECK(!PlanStratagem(&mod, gatling, SMR_STRAT_GATLING_COOLDOWN, edits, &count));
    stratagem_tuning.field_override_count = 0;
    puts("PASS stratagem field targets: live-value inheritance, laser heat, cap, and salvo bounds.");
}

static void TestGatlingUpgrades(void)
{
    const uint32_t gatling = HF_STRATAGEM_ORBITAL_GATLING_BARRAGE;
    const uint32_t precision = HF_STRATAGEM_ORBITAL_PRECISION_STRIKE;
    const HfRef payload = UINT64_C(0x2F257B91037AC421);
    const HfStateEvent prepare = {.from = HF_STATE_SHIP, .to = HF_STATE_PREPARE_MISSION};
    const HfStateEvent cancel = {.from = HF_STATE_PREPARE_MISSION, .to = HF_STATE_SHIP};
    const struct { SmrStratagemEffect effect; double interval_factor, salvos, cooldown; } cases[] = {
        {SMR_STRAT_GATLING_SLOW, 1.5, 6, 50},
        {SMR_STRAT_GATLING_FAST, 0.5, 6, 50},
        {SMR_STRAT_GATLING_COOLDOWN, 1, 3, 25},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; ++i)
    {
        ResetExchange();
        const SmrStratagemEffect effect = cases[i].effect;
        const int stacks = effect == SMR_STRAT_GATLING_COOLDOWN;
        access[PriceIndex("Orbital Gatling Barrage")] = 1;
        Pick(HF_ITEM_AR23_LIBERATOR, gatling);
        unsigned char* loadout = history + LOADOUT;
        if (stacks)
        {
            access[PriceIndex("Orbital Precision Strike")] = 1;
            Put32(loadout + STRATAGEM_COUNT, 2);
            Put32(loadout + STRATAGEM_SLOTS + STRATAGEM_STRIDE, precision);
        }
        Tick();
        OpenCheckout();
        CHECK(!SmrSelectStratagem(&mod, gatling, SMR_TIER_SUPER, effect));
        CHECK(SmrSelectStratagem(&mod, gatling, SMR_TIER_ELITE, effect));
        unsigned gear, price[CURRENCY_COUNT];
        int pending;
        CHECK(SmrCheckout(&gear, price, &pending) == SMR_CHECKOUT_PURCHASE && !gear && !pending &&
            price[RARE_SAMPLES] == 10);
        if (stacks) CHECK(SmrSelectUpgrade(&mod, SMR_UPGRADE_ORBITAL, 0));
        const unsigned rare_before = Amount(kCurrencies[RARE_SAMPLES].id);
        CHECK(BuyCheckout());
        Tick();
        CHECK(SmrCheckoutComplete() && wallet_writes == 1 &&
            Amount(kCurrencies[RARE_SAMPLES].id) == rare_before - (stacks ? 15 : 10));

        if (stacks) refused_type = precision;
        game_state = HF_STATE_PREPARE_MISSION;
        UpgradeStateChanged(&mod, &prepare, NULL);
        CHECK(HelldiverNow(payload, &kGatlingInterval) == 0.5 * cases[i].interval_factor);
        CHECK(HelldiverNow(payload, &kGatlingRandomInterval) == 0.25 * cases[i].interval_factor);
        CHECK(HelldiverNow(payload, &kGatlingSalvos) == cases[i].salvos && gatling_cooldown == cases[i].cooldown);
        if (stacks)
        {
            ApplyUpgrade(&mod, (uintptr_t)loadout, 0);
            CHECK(!upgraded_count && gatling_cooldown == 25);
        }
        game_state = HF_STATE_SHIP;
        UpgradeStateChanged(&mod, &cancel, NULL);
        CHECK(StratagemPicksAny(&stratagem_purchased) && gatling_cooldown == 50 &&
            HelldiverNow(payload, &kGatlingInterval) == 0.5 && HelldiverNow(payload, &kGatlingRandomInterval) == 0.25 &&
            HelldiverNow(payload, &kGatlingSalvos) == 6);

        refused_type = 0;
        game_state = HF_STATE_PREPARE_MISSION;
        UpgradeStateChanged(&mod, &prepare, NULL);
        if (stacks) CHECK(fabs(gatling_cooldown - 8.5) < 0.0001);
        game_state = HF_STATE_MISSION;
        MissionStart(&mod, NULL, NULL);
        if (stacks) CHECK(fabs(gatling_cooldown - 8.5) < 0.0001);
        MissionEnd(&mod, NULL, NULL);
        CHECK(!StratagemPicksAny(&stratagem_purchased) && gatling_cooldown == 50 &&
            HelldiverNow(payload, &kGatlingSalvos) == 6);
    }
    ResetExchange();
    puts("PASS Gatling Barrage: Elite checkout, shell intervals, salvo count, stacked cooldown, and cleanup.");
}

static void CheckSpreadValues(HfRef payload, double min, double max, double salvo, double scatter)
{
    CHECK(HelldiverNow(payload, &kGatlingAimMin) == min && HelldiverNow(payload, &kGatlingAimMax) == max &&
        HelldiverNow(payload, &kGatlingSalvoScatter) == salvo && HelldiverNow(payload, &kGatlingScatter) == scatter);
}

static void TestSteadySpread(void)
{
    ResetExchange();
    const uint32_t gatling = HF_STRATAGEM_ORBITAL_GATLING_BARRAGE;
    const HfRef payload = UINT64_C(0x2F257B91037AC421);
    const HfStateEvent prepare = {.from = HF_STATE_SHIP, .to = HF_STATE_PREPARE_MISSION};
    const HfStateEvent cancel = {.from = HF_STATE_PREPARE_MISSION, .to = HF_STATE_SHIP};
    access[PriceIndex("Orbital Gatling Barrage")] = 1;
    Pick(HF_ITEM_AR23_LIBERATOR, gatling);
    Tick();
    OpenCheckout();
    const SmrStratagemStatus status = SmrStratagems();
    CHECK(status.count == 1 && status.rows[0].first[SMR_TIER_PLUS] == SMR_STRAT_GATLING_STEADY &&
        status.rows[0].last[SMR_TIER_PLUS] == SMR_STRAT_GATLING_STEADY);
    CHECK(!SmrSelectStratagem(&mod, gatling, SMR_TIER_ELITE, SMR_STRAT_GATLING_STEADY));
    CHECK(SmrSelectStratagem(&mod, gatling, SMR_TIER_PLUS, SMR_STRAT_GATLING_STEADY));
    CHECK(SmrSelectStratagem(&mod, gatling, SMR_TIER_ELITE, SMR_STRAT_GATLING_FAST));
    unsigned gear, price[CURRENCY_COUNT];
    int pending;
    CHECK(SmrCheckout(&gear, price, &pending) == SMR_CHECKOUT_PURCHASE && !gear && !pending &&
        price[COMMON_SAMPLES] == 15 && price[RARE_SAMPLES] == 10);
    const size_t index = status.rows[0].config_index;
    SetStratagemFieldOverride(index, SMR_STRAT_GATLING_STEADY, SMR_FIELD_GATLING_AIM_MIN, SMR_STRAT_OP_SET, 1);
    CHECK(BuyCheckout());
    Tick();
    CHECK(!SmrCheckoutComplete() && Amount(kCurrencies[COMMON_SAMPLES].id) == 100);
    stratagem_tuning.field_override_count = 0;
    CHECK(BuyCheckout());
    Tick();
    CHECK(SmrCheckoutComplete() && Amount(kCurrencies[COMMON_SAMPLES].id) == 85 &&
        Amount(kCurrencies[RARE_SAMPLES].id) == 90);

    refused_field = &kGatlingScatter;
    game_state = HF_STATE_PREPARE_MISSION;
    UpgradeStateChanged(&mod, &prepare, NULL);
    CheckSpreadValues(payload, 3, 5, 6, 8);
    CHECK(HelldiverNow(payload, &kGatlingInterval) == 0.25);
    game_state = HF_STATE_SHIP;
    UpgradeStateChanged(&mod, &cancel, NULL);
    CHECK(StratagemPicksAny(&stratagem_purchased) && HelldiverNow(payload, &kGatlingInterval) == 0.5);

    refused_field = NULL;
    game_state = HF_STATE_PREPARE_MISSION;
    UpgradeStateChanged(&mod, &prepare, NULL);
    CheckSpreadValues(payload, 0, 0, 2, 10);
    CHECK(HelldiverNow(payload, &kGatlingInterval) == 0.25);
    game_state = HF_STATE_SHIP;
    UpgradeStateChanged(&mod, &cancel, NULL);
    CheckSpreadValues(payload, 3, 5, 6, 8);

    SmrStratagemOverrides* spread = &stratagem_tuning.effects[status.rows[0].config_index][SMR_STRAT_GATLING_STEADY];
    *spread = (SmrStratagemOverrides){
        .values = {[SMR_STRAT_VALUE_AIM_STEP_MIN] = 1, [SMR_STRAT_VALUE_AIM_STEP_MAX] = 4,
            [SMR_STRAT_VALUE_SALVO_SCATTER] = 1.25, [SMR_STRAT_VALUE_SHELL_SCATTER] = 11.5},
        .set = (1u << SMR_STRAT_VALUE_AIM_STEP_MIN) | (1u << SMR_STRAT_VALUE_AIM_STEP_MAX) |
            (1u << SMR_STRAT_VALUE_SALVO_SCATTER) | (1u << SMR_STRAT_VALUE_SHELL_SCATTER)};
    game_state = HF_STATE_PREPARE_MISSION;
    UpgradeStateChanged(&mod, &prepare, NULL);
    CheckSpreadValues(payload, 1, 4, 1.25, 11.5);
    game_state = HF_STATE_SHIP;
    UpgradeStateChanged(&mod, &cancel, NULL);
    SetStratagemFieldOverride(index, SMR_STRAT_GATLING_STEADY, SMR_FIELD_GATLING_AIM_MIN, SMR_STRAT_OP_SET, 2);
    SetStratagemFieldOverride(index, SMR_STRAT_GATLING_STEADY, SMR_FIELD_GATLING_AIM_MAX, SMR_STRAT_OP_PERCENT, 20);
    SetStratagemFieldOverride(index, SMR_STRAT_GATLING_STEADY, SMR_FIELD_GATLING_SALVO_SCATTER, SMR_STRAT_OP_CAP, 4);
    SetStratagemFieldOverride(index, SMR_STRAT_GATLING_STEADY, SMR_FIELD_GATLING_SCATTER, SMR_STRAT_OP_ADD, 3);
    refused_field = &kGatlingScatter;
    game_state = HF_STATE_PREPARE_MISSION;
    UpgradeStateChanged(&mod, &prepare, NULL);
    CheckSpreadValues(payload, 3, 5, 6, 8);
    game_state = HF_STATE_SHIP;
    UpgradeStateChanged(&mod, &cancel, NULL);
    refused_field = NULL;
    game_state = HF_STATE_PREPARE_MISSION;
    UpgradeStateChanged(&mod, &prepare, NULL);
    CheckSpreadValues(payload, 2, 6, 4, 11);
    game_state = HF_STATE_MISSION;
    MissionStart(&mod, NULL, NULL);
    MissionEnd(&mod, NULL, NULL);
    CheckSpreadValues(payload, 3, 5, 6, 8);
    CHECK(!StratagemPicksAny(&stratagem_purchased) && HelldiverNow(payload, &kGatlingInterval) == 0.5);
    stratagem_tuning.field_override_count = 0;
    *spread = (SmrStratagemOverrides){0};
    ResetExchange();
    puts("PASS Steady Spread: Plus checkout, Elite stacking, configured values, rollback, and cleanup.");
}

static void CheckJumpPackValues(int assault, double recharge, double forward, double launch_ratio, double launch_duration)
{
    const HfRef pack = HF_ENTITY_LIFT850_JUMP_PACK;
    CHECK(fabs(HelldiverNow(pack, &kJumpRecharge) - recharge) < 0.0001 &&
        fabs(HelldiverNow(pack, &kJumpForward) - forward) < 0.0001);
    CHECK(fabs(HelldiverNow(pack, &kJumpLaunchForward) - launch_ratio) < 0.0001 &&
        fabs(HelldiverNow(pack, &kJumpSustainForward) - (assault ? 0.1 : 0.3)) < 0.0001);
    CHECK(fabs(HelldiverNow(pack, &kJumpVertical) - (assault ? 28 : 10)) < 0.0001 &&
        fabs(HelldiverNow(pack, &kJumpTakeoff) - (assault ? 2 : 10)) < 0.0001 &&
        fabs(HelldiverNow(pack, &kJumpTakeoffAlternate) - 10) < 0.0001);
    CHECK(fabs(HelldiverNow(pack, &kJumpLaunch) - launch_duration) < 0.0001 &&
        fabs(HelldiverNow(pack, &kJumpSustain) - (assault ? 0.25 : 4)) < 0.0001 &&
        fabs(HelldiverNow(pack, &kJumpDelay) - (assault ? 0.28 : 4)) < 0.0001 &&
        fabs(HelldiverNow(pack, &kJumpCutoff) - (assault ? 10 : 18)) < 0.0001);
    CHECK(fabs(HelldiverNow(pack, &kJumpSustainThrust) - (assault ? 15 : 10)) < 0.0001 &&
        fabs(HelldiverNow(pack, &kJumpAirAcceleration) - (assault ? 6 : 10)) < 0.0001 &&
        fabs(HelldiverNow(pack, &kJumpAirMaxSpeed) - (assault ? 6 : 10)) < 0.0001 &&
        fabs(HelldiverNow(pack, &kJumpSustainStart) - (assault ? 15 : 10)) < 0.0001);
}

static void TestJumpPackUpgrades(void)
{
    const uint32_t pack = HF_STRATAGEM_LIFT850_JUMP_PACK;
    const HfStateEvent prepare = {.from = HF_STATE_SHIP, .to = HF_STATE_PREPARE_MISSION};
    const HfStateEvent cancel = {.from = HF_STATE_PREPARE_MISSION, .to = HF_STATE_SHIP};
    const struct { SmrStratagemEffect elite, super; double recharge, forward, launch_ratio, launch_duration; } cases[] = {
        {SMR_STRAT_JUMP_RAPID, SMR_STRAT_NONE, 7.5, 10, 0.4, 1.5},
        {SMR_STRAT_JUMP_RANGE, SMR_STRAT_NONE, 12.5, 10, 0.4, 2.5},
        {SMR_STRAT_NONE, SMR_STRAT_JUMP_ASSAULT, 3.5, 5, 0.1, 0.35},
        {SMR_STRAT_JUMP_RAPID, SMR_STRAT_JUMP_ASSAULT, 2.625, 5, 0.1, 0.2625},
        {SMR_STRAT_JUMP_RANGE, SMR_STRAT_JUMP_ASSAULT, 4.375, 5, 0.1, 0.4375},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; ++i)
    {
        ResetExchange();
        access[PriceIndex("LIFT-850 Jump Pack")] = 1;
        Pick(HF_ITEM_AR23_LIBERATOR, pack);
        Tick();
        OpenCheckout();
        const SmrStratagemStatus status = SmrStratagems();
        CHECK(status.count == 1 && status.rows[0].type == pack &&
            status.rows[0].first[SMR_TIER_ELITE] == SMR_STRAT_JUMP_RAPID &&
            status.rows[0].last[SMR_TIER_ELITE] == SMR_STRAT_JUMP_RANGE &&
            status.rows[0].first[SMR_TIER_SUPER] == SMR_STRAT_JUMP_ASSAULT);
        CHECK(!SmrSelectStratagem(&mod, pack, SMR_TIER_PLUS, SMR_STRAT_JUMP_RAPID));
        if (cases[i].elite) CHECK(SmrSelectStratagem(&mod, pack, SMR_TIER_ELITE, cases[i].elite));
        if (i == 3)
        {
            CHECK(BuyCheckout());
            Tick();
            CHECK(SmrCheckoutComplete() && ResumeReady(&mod, (uintptr_t)PickerCard()));
            OpenCheckout();
        }
        if (cases[i].super) CHECK(SmrSelectStratagem(&mod, pack, SMR_TIER_SUPER, cases[i].super));
        unsigned gear, price[CURRENCY_COUNT];
        int pending;
        CHECK(SmrCheckout(&gear, price, &pending) == SMR_CHECKOUT_PURCHASE && !gear && !pending &&
            price[RARE_SAMPLES] == (cases[i].elite && i != 3 ? 10u : 0u) &&
            price[SUPER_SAMPLES] == (cases[i].super ? 5u : 0u));
        if (i == 3)
        {
            const size_t index = status.rows[0].config_index;
            SetStratagemFieldOverride(index, SMR_STRAT_JUMP_RAPID, SMR_FIELD_JUMP_RECHARGE, SMR_STRAT_OP_SET, 4);
            SetStratagemFieldOverride(index, SMR_STRAT_JUMP_ASSAULT, SMR_FIELD_JUMP_RECHARGE, SMR_STRAT_OP_SET, 5);
            CHECK(BuyCheckout());
            Tick();
            CHECK(!SmrCheckoutComplete() && Amount(kCurrencies[SUPER_SAMPLES].id) == 50);
            stratagem_tuning.field_override_count = 0;
            unavailable_field = &kJumpSustainThrust;
            CHECK(BuyCheckout());
            Tick();
            CHECK(!SmrCheckoutComplete() && Amount(kCurrencies[SUPER_SAMPLES].id) == 50);
            unavailable_field = NULL;
        }
        if (i == 1)
        {
            SmrStratagemOverrides* range = &stratagem_tuning.effects[status.rows[0].config_index][SMR_STRAT_JUMP_RANGE];
            *range = (SmrStratagemOverrides){.values = {[SMR_STRAT_VALUE_AMOUNT] = 200},
                .set = 1u << SMR_STRAT_VALUE_AMOUNT};
        }
        if (i == 0) unavailable_field = &kJumpForward;
        if (i == 1) unavailable_field = &kJumpLaunchForward;
        CHECK(BuyCheckout());
        Tick();
        unavailable_field = NULL;
        CHECK(SmrCheckoutComplete() && Amount(kCurrencies[RARE_SAMPLES].id) == (cases[i].elite ? 90u : 100u) &&
            Amount(kCurrencies[SUPER_SAMPLES].id) == (cases[i].super ? 45u : 50u));
        if (i == 1)
        {
            game_state = HF_STATE_PREPARE_MISSION;
            UpgradeStateChanged(&mod, &prepare, NULL);
            CheckJumpPackValues(0, 12.5, 10, 0.4, 6);
            game_state = HF_STATE_SHIP;
            UpgradeStateChanged(&mod, &cancel, NULL);
            CheckJumpPackValues(0, 10, 10, 0.4, 2);
            stratagem_tuning.effects[status.rows[0].config_index][SMR_STRAT_JUMP_RANGE] = (SmrStratagemOverrides){0};
        }
        if (i == 3)
        {
            const HfField* refused[] = {&kJumpSustainStart, &kJumpCutoff};
            for (size_t j = 0; j < sizeof refused / sizeof refused[0]; ++j)
            {
                refused_field = refused[j];
                game_state = HF_STATE_PREPARE_MISSION;
                UpgradeStateChanged(&mod, &prepare, NULL);
                CheckJumpPackValues(0, 10, 10, 0.4, 2);
                game_state = HF_STATE_SHIP;
                UpgradeStateChanged(&mod, &cancel, NULL);
                CHECK(StratagemPicksAny(&stratagem_purchased));
            }
            refused_field = NULL;
        }
        if (i == 0) refused_field = &kJumpForward;
        if (i == 1) refused_field = &kJumpLaunchForward;
        game_state = HF_STATE_PREPARE_MISSION;
        UpgradeStateChanged(&mod, &prepare, NULL);
        refused_field = NULL;
        CheckJumpPackValues(cases[i].super != SMR_STRAT_NONE, cases[i].recharge, cases[i].forward,
            cases[i].launch_ratio, cases[i].launch_duration);
        game_state = HF_STATE_SHIP;
        UpgradeStateChanged(&mod, &cancel, NULL);
        CheckJumpPackValues(0, 10, 10, 0.4, 2);
        CHECK(StratagemPicksAny(&stratagem_purchased));
        if (i == 3)
        {
            const size_t index = status.rows[0].config_index;
            const HfRef payload = HF_ENTITY_LIFT850_JUMP_PACK;
            SmrStratagemOverrides* rapid = &stratagem_tuning.effects[index][SMR_STRAT_JUMP_RAPID];
            SmrStratagemOverrides* assault = &stratagem_tuning.effects[index][SMR_STRAT_JUMP_ASSAULT];
            *rapid = (SmrStratagemOverrides){
                .values = {[SMR_STRAT_VALUE_AMOUNT] = -40, [SMR_STRAT_VALUE_COOLDOWN] = -10},
                .set = (1u << SMR_STRAT_VALUE_AMOUNT) | (1u << SMR_STRAT_VALUE_COOLDOWN)};
            *assault = (SmrStratagemOverrides){
                .values = {[SMR_STRAT_VALUE_JUMP_LAUNCH_TIME] = 0.6, [SMR_STRAT_VALUE_JUMP_LAUNCH] = -50},
                .set = (1u << SMR_STRAT_VALUE_JUMP_LAUNCH_TIME) | (1u << SMR_STRAT_VALUE_JUMP_LAUNCH)};
            game_state = HF_STATE_PREPARE_MISSION;
            UpgradeStateChanged(&mod, &prepare, NULL);
            CheckJumpPackValues(1, 3.15, 5, 0.1, 0.18);
            game_state = HF_STATE_SHIP;
            UpgradeStateChanged(&mod, &cancel, NULL);
            CheckJumpPackValues(0, 10, 10, 0.4, 2);
            *rapid = *assault = (SmrStratagemOverrides){0};
            SetStratagemFieldOverride(index, SMR_STRAT_JUMP_ASSAULT, SMR_FIELD_JUMP_RECHARGE, SMR_STRAT_OP_ADD, 2);
            SetStratagemFieldOverride(index, SMR_STRAT_JUMP_RAPID, SMR_FIELD_JUMP_RECHARGE, SMR_STRAT_OP_CAP, 11);
            SetStratagemFieldOverride(index, SMR_STRAT_JUMP_ASSAULT, SMR_FIELD_JUMP_FORWARD, SMR_STRAT_OP_ADD, 5);
            SetStratagemFieldOverride(index, SMR_STRAT_JUMP_RAPID, SMR_FIELD_JUMP_FORWARD, SMR_STRAT_OP_SET, 8);
            SetStratagemFieldOverride(index, SMR_STRAT_JUMP_ASSAULT, SMR_FIELD_JUMP_LAUNCH_FORWARD, SMR_STRAT_OP_SET, 0.5);
            SetStratagemFieldOverride(index, SMR_STRAT_JUMP_RAPID, SMR_FIELD_JUMP_LAUNCH, SMR_STRAT_OP_SET, 1);
            SetStratagemFieldOverride(index, SMR_STRAT_JUMP_ASSAULT, SMR_FIELD_JUMP_LAUNCH, SMR_STRAT_OP_ADD, 0.5);
            SetStratagemFieldOverride(index, SMR_STRAT_JUMP_ASSAULT, SMR_FIELD_JUMP_TAKEOFF_ALTERNATE, SMR_STRAT_OP_ADD, 3);
            refused_field = &kJumpTakeoffAlternate;
            game_state = HF_STATE_PREPARE_MISSION;
            UpgradeStateChanged(&mod, &prepare, NULL);
            CheckJumpPackValues(0, 10, 10, 0.4, 2);
            game_state = HF_STATE_SHIP;
            UpgradeStateChanged(&mod, &cancel, NULL);
            refused_field = NULL;
            game_state = HF_STATE_PREPARE_MISSION;
            UpgradeStateChanged(&mod, &prepare, NULL);
            CHECK(HelldiverNow(payload, &kJumpRecharge) == 11 && HelldiverNow(payload, &kJumpForward) == 13 &&
                HelldiverNow(payload, &kJumpLaunchForward) == 0.5 && HelldiverNow(payload, &kJumpLaunch) == 1.5 &&
                HelldiverNow(payload, &kJumpTakeoffAlternate) == 13);
            game_state = HF_STATE_SHIP;
            UpgradeStateChanged(&mod, &cancel, NULL);
            CheckJumpPackValues(0, 10, 10, 0.4, 2);
            stratagem_tuning.field_override_count = 0;
        }
        if (i == 2)
        {
            SmrStratagemOverrides* assault = &stratagem_tuning.effects[status.rows[0].config_index][SMR_STRAT_JUMP_ASSAULT];
            *assault = (SmrStratagemOverrides){
                .values = {[SMR_STRAT_VALUE_COOLDOWN] = 4, [SMR_STRAT_VALUE_JUMP_FORWARD_SPEED] = 6,
                    [SMR_STRAT_VALUE_JUMP_VERTICAL_SPEED] = 30, [SMR_STRAT_VALUE_JUMP_SUSTAIN_THRUST] = 140,
                    [SMR_STRAT_VALUE_AMOUNT] = 20, [SMR_STRAT_VALUE_JUMP_VERTICAL] = -20,
                    [SMR_STRAT_VALUE_JUMP_LAUNCH] = -50, [SMR_STRAT_VALUE_JUMP_DELAY] = -25,
                    [SMR_STRAT_VALUE_JUMP_SUSTAIN_DELAY] = 0.4, [SMR_STRAT_VALUE_JUMP_SUSTAIN_CUTOFF] = 7.5},
                .set = (1u << SMR_STRAT_VALUE_COOLDOWN) | (1u << SMR_STRAT_VALUE_JUMP_FORWARD_SPEED) |
                    (1u << SMR_STRAT_VALUE_JUMP_VERTICAL_SPEED) | (1u << SMR_STRAT_VALUE_JUMP_SUSTAIN_THRUST) |
                    (1u << SMR_STRAT_VALUE_AMOUNT) | (1u << SMR_STRAT_VALUE_JUMP_VERTICAL) |
                    (1u << SMR_STRAT_VALUE_JUMP_LAUNCH) | (1u << SMR_STRAT_VALUE_JUMP_DELAY) |
                    (1u << SMR_STRAT_VALUE_JUMP_SUSTAIN_DELAY) | (1u << SMR_STRAT_VALUE_JUMP_SUSTAIN_CUTOFF)};
            game_state = HF_STATE_PREPARE_MISSION;
            UpgradeStateChanged(&mod, &prepare, NULL);
            const HfRef payload = HF_ENTITY_LIFT850_JUMP_PACK;
            CHECK(fabs(HelldiverNow(payload, &kJumpRecharge) - 4) < 0.0001 &&
                fabs(HelldiverNow(payload, &kJumpForward) - 7.2) < 0.0001 &&
                fabs(HelldiverNow(payload, &kJumpVertical) - 24) < 0.0001 &&
                fabs(HelldiverNow(payload, &kJumpTakeoff) - 1.6) < 0.0001 &&
                fabs(HelldiverNow(payload, &kJumpTakeoffAlternate) - 8) < 0.0001 &&
                fabs(HelldiverNow(payload, &kJumpLaunch) - 0.175) < 0.0001 &&
                fabs(HelldiverNow(payload, &kJumpDelay) - 0.3) < 0.0001 &&
                fabs(HelldiverNow(payload, &kJumpCutoff) - 7.5) < 0.0001 &&
                fabs(HelldiverNow(payload, &kJumpSustainThrust) - 140) < 0.0001);
            game_state = HF_STATE_SHIP;
            UpgradeStateChanged(&mod, &cancel, NULL);
            CheckJumpPackValues(0, 10, 10, 0.4, 2);
            *assault = (SmrStratagemOverrides){0};
        }
        game_state = HF_STATE_PREPARE_MISSION;
        UpgradeStateChanged(&mod, &prepare, NULL);
        game_state = HF_STATE_MISSION;
        MissionStart(&mod, NULL, NULL);
        MissionEnd(&mod, NULL, NULL);
        CheckJumpPackValues(0, 10, 10, 0.4, 2);
        CHECK(!StratagemPicksAny(&stratagem_purchased));
    }
    ResetExchange();
    puts("PASS Jump Pack: Elite and Assault checkout, stacking, rollback, and cleanup.");
}

static void CheckHoverPackValues(double duration, double recharge, double vertical_range)
{
    const HfRef pack = HF_ENTITY_LIFT860_HOVER_PACK;
    CHECK(Near(HelldiverNow(pack, &kHoverDuration), duration) &&
        Near(HelldiverNow(pack, &kJumpRecharge), recharge) &&
        Near(HelldiverNow(pack, &kHoverVerticalRange), vertical_range));
}

static void TestHoverPackUpgrades(void)
{
    const uint32_t pack = HF_STRATAGEM_LIFT860_HOVER_PACK;
    const HfStateEvent prepare = {.from = HF_STATE_SHIP, .to = HF_STATE_PREPARE_MISSION};
    const HfStateEvent cancel = {.from = HF_STATE_PREPARE_MISSION, .to = HF_STATE_SHIP};
    const struct { SmrStratagemEffect plus, super; double duration, recharge, vertical_range; } cases[] = {
        {SMR_STRAT_HOVER_HEAVY, SMR_STRAT_NONE, 30, 18, 8},
        {SMR_STRAT_HOVER_LIGHT, SMR_STRAT_NONE, 10, 6, 8},
        {SMR_STRAT_NONE, SMR_STRAT_HOVER_ENGINE, 20, 12, 12},
        {SMR_STRAT_HOVER_HEAVY, SMR_STRAT_HOVER_ENGINE, 30, 18, 12},
        {SMR_STRAT_HOVER_LIGHT, SMR_STRAT_HOVER_ENGINE, 10, 6, 12},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; ++i)
    {
        ResetExchange();
        access[PriceIndex("LIFT-860 Hover Pack")] = 1;
        Pick(HF_ITEM_AR23_LIBERATOR, pack);
        Tick();
        OpenCheckout();
        const SmrStratagemStatus status = SmrStratagems();
        CHECK(status.count == 1 && status.rows[0].type == pack &&
            status.rows[0].first[SMR_TIER_PLUS] == SMR_STRAT_HOVER_HEAVY &&
            status.rows[0].last[SMR_TIER_PLUS] == SMR_STRAT_HOVER_LIGHT &&
            !status.rows[0].first[SMR_TIER_ELITE] &&
            status.rows[0].first[SMR_TIER_SUPER] == SMR_STRAT_HOVER_ENGINE);
        if (!i)
        {
            const SmrStratagemStatus all = SmrAllStratagems();
            CHECK(all.count == STRATAGEM_UPGRADE_COUNT && all.rows[all.count - 1].type == pack);
        }
        CHECK(!SmrSelectStratagem(&mod, pack, SMR_TIER_ELITE, SMR_STRAT_HOVER_HEAVY) &&
            !SmrSelectStratagem(&mod, pack, SMR_TIER_PLUS, SMR_STRAT_HOVER_ENGINE));
        if (cases[i].plus) CHECK(SmrSelectStratagem(&mod, pack, SMR_TIER_PLUS, cases[i].plus));
        if (i == 3)
        {
            CHECK(BuyCheckout());
            Tick();
            CHECK(SmrCheckoutComplete() && ResumeReady(&mod, (uintptr_t)PickerCard()));
            OpenCheckout();
        }
        if (cases[i].super) CHECK(SmrSelectStratagem(&mod, pack, SMR_TIER_SUPER, cases[i].super));
        unsigned gear, price[CURRENCY_COUNT];
        int pending;
        CHECK(SmrCheckout(&gear, price, &pending) == SMR_CHECKOUT_PURCHASE && !gear && !pending &&
            price[COMMON_SAMPLES] == (cases[i].plus && i != 3 ? 15u : 0u) &&
            price[SUPER_SAMPLES] == (cases[i].super ? 5u : 0u));
        if (!i)
        {
            unavailable_field = &kHoverDuration;
            CHECK(BuyCheckout());
            Tick();
            CHECK(!SmrCheckoutComplete() && Amount(kCurrencies[COMMON_SAMPLES].id) == 100);
            unavailable_field = NULL;
        }
        CHECK(BuyCheckout());
        Tick();
        CHECK(SmrCheckoutComplete() &&
            Amount(kCurrencies[COMMON_SAMPLES].id) == (cases[i].plus ? 85u : 100u) &&
            Amount(kCurrencies[SUPER_SAMPLES].id) == (cases[i].super ? 45u : 50u));
        if (!i)
        {
            refused_field = &kJumpRecharge;
            game_state = HF_STATE_PREPARE_MISSION;
            UpgradeStateChanged(&mod, &prepare, NULL);
            CheckHoverPackValues(20, 12, 8);
            game_state = HF_STATE_SHIP;
            UpgradeStateChanged(&mod, &cancel, NULL);
            CHECK(StratagemPicksAny(&stratagem_purchased));
            refused_field = NULL;
        }
        game_state = HF_STATE_PREPARE_MISSION;
        UpgradeStateChanged(&mod, &prepare, NULL);
        CheckHoverPackValues(cases[i].duration, cases[i].recharge, cases[i].vertical_range);
        CHECK(Near(HelldiverNow(HF_ENTITY_LIFT850_JUMP_PACK, &kJumpRecharge), 10));
        game_state = HF_STATE_SHIP;
        UpgradeStateChanged(&mod, &cancel, NULL);
        CheckHoverPackValues(20, 12, 8);
        CHECK(StratagemPicksAny(&stratagem_purchased));
        if (i == 3)
        {
            const size_t index = status.rows[0].config_index;
            stratagem_tuning.effects[index][SMR_STRAT_HOVER_HEAVY] = (SmrStratagemOverrides){
                .values = {[SMR_STRAT_VALUE_AMOUNT] = 80, [SMR_STRAT_VALUE_COOLDOWN] = 10},
                .set = (1u << SMR_STRAT_VALUE_AMOUNT) | (1u << SMR_STRAT_VALUE_COOLDOWN)};
            SetStratagemFieldOverride(index, SMR_STRAT_HOVER_HEAVY, SMR_FIELD_HOVER_DURATION, SMR_STRAT_OP_SET, 22);
            SetStratagemFieldOverride(index, SMR_STRAT_HOVER_ENGINE, SMR_FIELD_HOVER_VERTICAL_RANGE,
                SMR_STRAT_OP_PERCENT, 100);
            game_state = HF_STATE_PREPARE_MISSION;
            UpgradeStateChanged(&mod, &prepare, NULL);
            CheckHoverPackValues(22, 13.2, 16);
            game_state = HF_STATE_SHIP;
            UpgradeStateChanged(&mod, &cancel, NULL);
            CheckHoverPackValues(20, 12, 8);
            stratagem_tuning.effects[index][SMR_STRAT_HOVER_HEAVY] = (SmrStratagemOverrides){0};
            stratagem_tuning.field_override_count = 0;
        }
        game_state = HF_STATE_PREPARE_MISSION;
        UpgradeStateChanged(&mod, &prepare, NULL);
        game_state = HF_STATE_MISSION;
        MissionStart(&mod, NULL, NULL);
        CheckHoverPackValues(cases[i].duration, cases[i].recharge, cases[i].vertical_range);
        MissionEnd(&mod, NULL, NULL);
        CheckHoverPackValues(20, 12, 8);
        CHECK(!StratagemPicksAny(&stratagem_purchased));
    }
    ResetExchange();
    puts("PASS Hover Pack: Plus and Super checkout, stacking, overrides, rollback, and cleanup.");
}

static void TestExosuitUpgrades(void)
{
    ResetExchange();
    const uint32_t picks[] = {HF_STRATAGEM_EXO45_PATRIOT, HF_STRATAGEM_EXO49_EMANCIPATOR_EXOSUIT,
        HF_STRATAGEM_EXO51_LUMBERER_EXOSUIT, HF_STRATAGEM_EXO55_BREAKTHROUGH_EXOSUIT};
    const HfRef chassis[] = {HF_ENTITY_EXO45_PATRIOT_EXOSUIT, HF_ENTITY_EXO49_EMANCIPATOR_EXOSUIT,
        HF_ENTITY_EXO51_LUMBERER_EXOSUIT, HF_ENTITY_EXO55_BREAKTHROUGH_EXOSUIT};
    for (size_t i = 0; i < PRICE_COUNT; ++i)
        if (kLoadoutPrices[i].kind == PRICE_STRATAGEM && ContainsPick(picks, 4, kLoadoutPrices[i].id)) access[i] = 1;
    Pick(HF_ITEM_AR23_LIBERATOR, picks[0]);
    unsigned char* loadout = history + LOADOUT;
    for (size_t i = 1; i < 4; ++i) Put32(loadout + STRATAGEM_SLOTS + i * STRATAGEM_STRIDE, picks[i]);
    Put32(loadout + STRATAGEM_COUNT, 4);
    Tick();
    OpenCheckout();
    CHECK(SmrStratagems().count == 4);
    for (size_t i = 0; i < 4; ++i)
        CHECK(SmrSelectStratagem(&mod, picks[i], SMR_TIER_ELITE, SMR_STRAT_EXOSUIT_HEALTH));
    CHECK(!SmrSelectStratagem(&mod, picks[1], SMR_TIER_SUPER, SMR_STRAT_PATRIOT_BOLT_GUN));
    CHECK(SmrSelectStratagem(&mod, picks[0], SMR_TIER_SUPER, SMR_STRAT_PATRIOT_BOLT_GUN) && BuyCheckout());
    Tick();
    CHECK(SmrCheckoutComplete() && Amount(kCurrencies[RARE_SAMPLES].id) == 60 &&
        Amount(kCurrencies[SUPER_SAMPLES].id) == 45);

    const HfStateEvent prepare = {.from = HF_STATE_SHIP, .to = HF_STATE_PREPARE_MISSION};
    game_state = HF_STATE_PREPARE_MISSION;
    const HfRef right_gun = UINT64_C(0x08F6089289C83D22);
    refused_field = &kPatriotCapacity;
    UpgradeStateChanged(&mod, &prepare, NULL);
    CHECK(HelldiverNow(right_gun, &kPatriotProjectile) == 10 && HelldiverNow(right_gun, &kPatriotFireRate) == 10);
    refused_field = NULL;
    game_state = HF_STATE_MISSION;
    MissionStart(&mod, NULL, NULL);
    for (size_t i = 0; i < 4; ++i)
        CHECK(HelldiverNow(chassis[i], &kPayloadHealth) == 13);
    CHECK(HelldiverNow(right_gun, &kPayloadHealth) == 10);
    CHECK(HelldiverNow(right_gun, &kPatriotProjectile) == 202 && HelldiverNow(right_gun, &kPatriotFireRate) == 500 &&
        HelldiverNow(right_gun, &kPatriotCapacity) == 750);
    MissionEnd(&mod, NULL, NULL);
    for (size_t i = 0; i < 4; ++i)
        CHECK(HelldiverNow(chassis[i], &kPayloadHealth) == 10);
    CHECK(HelldiverNow(right_gun, &kPatriotProjectile) == 10 && HelldiverNow(right_gun, &kPatriotFireRate) == 10 &&
        HelldiverNow(right_gun, &kPatriotCapacity) == 10 && !StratagemPicksAny(&stratagem_purchased));
    ResetExchange();
    puts("PASS exosuits: checkout, chassis health, Patriot right-gun edits, and restoration.");
}

static int SlotContent(HfMod* mod, uint32_t index, HfContent* out)
{
    CHECK(out->size == sizeof *out);
    if (index > 1) return 0;
    out->kind = index ? HF_KIND_STRATAGEM : HF_KIND_ENTITY;
    out->id = TEST_MODDED_EXTRA;
    out->base = HF_STRATAGEM_AG16_GATLING_SENTRY;
    out->name = "example/custom-sentry";
    out->title = modded_extra_title;
    out->icon = "example/icons/sentry";
    return 1;
}

static uintptr_t SlotStratagemRow(uint32_t type)
{
    return type == TEST_MODDED_EXTRA ? (uintptr_t)&modded_extra_row : 0;
}

static void CheckExtraCatalogueMatches(const SmrExtraChoice* choices, size_t count)
{
    SmrExtraBrowseChoice catalogue[8];
    int ready = 0;
    RefreshExtraCatalogue(&mod);
    CHECK(SmrExtraCatalogue(catalogue, 8, &ready) == count && ready == 1);
    for (size_t i = 0; i < count; ++i)
        CHECK(catalogue[i].type == choices[i].type && catalogue[i].category == choices[i].category &&
            catalogue[i].stable_id == choices[i].stable_id && catalogue[i].base == choices[i].base &&
            !strcmp(catalogue[i].name, choices[i].name) &&
            !strcmp(catalogue[i].icon, choices[i].icon ? choices[i].icon : ""));
}

static void TestModdedExtraSlot(void)
{
    ResetExchange();
    modded_extra_row = (HfStratagemSettings){.type = TEST_MODDED_EXTRA, .stable_id = 0x1234, .code_length = 4,
        .uses = 2, .delivery = 2, .hud_type = HUD_DEFENSIVE, .package = modded_extra_package};
    api.content = SlotContent;
    api.stratagem_row = SlotStratagemRow;
    CHECK(!ExtraPackageCatalogued(modded_extra_package));
    SmrExtraChoice choices[8];
    Pick(HF_ITEM_AR23_LIBERATOR, TEST_MODDED_EXTRA);
    RefreshExtraOptions(&mod);
    size_t count = SmrExtraChoices(choices, 8);
    CheckExtraCatalogueMatches(choices, count);
    OpenCheckout();
    CHECK(!SmrSelectUpgrade(&mod, SMR_UPGRADE_EXTRA_SLOT, TEST_MODDED_EXTRA));
    SmrFinishCheckout(0);

    Pick(HF_ITEM_AR23_LIBERATOR, HF_STRATAGEM_ORBITAL_PRECISION_STRIKE);
    RefreshExtraOptions(&mod);
    count = SmrExtraChoices(choices, 8);
    CheckExtraCatalogueMatches(choices, count);
    unsigned matching = 0;
    for (size_t i = 0; i < count; ++i)
        if (choices[i].type == TEST_MODDED_EXTRA)
        {
            ++matching;
            CHECK(choices[i].category == HF_CATEGORY_DEFENSIVE && !strcmp(choices[i].name, "Custom Sentry"));
            CHECK(choices[i].base == HF_STRATAGEM_AG16_GATLING_SENTRY && !strcmp(choices[i].icon, "example/icons/sentry"));
        }
    CHECK(matching == 1 && !modded_extra_requests);
    OpenCheckout();
    SmrSavedUpgrades preset = {.destroyer = SMR_UPGRADE_EXTRA_SLOT, .extra = TEST_MODDED_EXTRA + 1,
        .extra_stable = modded_extra_row.stable_id};
    unsigned skipped;
    CHECK(SmrApplyUpgradeLoadout(&mod, &preset, &skipped) && !skipped &&
        upgrade_selected == SMR_UPGRADE_EXTRA_SLOT && extra_pick == TEST_MODDED_EXTRA &&
        extra_pick_stable == modded_extra_row.stable_id);
    ++preset.extra_stable;
    CHECK(SmrApplyUpgradeLoadout(&mod, &preset, &skipped) && skipped == 1 &&
        !upgrade_selected && !extra_pick);
    CHECK(SmrSelectUpgrade(&mod, SMR_UPGRADE_EXTRA_SLOT, TEST_MODDED_EXTRA));
    CHECK(!strcmp(SmrDestroyer(&mod).extra_name, "Custom Sentry"));
    package_state = 0;
    CHECK(BuyCheckout());
    Tick();
    CHECK(modded_extra_requests == 1 && !upgrade_purchased && !wallet_writes && Amount(REQUISITION) == 10000);

    ++modded_extra_row.stable_id;
    package_state = HF_PACKAGE_LOADING;
    CHECK(BuyCheckout());
    Tick();
    CHECK(modded_extra_requests == 1 && !upgrade_purchased && !wallet_writes && Amount(REQUISITION) == 10000);
    --modded_extra_row.stable_id;

    CHECK(BuyCheckout());
    Tick();
    CHECK(SmrCheckoutComplete() && upgrade_purchased == SMR_UPGRADE_EXTRA_SLOT && Amount(REQUISITION) == 8000 &&
        Amount(kCurrencies[FORGE_CREDITS].id) == 50);
    const int grants = grant_calls;
    game_state = HF_STATE_MISSION;
    ++modded_extra_row.stable_id;
    modded_extra_title[0] = 'X';
    CHECK(!strcmp(SmrDestroyer(&mod).extra_name, "Custom Sentry"));
    MissionStart(&mod, NULL, NULL);
    for (int i = 0; i < 3; ++i) ExtraSlotTick(&mod, 1);
    CHECK(grant_calls == grants && extra_deployment.finished && !upgraded_count);
    MissionEnd(&mod, NULL, NULL);
    CHECK(upgrade_purchased == SMR_UPGRADE_EXTRA_SLOT);
    --modded_extra_row.stable_id;
    modded_extra_title[0] = 'C';

    MissionStart(&mod, NULL, NULL);
    for (int i = 0; i < 3; ++i) ExtraSlotTick(&mod, 1);
    CHECK(grant_calls == grants && !extra_deployment.finished);
    package_state = HF_PACKAGE_RESIDENT;
    ExtraSlotTick(&mod, 1);
    uint32_t picks[MAX_STRATAGEMS], slots;
    CHECK(grant_calls == grants + 1 && ReadStratagems(&api, (uintptr_t)history + LOADOUT, picks, &slots) &&
        slots == 2 && picks[1] == TEST_MODDED_EXTRA && (float)modded_extra_cooldown == 110);
    MissionEnd(&mod, NULL, NULL);
    CHECK(!upgrade_purchased && !extra_pick && modded_extra_cooldown == 100);
    api.content = NULL;
    api.stratagem_row = NULL;
    puts("PASS modded extra: registered choice, duplicate exclusion, package refusal and loading, and stable identity");
}

static void TestExtraSlot(void)
{
    ResetExchange();
    api.load_package = LoadPackage;
    const uint32_t type = HF_STRATAGEM_MS11_SOLO_SILO, credit_id = kCurrencies[FORGE_CREDITS].id;
    const size_t silo = PriceIndex("MS-11 Solo Silo");
    unsigned char players[0xA50] = {0}, mission[0x18] = {0}, descriptor[12] = {0};
    unsigned char* hud = calloc(EXTRA_HUD_READY + 1, 1);
    CHECK(hud);
    HfGameMode mode = {.mode = 1, .mission = mission};
    uint32_t map[] = {193, 1};
    Put32(mission + 0x14, 1);
    Put32(players + 0x84, 2);
    Put32(players + 0x88, 1);
    Put32(players + 0x2E0, 2);
    Put32(players + 0x3A8, 13);
    uint64_t other_peer = local.peer + 1;
    memcpy(players + 0x2C8, &other_peer, sizeof other_peer);
    memcpy(players + 0x2C8 + 0x38, &local.peer, sizeof local.peer);
    Put32(players + 0x2E0 + 0x38, 3);
    Put32(players + 0x3A8 + 0x20, 14);
    Put32(players + 0xD8, 1);
    Put32(descriptor + 8, 193);
    void* ptr = map;
    memcpy(players + 0xD0, &ptr, sizeof ptr);
    ptr = descriptor;
    memcpy(players + 0xE8, &ptr, sizeof ptr);
    memcpy(players + 0xE8 + 8, &ptr, sizeof ptr);
    slot_players = (uintptr_t)players;
    slot_mode = (uintptr_t)&mode;
    PutPointer(EXTRA_HUD, hud);
    PutPointer(EXTRA_OWNER, history);
    Put32(image + EXTRA_TABLE_LEA + 3, (uint32_t)(0x5000 - (EXTRA_TABLE_LEA + 7)));
    uint64_t eagle_payload = 1;
    HfStratagemSettings rows[] = {
        {.type = type, .stable_id = 1, .code_length = 6, .uses = 3, .delivery = 2, .package = 0x2947AFE42093062Full,
            .hud_type = HUD_SUPPORT},
        {.type = HF_STRATAGEM_ORBITAL_PRECISION_STRIKE, .stable_id = 2, .code_length = 3, .uses = UINT32_MAX, .delivery = 1},
        {.type = HF_STRATAGEM_EAGLE_AIRSTRIKE, .stable_id = 3, .code_length = 4, .uses = 2, .delivery = DELIVERY_EAGLE},
        {.type = HF_STRATAGEM_AG16_GATLING_SENTRY, .stable_id = 4, .code_length = 5, .uses = UINT32_MAX,
            .delivery = 2, .hud_type = HUD_DEFENSIVE},
        {.type = HF_STRATAGEM_EAGLE_500KG_BOMB, .stable_id = 5, .code_length = 5, .uses = 2, .delivery = DELIVERY_EAGLE,
            .package = 0x9BC33B7058A2BD5Aull, .payload = (uintptr_t)&eagle_payload, .payload_count = 1},
        {.type = HF_STRATAGEM_EAGLE_REARM, .stable_id = 6, .code_length = 4, .uses = UINT32_MAX, .delivery = DELIVERY_REARM},
        {.type = HF_STRATAGEM_EAGLE_STRAFING_RUN, .stable_id = 7, .code_length = 4, .uses = 4, .delivery = DELIVERY_EAGLE,
            .package = 0x2C26BC4C6592FA14ull},
    };
    uint64_t variant[] = {2, 0, 0, 102};
    ptr = variant;
    memcpy((unsigned char*)&rows[0] + 0x118, &ptr, sizeof ptr);
    Put32((unsigned char*)&rows[0] + 0x120, 1);
    for (size_t i = 0; i < sizeof rows / sizeof rows[0]; ++i)
        PutPointer(0x5000 + rows[i].type * sizeof(uintptr_t), rows + i);
    extra_native.available = SlotOwned;
    extra_native.packages = SlotPackages;
    extra_native.grant = SlotGrant;
    Pick(HF_ITEM_AR23_LIBERATOR, HF_STRATAGEM_ORBITAL_PRECISION_STRIKE);
    RefreshExtraOptions(&mod);
    SmrExtraChoice choices[4];
    CHECK(SmrExtraChoices(choices, 4) == 3);
    CHECK(choices[0].type == HF_STRATAGEM_EAGLE_500KG_BOMB && choices[0].category == HF_CATEGORY_OFFENSIVE);
    CHECK(choices[1].type == HF_STRATAGEM_EAGLE_AIRSTRIKE && choices[1].category == HF_CATEGORY_OFFENSIVE);
    CHECK(choices[2].type == type && choices[2].category == HF_CATEGORY_SUPPLY && !strcmp(choices[2].name, "MS-11 Solo Silo"));
    CheckExtraCatalogueMatches(choices, 3);

    SmrExtraBrowseChoice catalogue[8];
    int catalogue_ready = 0, found_orbital = 0;
    Put32(picker_menu, 0);
    RefreshExtraCatalogue(&mod);
    size_t catalogue_count = SmrExtraCatalogue(catalogue, 8, &catalogue_ready);
    CHECK(catalogue_ready == 1 && catalogue_count == 4);
    for (size_t i = 0; i < catalogue_count; ++i)
    {
        CHECK(catalogue[i].type != HF_STRATAGEM_AG16_GATLING_SENTRY &&
            catalogue[i].type != HF_STRATAGEM_EAGLE_STRAFING_RUN);
        if (catalogue[i].type == HF_STRATAGEM_ORBITAL_PRECISION_STRIKE) found_orbital = 1;
    }
    CHECK(found_orbital);
    CHECK(SmrExtraChoices(choices, 4) == 3);
    Put32(picker_menu, 11);

    rows[0].traits = rows[1].traits = HF_TRAIT_VEHICLE;
    RefreshExtraOptions(&mod);
    CHECK(SmrExtraChoices(choices, 4) == 2);
    CheckExtraCatalogueMatches(choices, 2);
    rows[0].traits = rows[1].traits = 0;
    RefreshExtraOptions(&mod);

    SetPickerSelection(NULL);
    RefreshExtraCatalogue(&mod);
    CHECK(!SmrExtraCatalogue(catalogue, 8, &catalogue_ready) && catalogue_ready < 0);
    SetPickerSelection(history + LOADOUT);
    Put32(manager + INVENTORY_STATUS, 0);
    RefreshExtraCatalogue(&mod);
    CHECK(!SmrExtraCatalogue(catalogue, 8, &catalogue_ready) && catalogue_ready < 0);
    Put32(manager + INVENTORY_STATUS, 2);

    OpenCheckout();
    CHECK(!SmrSelectUpgrade(&mod, SMR_UPGRADE_EXTRA_SLOT, 0));
    CHECK(!SmrSelectUpgrade(&mod, SMR_UPGRADE_EXTRA_SLOT, HF_STRATAGEM_EAGLE_REARM));
    session_role = HF_SESSION_HOST;
    CHECK(!SmrSelectUpgrade(&mod, SMR_UPGRADE_EXTRA_SLOT, HF_STRATAGEM_EAGLE_STRAFING_RUN));
    CHECK(SmrSelectUpgrade(&mod, SMR_UPGRADE_EXTRA_SLOT, type));
    CHECK(SmrSelectUpgrade(&mod, SMR_UPGRADE_NONE, 0));
    unsigned total, price[CURRENCY_COUNT];
    int pending;
    const size_t bomb = PriceIndex("Eagle 500kg Bomb");
    SmrItem item;
    /* Changing extras updates both the price and itemized charges, even before the next tick. */
    CHECK(SmrSelectUpgrade(&mod, SMR_UPGRADE_EXTRA_SLOT, type));
    CHECK(SmrCheckout(&total, price, &pending) == SMR_CHECKOUT_PURCHASE && total == 2000);
    CHECK(SmrSelectUpgrade(&mod, SMR_UPGRADE_EXTRA_SLOT, HF_STRATAGEM_EAGLE_500KG_BOMB));
    CHECK(SmrCheckout(&total, price, &pending) == SMR_CHECKOUT_PURCHASE && total == kLoadoutPrices[bomb].requisition);
    CHECK(SmrShopItem(bomb, &item) && item.selected && SmrShopItem(silo, &item) && !item.selected);
    CHECK(SmrSelectUpgrade(&mod, SMR_UPGRADE_NONE, 0) && !GearCheckout(&total, &pending) && !total);
    CHECK(SmrSelectUpgrade(&mod, SMR_UPGRADE_EXTRA_SLOT, type) && !wallet_writes);
    /* Prepaid native access leaves only the upgrade and restricted extra access due. */
    const uint32_t native_picks[] = {HF_STRATAGEM_ORBITAL_PRECISION_STRIKE, HF_STRATAGEM_EAGLE_AIRSTRIKE,
        HF_STRATAGEM_EAGLE_500KG_BOMB, HF_STRATAGEM_AG16_GATLING_SENTRY};
    Put32(history + LOADOUT + STRATAGEM_COUNT, 4);
    for (uint32_t i = 0; i < 4; ++i)
    {
        unsigned char* at = history + LOADOUT + STRATAGEM_SLOTS + i * STRATAGEM_STRIDE;
        memset(at, 0, STRATAGEM_STRIDE);
        Put32(at, native_picks[i]);
    }
    access[PriceIndex("Eagle 500kg Bomb")] = 1;
    access[PriceIndex("A/G-16 Gatling Sentry")] = 1;
    Tick();
    CHECK(SmrCheckout(&total, price, &pending) == SMR_CHECKOUT_PURCHASE && total == 2000 &&
        price[REQUISITION_SLIPS] == 2000 && price[FORGE_CREDITS] == 50 && !pending);
    CHECK(BuyCheckout());
    Tick();
    CHECK(!upgrade_purchased && !access[silo] && Amount(REQUISITION) == 10000 && Amount(credit_id) == 100);
    package_state = HF_PACKAGE_LOADING;
    CHECK(BuyCheckout());
    Tick();
    CHECK(SmrCheckoutComplete() && upgrade_purchased == SMR_UPGRADE_EXTRA_SLOT && access[silo] &&
        Amount(REQUISITION) == 6000 && Amount(credit_id) == 50);
    SmrFinishCheckout(0);
    CHECK(SmrDestroyer(&mod).extra == type);
    unsigned char saved_loadout[0x200];
    memcpy(saved_loadout, profile, sizeof saved_loadout);

    game_state = HF_STATE_MISSION;
    unsigned char* objective = history + LOADOUT + STRATAGEM_SLOTS + 4 * STRATAGEM_STRIDE;
    memset(objective, 0, STRATAGEM_STRIDE);
    Put32(objective, HF_STRATAGEM_ORBITAL_WALKING_BARRAGE);
    objective[offsetof(ExtraGrantEntry, mission_grant)] = 1;
    Put32(history + LOADOUT + STRATAGEM_COUNT, 5);
    MissionStart(&mod, NULL, NULL);
    ExtraSlotTick(&mod, 1);
    CHECK(!grant_calls && !upgraded_count);
    hud[EXTRA_HUD_READY] = 1;
    ExtraSlotTick(&mod, 1);
    ExtraSlotTick(&mod, 1);
    CHECK(!grant_calls && !upgraded_count); /* Only the variant package is still loading. */
    package_state = HF_PACKAGE_RESIDENT;
    session_role = HF_SESSION_JOINER;
    Put32(mission + 0x14, 0);
    ExtraSlotTick(&mod, 1);
    CHECK(grant_calls == 1 && deployed_access[silo] && upgraded_count == 6);
    ExtraGrantEntry deployed;
    memcpy(&deployed, objective + STRATAGEM_STRIDE, sizeof deployed);
    CHECK(deployed.type == type && deployed.uses == 3 && deployed.mission_grant);
    CHECK((float)orbital_cooldown == 110 && (float)support_cooldown == 88 && (float)rearm_cooldown == 132 &&
        barrage_cooldown == 50);
    ExtraSlotTick(&mod, 1);
    CHECK(grant_calls == 1 && !memcmp(profile, saved_loadout, sizeof saved_loadout));
    MissionEnd(&mod, NULL, NULL);
    CHECK(!upgraded_count && !extra_pick && !upgrade_purchased && !access[silo] && orbital_cooldown == 100 &&
        support_cooldown == 80 && rearm_cooldown == 120);

    upgrade_purchased = SMR_UPGRADE_EXTRA_SLOT;
    extra_pick = type;
    Put32(history + LOADOUT + STRATAGEM_COUNT, EXTRA_MISSION_LIMIT);
    ExtraSlotTick(&mod, 1);
    ExtraSlotTick(&mod, 1);
    MissionEnd(&mod, NULL, NULL);
    CHECK(grant_calls == 1 && extra_pick == type && upgrade_purchased == SMR_UPGRADE_EXTRA_SLOT);
    Put32(history + LOADOUT + STRATAGEM_COUNT, 1);
    refuse_grant = 1;
    ExtraSlotTick(&mod, 1);
    ExtraSlotTick(&mod, 1);
    ExtraSlotTick(&mod, 1);
    MissionEnd(&mod, NULL, NULL);
    CHECK(grant_calls == 2 && upgrade_purchased == SMR_UPGRADE_EXTRA_SLOT && !upgraded_count &&
        orbital_cooldown == 100 && support_cooldown == 80);
    upgrade_purchased = SMR_UPGRADE_NONE;
    extra_pick = 0;
    refuse_grant = 0;
    TestExtraEagle();
    upgrade_purchased = SMR_UPGRADE_NONE;
    TestModdedExtraSlot();

    const int previous_grants = grant_calls;
    memset(players, 0, sizeof players);
    Put32(players + offsetof(HfPlayerManager, count), 6);
    Put32(players + 0xD8, 1);
    ptr = map;
    memcpy(players + 0xD0, &ptr, sizeof ptr);
    SetFollowupPlayer(players, 0x878, 5, local.peer, descriptor, 193, 7);
    Put32(players + 0x2E0 + 5 * PLAYER_SLOT_PEER_STRIDE, 3);
    Put32(players + 0x890 + 5 * PLAYER_SLOT_PEER_STRIDE, 2);
    SetPlayerSignatures(1);
    compatibility_mod_present = compatibility_mod_loaded = 1;
    game_state = HF_STATE_MISSION;
    extra_deployment.peer = local.peer;
    Pick(HF_ITEM_AR23_LIBERATOR, HF_STRATAGEM_ORBITAL_PRECISION_STRIKE);
    ExtraContext context;
    CHECK(!ReadExtraContext(&mod, &context));
    Put32(players + 0x890 + 5 * PLAYER_SLOT_PEER_STRIDE, 3);
    CHECK(ReadExtraContext(&mod, &context) && context.player == 193 && context.count == 1);
    image[0x5408F7] ^= 1;
    CHECK(!ReadExtraContext(&mod, &context));
    image[0x5408F7] ^= 1;
    CHECK(ReadExtraContext(&mod, &context) && AppendExtra(&mod, &context, &rows[0]) == 1);
    uint32_t appended[MAX_STRATAGEMS], appended_count;
    CHECK(grant_calls == previous_grants + 1 &&
        ReadStratagems(&api, (uintptr_t)history + LOADOUT, appended, &appended_count) &&
        appended_count == 2 && appended[1] == type);
    SetPlayerSignatures(0);
    compatibility_mod_present = compatibility_mod_loaded = 0;
    extra_deployment.peer = 0;
    game_state = HF_STATE_SHIP;
    memset(&extra_native, 0, sizeof extra_native);
    api.load_package = NULL;
    for (size_t i = 0; i < sizeof rows / sizeof rows[0]; ++i)
        PutPointer(0x5000 + rows[i].type * sizeof(uintptr_t), NULL);
    ResetExchange();
    free(hud);
    puts("PASS extra slot: eligible picks and checkout, asset gate, single append, native limits, and mission cleanup");
}

static void TestExpandedCatalog(void)
{
    static const struct { uint32_t id; PriceKind kind; unsigned slot, price; const char* name; } expected[] = {
        {HF_ITEM_AR23P_LIBERATOR_PENETRATOR, PRICE_WEAPON, 0, 500, "AR-23P Liberator Penetrator"},
        {HF_ITEM_GP20_ULTIMATUM, PRICE_WEAPON, WEAPON_STRIDE, 500, "GP-20 Ultimatum"},
        {HF_ITEM_P40K_BOLT_PISTOL, PRICE_WEAPON, WEAPON_STRIDE, 500, "P/40-K Bolt Pistol"},
        {HF_ITEM_G40K_MELTA_MINE, PRICE_WEAPON, 2 * WEAPON_STRIDE, 500, "G/40-K Melta Mine"},
        {HF_ITEM_G48_GIGA_GRENADE, PRICE_WEAPON, 2 * WEAPON_STRIDE, 500, "G-48 Giga Grenade"},
        {HF_STRATAGEM_MS11_SOLO_SILO, PRICE_STRATAGEM, STRATAGEM_SLOTS, 2000, "MS-11 Solo Silo"},
        {HF_STRATAGEM_EAGLE_500KG_BOMB, PRICE_STRATAGEM, STRATAGEM_SLOTS, 500, "Eagle 500kg Bomb"},
        {HF_STRATAGEM_RS422_RAILGUN, PRICE_STRATAGEM, STRATAGEM_SLOTS, 500, "RS-422 Railgun"},
        {HF_STRATAGEM_ORBITAL_WALKING_BARRAGE, PRICE_STRATAGEM, STRATAGEM_SLOTS, 500, "Orbital Walking Barrage"},
        {HF_STRATAGEM_ORBITAL_LASER, PRICE_STRATAGEM, STRATAGEM_SLOTS, 500, "Orbital Laser"},
        {HF_STRATAGEM_ARC3_ARC_THROWER, PRICE_STRATAGEM, STRATAGEM_SLOTS, 500, "ARC-3 Arc Thrower"},
        {HF_ITEM_PLAS39_ACCELERATOR_RIFLE, PRICE_WEAPON, 0, 500, "PLAS-39 Accelerator Rifle"},
        {HF_ITEM_R6_DEADEYE, PRICE_WEAPON, 0, 500, "R-6 Deadeye"},
        {HF_ITEM_R63CS_DILIGENCE_COUNTER_SNIPER, PRICE_WEAPON, 0, 500, "R-63CS Diligence Counter Sniper"},
        {HF_ITEM_R72_CENSOR, PRICE_WEAPON, 0, 500, "R-72 Censor"},
        {HF_ITEM_R40K_HOTSHOT_MARKSMAN_RIFLE, PRICE_WEAPON, 0, 500, "R/40-K Hot-Shot Marksman Rifle"},
        {HF_ITEM_LAS5_SCYTHE, PRICE_WEAPON, 0, 500, "LAS-5 Scythe"},
        {HF_ITEM_AR59_SUPPRESSOR, PRICE_WEAPON, 0, 500, "AR-59 Suppressor"},
        {HF_ITEM_LAS17_DOUBLEEDGE_SICKLE, PRICE_WEAPON, 0, 500, "LAS-17 Double-Edge Sickle"},
        {HF_ITEM_P4_SENATOR, PRICE_WEAPON, WEAPON_STRIDE, 500, "P-4 Senator"},
        {HF_STRATAGEM_LAS98_LASER_CANNON, PRICE_STRATAGEM, STRATAGEM_SLOTS, 500, "LAS-98 Laser Cannon"},
        {HF_STRATAGEM_LAS99_QUASAR_CANNON, PRICE_STRATAGEM, STRATAGEM_SLOTS, 500, "LAS-99 Quasar Cannon"},
        {HF_STRATAGEM_M1000_MAXIGUN, PRICE_STRATAGEM, STRATAGEM_SLOTS, 500, "M-1000 Maxigun"},
        {HF_STRATAGEM_PLAS45_EPOCH, PRICE_STRATAGEM, STRATAGEM_SLOTS, 500, "PLAS-45 Epoch"},
        {HF_STRATAGEM_STAX3_W_A_S_P_LAUNCHER, PRICE_STRATAGEM, STRATAGEM_SLOTS, 500, "StA-X3 W.A.S.P. Launcher"},
        {HF_STRATAGEM_GL28_BELTFED_GRENADE_LAUNCHER, PRICE_STRATAGEM, STRATAGEM_SLOTS, 500, "GL-28 Belt-Fed Grenade Launcher"},
        {HF_STRATAGEM_RL77_AIRBURST_ROCKET_LAUNCHER, PRICE_STRATAGEM, STRATAGEM_SLOTS, 500, "RL-77 Airburst Rocket Launcher"},
        {HF_STRATAGEM_LIFT850_JUMP_PACK, PRICE_STRATAGEM, STRATAGEM_SLOTS, 500, "LIFT-850 Jump Pack"},
        {HF_STRATAGEM_LIFT860_HOVER_PACK, PRICE_STRATAGEM, STRATAGEM_SLOTS, 500, "LIFT-860 Hover Pack"},
        {HF_STRATAGEM_SH32_SHIELD_GENERATOR_PACK, PRICE_STRATAGEM, STRATAGEM_SLOTS, 500, "SH-32 Shield Generator Pack"},
        {HF_STRATAGEM_EAT411_LEVELLER, PRICE_STRATAGEM, STRATAGEM_SLOTS, 500, "EAT-411 Leveller"},
        {HF_STRATAGEM_EXO45_PATRIOT, PRICE_STRATAGEM, STRATAGEM_SLOTS, 500, "EXO-45 Patriot Exosuit"},
        {HF_STRATAGEM_EXO49_EMANCIPATOR_EXOSUIT, PRICE_STRATAGEM, STRATAGEM_SLOTS, 500, "EXO-49 Emancipator Exosuit"},
        {HF_STRATAGEM_EXO51_LUMBERER_EXOSUIT, PRICE_STRATAGEM, STRATAGEM_SLOTS, 500, "EXO-51 Lumberer Exosuit"},
        {HF_STRATAGEM_EXO55_BREAKTHROUGH_EXOSUIT, PRICE_STRATAGEM, STRATAGEM_SLOTS, 500, "EXO-55 Breakthrough Exosuit"},
        {HF_STRATAGEM_ORBITAL_380MM_BARRAGE, PRICE_STRATAGEM, STRATAGEM_SLOTS, 500, "Orbital 380mm HE Barrage"},
        {HF_STRATAGEM_ORBITAL_120MM_BARRAGE, PRICE_STRATAGEM, STRATAGEM_SLOTS, 500, "Orbital 120mm HE Barrage"},
        {HF_STRATAGEM_ORBITAL_NAPALM_BARRAGE, PRICE_STRATAGEM, STRATAGEM_SLOTS, 500, "Orbital Napalm Barrage"},
        {HF_STRATAGEM_ORBITAL_RAILCANNON_STRIKE, PRICE_STRATAGEM, STRATAGEM_SLOTS, 500, "Orbital Railcannon Strike"},
        {HF_STRATAGEM_AC8_AUTOCANNON, PRICE_STRATAGEM, STRATAGEM_SLOTS, 500, "AC-8 Autocannon"},
        {HF_STRATAGEM_AG16_GATLING_SENTRY, PRICE_STRATAGEM, STRATAGEM_SLOTS, 500, "A/G-16 Gatling Sentry"},
        {HF_STRATAGEM_APW1_ANTIMATERIEL_RIFLE, PRICE_STRATAGEM, STRATAGEM_SLOTS, 500, "APW-1 Anti-Materiel Rifle"},
        {HF_STRATAGEM_AXAR23_GUARD_DOG, PRICE_STRATAGEM, STRATAGEM_SLOTS, 500, "AX/AR-23 Guard Dog / gun"},
        {HF_STRATAGEM_GR8_RECOILLESS_RIFLE, PRICE_STRATAGEM, STRATAGEM_SLOTS, 500, "GR-8 Recoilless Rifle"},
        {HF_STRATAGEM_MLS4X_COMMANDO, PRICE_STRATAGEM, STRATAGEM_SLOTS, 500, "MLS-4X Commando"},
        {HF_STRATAGEM_B1_SUPPLY_PACK, PRICE_STRATAGEM, STRATAGEM_SLOTS, 500, "B-1 Supply Pack"},
        {HF_ITEM_R4_HYENA, PRICE_WEAPON, 0, 500, "R-4 Hyena"},
        {HF_STRATAGEM_AMLS4X_ROCKET_SENTRY, PRICE_STRATAGEM, STRATAGEM_SLOTS, 500, "A/MLS-4X Rocket Sentry"},
        {HF_STRATAGEM_AAC8_AUTOCANNON_SENTRY, PRICE_STRATAGEM, STRATAGEM_SLOTS, 500, "A/AC-8 Autocannon Sentry"},
        {HF_STRATAGEM_AM12_MORTAR_SENTRY, PRICE_STRATAGEM, STRATAGEM_SLOTS, 500, "A/M-12 Mortar Sentry"},
        {HF_STRATAGEM_EAT12_ANTITANK_EMPLACEMENT, PRICE_STRATAGEM, STRATAGEM_SLOTS, 500, "E/AT-12 Anti-Tank Emplacement"},
        {HF_STRATAGEM_HELLBOMB_BACKPACK, PRICE_STRATAGEM, STRATAGEM_SLOTS, 500, "B-100 Portable Hellbomb"},
        {HF_STRATAGEM_BMD_C4_PACK, PRICE_STRATAGEM, STRATAGEM_SLOTS, 500, "B/MD C4 Pack"},
        {HF_STRATAGEM_M103_SUPPLY_FRV, PRICE_STRATAGEM, STRATAGEM_SLOTS, 500, "M-103 Supply FRV"},
        {HF_STRATAGEM_TD220_BASTION_MK_XVI, PRICE_STRATAGEM, STRATAGEM_SLOTS, 500, "TD-220 Bastion MK XVI"},
        {HF_STRATAGEM_TD110_MAELSTROM, PRICE_STRATAGEM, STRATAGEM_SLOTS, 500, "TD-110 Maelstrom"},
        {HF_STRATAGEM_FAF14_SPEAR, PRICE_STRATAGEM, STRATAGEM_SLOTS, 500, "FAF-14 Spear"},
        {HF_STRATAGEM_MG206_HEAVY_MACHINE_GUN, PRICE_STRATAGEM, STRATAGEM_SLOTS, 500, "MG-206 Heavy Machine Gun"},
        {HF_STRATAGEM_40K_MELTAGUN, PRICE_STRATAGEM, STRATAGEM_SLOTS, 500, "40-K Meltagun"},
        {HF_STRATAGEM_GL21_GRENADE_LAUNCHER, PRICE_STRATAGEM, STRATAGEM_SLOTS, 500, "GL-21 Grenade Launcher"}
    };
    CHECK(PRICE_COUNT >= 62);
    for (size_t i = 0; i < sizeof expected / sizeof expected[0]; ++i)
    {
        size_t index = i + 2;
        CHECK(kLoadoutPrices[index].id == expected[i].id &&
            kLoadoutPrices[index].kind == expected[i].kind &&
            !strcmp(kLoadoutPrices[index].name, expected[i].name) &&
            kLoadoutPrices[index].requisition == expected[i].price);
        Pick(HF_ITEM_AR23_LIBERATOR, 0);
        Put32(history + LOADOUT + expected[i].slot, expected[i].id);
        if (expected[i].slot == STRATAGEM_SLOTS) Put32(history + LOADOUT + STRATAGEM_COUNT, 1);
        Tick();
        wallet_writes = 0;
        SmrItemSet selected = {0}, expected_selection = {0};
        SmrItemSetAdd(&expected_selection, index);
        unsigned total;
        int pending;
        CHECK(ReadEquippedItems(&mod, &selected, NULL, NULL) && SmrItemSetEqual(&selected, &expected_selection));
        RequestCheckout(&mod, (uintptr_t)PickerCard());
        CHECK(SmrTakeCheckoutRequest());
        CHECK(GearCheckout(&total, &pending) && total == expected[i].price && !pending);
        SmrItem item;
        CHECK(SmrShopItem(index, &item) && item.selected && item.price == expected[i].price);
        CHECK(BuyCheckout());
        Tick();
        CHECK(access[index] && saved_wallet == 5000 - expected[i].price &&
            Amount(REQUISITION) == 5000 - expected[i].price);
        CHECK(wallet_writes == 1 && SmrCheckoutComplete());
        CHECK(!GearCheckout(&total, &pending) && total == 0);
        SmrFinishCheckout(0);
        MissionStart(&mod, NULL, NULL);
        CHECK(deployed_access[index]);
        MissionEnd(&mod, NULL, NULL);
        CHECK(!access[index] && !deployed_access[index]);
        SetAmount(REQUISITION, 5000);
    }
    Pick(HF_ITEM_JAR5_DOMINATOR, HF_STRATAGEM_EAGLE_500KG_BOMB);
    Put32(history + LOADOUT + WEAPON_STRIDE, HF_ITEM_GP20_ULTIMATUM);
    Put32(history + LOADOUT + 2 * WEAPON_STRIDE, HF_ITEM_G48_GIGA_GRENADE);
    Put32(history + LOADOUT + STRATAGEM_COUNT, 4);
    Put32(history + LOADOUT + STRATAGEM_SLOTS + STRATAGEM_STRIDE, HF_STRATAGEM_RS422_RAILGUN);
    Put32(history + LOADOUT + STRATAGEM_SLOTS + 2 * STRATAGEM_STRIDE, HF_STRATAGEM_ORBITAL_WALKING_BARRAGE);
    Put32(history + LOADOUT + STRATAGEM_SLOTS + 3 * STRATAGEM_STRIDE, HF_STRATAGEM_ORBITAL_LASER);
    Tick();
    wallet_writes = 0;
    unsigned total;
    int pending;
    CHECK(GearCheckout(&total, &pending) && total == 3500 && !pending);
    OpenCheckout();
    CHECK(BuyCheckout());
    Tick();
    CHECK(saved_wallet == 1500 && Amount(REQUISITION) == 1500 && wallet_writes == 1);
    CHECK(!GearCheckout(&total, &pending) && total == 0);
    MissionStart(&mod, NULL, NULL);
    MissionEnd(&mod, NULL, NULL);
    for (size_t i = 0; i < PRICE_COUNT; ++i) CHECK(!access[i]);
    SmrFinishCheckout(0);
    SetAmount(REQUISITION, 5000);
    size_t jar = PriceIndex("JAR-5 Dominator");
    kLoadoutPrices[jar].requisition = 1375;
    Pick(HF_ITEM_JAR5_DOMINATOR, 0);
    Tick();
    wallet_writes = 0;
    CHECK(GearCheckout(&total, &pending) && total == 1375);
    OpenCheckout();
    CHECK(BuyCheckout());
    Tick();
    CHECK(access[jar] && saved_wallet == 3625 && Amount(REQUISITION) == 3625 && wallet_writes == 1);
    MissionStart(&mod, NULL, NULL);
    MissionEnd(&mod, NULL, NULL);
    SmrFinishCheckout(0);
    kLoadoutPrices[jar].requisition = 500;
    SetAmount(REQUISITION, 5000);
    Tick();
    wallet_writes = 0;
    printf("PASS expanded catalogue: all %u restrictions gate Ready, deduct once, grant access and expire; seven-item checkout costs 3500\n",
        (unsigned)PRICE_COUNT);
}

static void TestAdditionalEquipmentPrices(void)
{
    const struct { uint32_t id; unsigned slot; const char* name; } items[] = {
        {HF_ITEM_CQC2, WEAPON_STRIDE, "CQC-2 Saber"},
        {HF_ITEM_CQC5, WEAPON_STRIDE, "CQC-5 Combat Hatchet"},
        {HF_ITEM_CQC30, WEAPON_STRIDE, "CQC-30 Stun Baton"},
        {HF_ITEM_CQC42, WEAPON_STRIDE, "CQC-42 Machete"},
        {HF_ITEM_LAS58, WEAPON_STRIDE, "LAS-58 Talon"},
        {HF_ITEM_TED63, 2 * WEAPON_STRIDE, "TED-63 Dynamite"}
    };
    for (size_t i = 0; i < sizeof items / sizeof items[0]; ++i)
    {
        const size_t index = PriceIndex(items[i].name);
        CHECK(index < PRICE_COUNT);
        Pick(HF_ITEM_AR23_LIBERATOR, 0);
        Put32(history + LOADOUT + items[i].slot, items[i].id);
        SmrLoadoutQuote quote;
        CHECK(SmrQuoteLoadout(&mod, &quote) && quote.count == 0 && quote.total == 0);
        kLoadoutPrices[index].requisition = 250;
        CHECK(SmrQuoteLoadout(&mod, &quote) && quote.count == 1 && quote.total == 250 &&
            !strcmp(quote.items[0].name, items[i].name) && quote.items[0].due == 250);
        kLoadoutPrices[index].requisition = 0;
    }
    Pick(HF_ITEM_AR23_LIBERATOR, 0);
    puts("PASS additional equipment: free picks add no charge, and custom prices appear in checkout.");
}

static void TestModdedLoadoutItem(void)
{
    const size_t index = PRICE_COUNT + 2;
    const uint32_t weapon = UINT32_C(0xF0000001);
    CHECK(index < SMR_MAX_RESTRICTED_ITEMS);
    kLoadoutPrices[index] = (AccessItem){PRICE_WEAPON, weapon, "Rail Rifle", 750};
    loadout_price_keys[index] = "author.arsenal:rail_rifle";
    loadout_price_count = index + 1;
    SetAmount(REQUISITION, 5000);
    Pick(weapon, 0);
    Tick();

    SmrItemSet selected = {0}, expected = {0};
    SmrItemSetAdd(&expected, index);
    CHECK(ReadEquippedItems(&mod, &selected, NULL, NULL) && SmrItemSetEqual(&selected, &expected));
    SmrLoadoutQuote quote;
    CHECK(SmrQuoteLoadout(&mod, &quote) && quote.total == 750 && quote.count == 1 &&
        !strcmp(quote.items[0].name, "Rail Rifle") && quote.items[0].due == 750);
    RequestCheckout(&mod, (uintptr_t)PickerCard());
    CHECK(SmrTakeCheckoutRequest() && BuyCheckout());
    Tick();
    CHECK(access[index] && saved_wallet == 4250 && Amount(REQUISITION) == 4250);

    MissionStart(&mod, NULL, NULL);
    CHECK(deployed_access[index]);
    MissionEnd(&mod, NULL, NULL);
    CHECK(!access[index] && !deployed_access[index]);
    loadout_price_count = PRICE_COUNT;
    memset(&checkout_equipped, 0, sizeof checkout_equipped);
    memset(&ready_selection, 0, sizeof ready_selection);
    memset(&kLoadoutPrices[index], 0, sizeof kLoadoutPrices[index]);
    loadout_price_keys[index] = NULL;
    Pick(HF_ITEM_AR23_LIBERATOR, 0);
    SetAmount(REQUISITION, 5000);
    Tick();
    puts("PASS modded loadout: item beyond the built-in catalog quotes, charges, grants access and expires.");
}

static void TestWalletPersistence(void)
{
    ResetExchange();
    const uint32_t credits = kCurrencies[FORGE_CREDITS].id;
    const size_t silo = PriceIndex("MS-11 Solo Silo");
    const unsigned old_eruptor = kLoadoutPrices[0].requisition, old_silo = kLoadoutPrices[silo].requisition;
    kLoadoutPrices[0].requisition = kLoadoutPrices[silo].requisition = 30000;
    SetAmount(REQUISITION, 50000);
    Tick();
    CHECK(BuyItem(0));
    Tick();
    CHECK(saved_wallet == 20000 && access[0]);
    SmrFinishCheckout(0);
    game_state = HF_STATE_MISSION;
    MissionStart(&mod, NULL, NULL);
    Add((uintptr_t)manager, credits, 10, 0, NULL, 0);
    Tick();
    CHECK(saved_currency[FORGE_CREDITS] == 110);
    MissionEnd(&mod, NULL, NULL);
    game_state = HF_STATE_PREPARE_SHIP;
    Add((uintptr_t)manager, REQUISITION, 20000, 0, NULL, 0);
    Add((uintptr_t)manager, kCurrencies[1].id, 1000, 0, NULL, 0);
    Tick();
    CHECK(saved_wallet == 40000 && saved_currency[1] == 500);
    game_state = HF_STATE_SHIP;
    Tick();
    CHECK(BuyItem(silo));
    Tick();
    CHECK(saved_wallet == 10000 && access[silo]); /* 60,000 spent after a 50,000 starting balance. */
    const int before_reload = wallet_writes;
    Put32(manager + INVENTORY_STATUS, 0);
    Tick();
    SetAmount(REQUISITION, 50000); /* The backend never saw either purchase. */
    SetAmount(credits, 100);
    Put32(manager + INVENTORY_STATUS, 2);
    Tick();
    CHECK(Amount(REQUISITION) == 10000 && Amount(credits) == 110 && wallet_writes == before_reload);
    ledger_open = 0;
    ledger_manager = 0;
    ledger_wallet = (SmrWallet){0};
    SetAmount(REQUISITION, 50000);
    SetAmount(credits, 100);
    Tick();
    Tick();
    CHECK(Amount(REQUISITION) == 10000 && Amount(credits) == 110 && wallet_writes == before_reload);
    kLoadoutPrices[0].requisition = old_eruptor;
    kLoadoutPrices[silo].requisition = old_silo;
    puts("PASS wallet: 60,000 Req spent across a mission payout, Forge Credit pickup, sample cap, and restoration without replay");
}

static uint8_t* KillDescriptor(uint32_t entity)
{
    static uint64_t charger;
    charger = kEnemies[EnemyNamed("Charger")].resource;
    return entity == 11 ? (uint8_t*)&charger : NULL;
}
static void Kill(uint32_t victim, uint64_t creditor)
{
    HfKillEvent event = {.victim = victim, .creditor = creditor};
    EnemyKilled(&mod, &event, NULL);
}

static void TestKillRewardHookFallback(uint64_t titan)
{
    const HfFn_SendMissionEndTelemetry saved_detour = telemetry_detour, saved_original = send_mission_end;
    const int logs = telemetry_fallback_logs;
    for (int failure = 0; failure < 4; ++failure)
    {
        ResetExchange();
        telemetry_detour = NULL;
        send_mission_end = NULL;
        game_module_missing = failure == 0;
        api.hook = failure == 1 ? NULL : Hook;
        pins_match = failure != 2;
        telemetry_hook_refused = failure == 3;
        kill_rewards_ready = InitKillRewards(&mod, NULL);
        game_module_missing = telemetry_hook_refused = 0;
        api.hook = Hook;
        pins_match = 1;
        CHECK(kill_rewards_ready && !telemetry_detour && telemetry_fallback_logs == logs + failure + 1);

        game_state = HF_STATE_MISSION;
        MissionStart(&mod, NULL, NULL);
        EnemySpawned(&mod, &(HfSpawnEvent){.entity = 10, .resource = titan}, NULL);
        Kill(10, local.peer);
        MissionEnd(&mod, NULL, NULL);
        CHECK(kill_settled_waiting && !kill_reward_due && Amount(REQUISITION) == 10000);
        game_state = HF_STATE_SHIP;
        Tick();
        SmrKillSummary summary;
        SmrLastKillSummary(&summary);
        CHECK(summary.team_kills == 1 && summary.share == 500 && summary.earned == 500 &&
            summary.outcome == SMR_KILL_OUTCOME_UNKNOWN && Amount(REQUISITION) == 10500 &&
            saved_wallet == 10500 && wallet_writes == 1);
        Tick();
        CHECK(Amount(REQUISITION) == 10500 && wallet_writes == 1);
    }
    telemetry_detour = saved_detour;
    send_mission_end = saved_original;
    puts("PASS kill reward fallback: unavailable outcome hook pays full rewards once and logs the disabled reduction");
}

static void TestKillRewards(void)
{
    ResetExchange();
    const uintptr_t old_players = slot_players;
    unsigned char players[0x400] = {0};
    slot_players = (uintptr_t)players;
    entity_descriptor = KillDescriptor;
    const uint64_t titan = kEnemies[EnemyNamed("Bile Titan - Strider")].resource;
    const uint64_t stalker = kEnemies[EnemyNamed("Stalker")].resource;
    size_t plain = 0;
    while (enemy_value[plain] != SMR_KILL_DEFAULT_VALUE) ++plain;
    CHECK(kill_rewards_ready && telemetry_detour && EnemyIndex(0x1234) < 0);
    SmrKillSummary summary;

    game_state = HF_STATE_MISSION;
    MissionStart(&mod, NULL, NULL);
    SmrLastKillSummary(&summary);
    uint32_t previous_summary = summary.sequence;
    Put32(players + offsetof(HfPlayerManager, count), 2);
    Tick();
    Put32(players + offsetof(HfPlayerManager, count), 0); /* gone by mission end: the sampled count is used */
    EnemySpawned(&mod, &(HfSpawnEvent){.entity = 10, .resource = titan}, NULL);
    EnemySpawned(&mod, &(HfSpawnEvent){.entity = 12, .resource = kEnemies[plain].resource}, NULL);
    EnemySpawned(&mod, &(HfSpawnEvent){.entity = 13, .resource = stalker}, NULL);
    EnemySpawned(&mod, &(HfSpawnEvent){.entity = 14, .resource = 0x1234}, NULL);
    EnemySpawned(&mod, &(HfSpawnEvent){.entity = 15, .resource = titan}, NULL);
    Kill(10, local.peer);
    Kill(10, 456);         /* the same victim pays once */
    Kill(11, 456);         /* a teammate's Charger, identified by its descriptor */
    Kill(12, local.peer);  /* unlisted: the default value */
    Kill(13, local.peer);  /* valued 0 */
    Kill(14, local.peer);  /* not an enemy */
    Kill(15, 0);           /* nobody credited */
    CHECK(kill_count == 3);
    SmrKillNotice notice;
    SmrLastKill(&notice);
    /* The card's last kill was my unlisted one: 1 more for the team and for my bonus. */
    CHECK(notice.sequence == 3 && notice.base == 10000 && notice.before == 10325 && notice.after == 10327);
    MissionEnd(&mod, NULL, NULL);
    /* Team 601 split 2 ways is 301 (rounded up), plus 5% of my 501 = 26 (rounded up); due once on the ship. */
    CHECK(!kill_reward_due && kill_settled_waiting && !kill_count && Amount(REQUISITION) == 10000);
    SmrLastKillSummary(&summary);
    CHECK(summary.sequence == previous_summary);
    Kill(15, local.peer);  /* not in a mission */
    CHECK(!kill_count);
    MissionOutcome("partial");
    game_state = HF_STATE_SHIP;
    Tick();
    CHECK(!kill_reward_due && Amount(REQUISITION) == 10327 && saved_wallet == 10327 && wallet_writes == 1);
    SmrLastKillSummary(&summary);
    CHECK(summary.sequence && summary.sequence != previous_summary && summary.team_kills == 3 &&
        summary.own_kills == 2 && summary.players == 2 && summary.team == 601 && summary.mine == 501 &&
        summary.share == 301 && summary.bonus == 26 && summary.earned == 327 &&
        summary.outcome == SMR_KILL_OUTCOME_NORMAL);
    previous_summary = summary.sequence;

    /* An outcome sent after the mission state ends still applies: abandoning pays 20% of 500. */
    game_state = HF_STATE_MISSION;
    MissionStart(&mod, NULL, NULL);
    Put32(players + offsetof(HfPlayerManager, count), 1);
    EnemySpawned(&mod, &(HfSpawnEvent){.entity = 10, .resource = titan}, NULL);
    Kill(10, local.peer);
    MissionEnd(&mod, NULL, NULL);
    game_state = HF_STATE_PREPARE_SHIP;
    MissionOutcome("abandoned");
    CHECK(telemetry_sent == 2);
    SetAmount(REQUISITION, 49990);
    game_state = HF_STATE_SHIP;
    Tick();
    CHECK(!kill_reward_due && Amount(REQUISITION) == 50000 && saved_wallet == 50000 && !shop_failed);
    SmrLastKillSummary(&summary);
    CHECK(summary.sequence != previous_summary && summary.team_kills == 1 && summary.own_kills == 1 &&
        summary.players == 1 && summary.share == 500 && summary.bonus == 0 && summary.earned == 100 &&
        summary.outcome == SMR_KILL_OUTCOME_ABANDONED);
    previous_summary = summary.sequence;

    /* An outcome during the mission counts too; a mission that skips the ship settles when the next one starts. */
    game_state = HF_STATE_MISSION;
    MissionStart(&mod, NULL, NULL);
    EnemySpawned(&mod, &(HfSpawnEvent){.entity = 10, .resource = titan}, NULL);
    Kill(10, local.peer);
    MissionOutcome("host_abandoned");
    MissionEnd(&mod, NULL, NULL);
    game_state = HF_STATE_TITLE;
    Tick();
    CHECK(kill_settled_waiting && !kill_reward_due);
    game_state = HF_STATE_MISSION;
    MissionStart(&mod, NULL, NULL);
    SmrLastKillSummary(&summary);
    CHECK(kill_reward_due == 100 && summary.sequence != previous_summary &&
        summary.earned == 100 && summary.outcome == SMR_KILL_OUTCOME_ABANDONED);
    previous_summary = summary.sequence;
    MissionOutcome("disconnected");
    MissionEnd(&mod, NULL, NULL);
    game_state = HF_STATE_SHIP;
    Tick();
    SmrLastKillSummary(&summary);
    CHECK(summary.sequence != previous_summary && !summary.team_kills && !summary.own_kills &&
        !summary.team && !summary.mine && !summary.share && !summary.bonus && !summary.earned &&
        summary.outcome == SMR_KILL_OUTCOME_NORMAL && !kill_reward_due);

    const struct { const char* name; SmrKillOutcome outcome; } reduced[] = {
        {"failed", SMR_KILL_OUTCOME_FAILED}, {"left", SMR_KILL_OUTCOME_ABANDONED}
    };
    for (size_t i = 0; i < sizeof reduced / sizeof reduced[0]; ++i)
    {
        ResetExchange();
        game_state = HF_STATE_MISSION;
        MissionStart(&mod, NULL, NULL);
        EnemySpawned(&mod, &(HfSpawnEvent){.entity = 10, .resource = titan}, NULL);
        EnemySpawned(&mod, &(HfSpawnEvent){.entity = 12, .resource = kEnemies[plain].resource}, NULL);
        Kill(10, local.peer);
        Kill(12, local.peer);
        MissionEnd(&mod, NULL, NULL);
        game_state = HF_STATE_PREPARE_SHIP;
        MissionOutcome(reduced[i].name);
        Tick();
        CHECK(Amount(REQUISITION) == 10000 && wallet_writes == 0);
        game_state = HF_STATE_SHIP;
        Tick();
        SmrLastKillSummary(&summary);
        CHECK(summary.share == 501 && summary.earned == 100 && summary.outcome == reduced[i].outcome &&
            Amount(REQUISITION) == 10100 && saved_wallet == 10100 && wallet_writes == 1);
        Tick();
        CHECK(Amount(REQUISITION) == 10100 && wallet_writes == 1);
    }

    TestKillRewardHookFallback(titan);
    entity_descriptor = NULL;
    slot_players = old_players;
    ResetExchange();
    SetAmount(REQUISITION, 5000);
    Tick();
    wallet_writes = 0;
    puts("PASS kill rewards: unique enemy kills split across the team with a 5% contribution bonus, 20% when "
        "abandoned or failed, paid on the ship");
}

static void TestMissionRewards(void)
{
    const uintptr_t previous_mode = slot_mode;
    const uint32_t previous_role = session_role;
    HfHiveMindManager* timer = calloc(1, sizeof *timer);
    HfGameMode mode = {0};
    unsigned char mission[16] = {0}, director[16] = {0};
    CHECK(timer);
    mode.mode = 1;
    mode.mission = mission;
    slot_mode = (uintptr_t)&mode;
    Put32(mission + 8, 77);
    Put32(director + 8, 77);
    timer->timer_count = 1;
    timer->director = director;
    PutPointer(MISSION_TIMER_CELL, timer);
    const uint64_t titan = kEnemies[EnemyNamed("Bile Titan - Strider")].resource;
    const struct { const char* outcome; unsigned rate; float seconds; unsigned bonus; SmrKillOutcome expected; } cases[] = {
        {"success", 100, 750, 1250, SMR_KILL_OUTCOME_NORMAL},
        {"partial", 250, 30.5f, 127, SMR_KILL_OUTCOME_NORMAL},
        {"disconnected", 100, 60, 100, SMR_KILL_OUTCOME_NORMAL},
        {NULL, 100, 60, 100, SMR_KILL_OUTCOME_UNKNOWN},
        {"failed", 100, 600, 0, SMR_KILL_OUTCOME_FAILED},
        {"abandoned", 100, 600, 0, SMR_KILL_OUTCOME_ABANDONED},
        {"host_abandoned", 100, 600, 0, SMR_KILL_OUTCOME_ABANDONED},
        {"left", 100, 600, 0, SMR_KILL_OUTCOME_ABANDONED},
        {"success", 0, 600, 0, SMR_KILL_OUTCOME_NORMAL}
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; ++i)
    {
        ResetExchange();
        session_role = i == 0 ? HF_SESSION_HOST : i == 1 ? HF_SESSION_JOINER : HF_SESSION_SOLO;
        mission_time_rate = cases[i].rate;
        timer->countdown_left = cases[i].seconds;
        game_state = HF_STATE_MISSION;
        MissionStart(&mod, NULL, NULL);
        KillsTick(&mod);
        const int with_kill = i == 0 || (cases[i].outcome && !strcmp(cases[i].outcome, "failed"));
        if (with_kill)
        {
            EnemySpawned(&mod, &(HfSpawnEvent){.entity = 10, .resource = titan}, NULL);
            Kill(10, local.peer);
        }
        if (i == 0)
        {
            PutPointer(MISSION_TIMER_CELL, NULL);
            KillsTick(&mod);
            PutPointer(MISSION_TIMER_CELL, timer);
        }
        MissionEnd(&mod, NULL, NULL);
        if (cases[i].outcome) MissionOutcome(cases[i].outcome);
        game_state = HF_STATE_SHIP;
        Tick();
        SmrKillSummary summary;
        SmrLastKillSummary(&summary);
        const unsigned kills = with_kill ? (cases[i].expected == SMR_KILL_OUTCOME_FAILED ? 100 : 500) : 0;
        const unsigned total = kills + cases[i].bonus;
        CHECK(summary.outcome == cases[i].expected && summary.earned == kills && summary.time_bonus == cases[i].bonus);
        CHECK(Amount(REQUISITION) == 10000 + total && saved_wallet == 10000 + total &&
            wallet_writes == (total != 0));
        Tick();
        CHECK(Amount(REQUISITION) == 10000 + total && wallet_writes == (total != 0));
    }

    for (int invalid = 0; invalid < 9; ++invalid)
    {
        ResetExchange();
        mission_time_rate = 100;
        timer->timer_count = invalid == 1 ? 2 : 1;
        timer->countdown_left = invalid == 3 ? NAN : invalid == 4 ? INFINITY : invalid == 8 ? -1 : 600;
        timer->expired = invalid == 5 ? 2 : invalid == 7 ? 1 : 0;
        Put32(director + 8, invalid == 2 ? 78 : 77);
        PutPointer(MISSION_TIMER_CELL, invalid == 0 ? NULL : timer);
        game_state = HF_STATE_MISSION;
        MissionStart(&mod, NULL, NULL);
        if (invalid == 6) pins_match = 0;
        KillsTick(&mod);
        pins_match = 1;
        MissionEnd(&mod, NULL, NULL);
        MissionOutcome("success");
        game_state = HF_STATE_SHIP;
        Tick();
        SmrKillSummary summary;
        SmrLastKillSummary(&summary);
        CHECK(!summary.time_bonus && Amount(REQUISITION) == 10000 && !wallet_writes);
    }

    ResetExchange();
    timer->timer_count = 1;
    timer->countdown_left = 750;
    timer->expired = 0;
    Put32(director + 8, 77);
    PutPointer(MISSION_TIMER_CELL, timer);
    SetAmount(REQUISITION, 49990);
    Tick();
    wallet_writes = 0;
    game_state = HF_STATE_MISSION;
    MissionStart(&mod, NULL, NULL);
    KillsTick(&mod);
    EnemySpawned(&mod, &(HfSpawnEvent){.entity = 10, .resource = titan}, NULL);
    Kill(10, local.peer);
    MissionEnd(&mod, NULL, NULL);
    MissionOutcome("success");
    game_state = HF_STATE_SHIP;
    Tick();
    SmrKillSummary summary;
    SmrLastKillSummary(&summary);
    CHECK(summary.earned == 500 && summary.time_bonus == 1250 && Amount(REQUISITION) == 50000 &&
        saved_wallet == 50000 && wallet_writes == 1);
    Tick();
    CHECK(Amount(REQUISITION) == 50000 && wallet_writes == 1);

    ResetExchange();
    timer->countdown_left = 60;
    game_state = HF_STATE_MISSION;
    MissionStart(&mod, NULL, NULL);
    KillsTick(&mod);
    MissionEnd(&mod, NULL, NULL);
    MissionOutcome("success");
    game_state = HF_STATE_SHIP;
    Put32(manager + INVENTORY_STATUS, 0);
    Tick();
    CHECK(time_reward_due == 100 && !wallet_writes);
    Put32(manager + INVENTORY_STATUS, 2);
    Tick();
    CHECK(!time_reward_due && Amount(REQUISITION) == 10100 && saved_wallet == 10100 && wallet_writes == 1);
    Tick();
    CHECK(Amount(REQUISITION) == 10100 && wallet_writes == 1);

    kill_rewards_refused = 1;
    telemetry_detour = NULL;
    kill_rewards_ready = InitKillRewards(&mod, NULL);
    CHECK(!kill_rewards_ready && telemetry_detour);
    for (int failed = 0; failed < 2; ++failed)
    {
        ResetExchange();
        mission_time_rate = 100;
        timer->countdown_left = 60;
        game_state = HF_STATE_MISSION;
        MissionStart(&mod, NULL, NULL);
        KillsTick(&mod);
        MissionEnd(&mod, NULL, NULL);
        MissionOutcome(failed ? "failed" : "success");
        game_state = HF_STATE_SHIP;
        Tick();
        SmrLastKillSummary(&summary);
        CHECK(summary.time_bonus == (failed ? 0u : 100u) && Amount(REQUISITION) == (failed ? 10000u : 10100u));
    }
    kill_rewards_refused = 0;
    kill_rewards_ready = InitKillRewards(&mod, NULL);
    CHECK(kill_rewards_ready);
    PutPointer(MISSION_TIMER_CELL, NULL);
    slot_mode = previous_mode;
    session_role = previous_role;
    free(timer);
    mission_time_rate = fixture_mission_rate;
    ResetExchange();
    puts("PASS mission rewards: time, outcomes, invalid timers, caps, exactly-once payouts and independent kill config.");
}

static void TestInventoryLayouts(void)
{
    CHECK(LayoutMatches(&api, (uintptr_t)image) && inventory_layout == &kOriginalInventory);
    relocated_remove_pin = 1;
    CHECK(!LayoutMatches(&api, (uintptr_t)image) && inventory_layout == &kOriginalInventory);
    relocated_sort_pin = 1;
    CHECK(LayoutMatches(&api, (uintptr_t)image) && inventory_layout == &kMovedInventory);

    unsigned char* moved = VirtualAlloc(NULL, MOVED_INVENTORY_STATUS + 4, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    CHECK(moved);
    PutPointer(INVENTORY_CELL, moved);
    game_base = (uintptr_t)image;
    Put32(moved + MOVED_CATALOGUE_STATUS, 2);
    Put32(moved + MOVED_INVENTORY_STATUS, 2);
    Put32(moved + MOVED_INVENTORY_COUNT, 5001);
    unsigned char* record = moved + MOVED_INVENTORY_RECORDS + (size_t)5000 * INVENTORY_STRIDE;
    Put32(record + 4, REQUISITION);
    Put32(record + 0xB0, 1234);
    unsigned amount = 0;
    CHECK(Inventory(&api) == (uintptr_t)moved);
    CHECK(ItemRecord(&api, (uintptr_t)moved, REQUISITION, &amount) == (uintptr_t)record && amount == 1234);
    Put32(moved + MOVED_INVENTORY_STATUS, 0);
    CHECK(!Inventory(&api));
    Put32(moved + MOVED_INVENTORY_STATUS, 2);
    Put32(moved + MOVED_INVENTORY_COUNT, 40961);
    CHECK(!ItemRecord(&api, (uintptr_t)moved, UINT32_C(0x12345678), &amount));

    PutPointer(INVENTORY_CELL, manager);
    CHECK(VirtualFree(moved, 0, MEM_RELEASE));
    game_base = 0;
    relocated_remove_pin = relocated_sort_pin = 0;
    CHECK(LayoutMatches(&api, (uintptr_t)image) && inventory_layout == &kOriginalInventory);
    puts("PASS inventory layouts: original, relocated, mixed pins rejected, expanded records and status.");
}

static DWORD WINAPI WalletOffThread(void* unused)
{
    return (DWORD)smr_get_api_v1()->adjust_wallet(SMR_CURRENCY_REQUISITION, 1);
}

static void TestPublicWallet(void)
{
    ResetExchange();
    const SmrApiV1* public_api = smr_get_api_v1();
    CHECK(public_api->adjust_wallet(SMR_CURRENCY_REQUISITION, 250) == SMR_API_APPLIED);
    CHECK(saved_wallet == 10250 && Amount(REQUISITION) == 10250 && wallet_writes == 1);
    SmrCurrency item;
    CHECK(SmrCurrencyItem(REQUISITION_SLIPS, &item) && item.amount == 10250);

    HANDLE thread = CreateThread(NULL, 0, WalletOffThread, NULL, 0, NULL);
    DWORD status = 0;
    CHECK(thread && WaitForSingleObject(thread, 5000) == WAIT_OBJECT_0 &&
        GetExitCodeThread(thread, &status) && status == SMR_API_WRONG_THREAD);
    CloseHandle(thread);
    CHECK(public_api->adjust_wallet(SMR_CURRENCY_COMMON_SAMPLES, 401) == SMR_API_CAP_EXCEEDED);
    CHECK(public_api->adjust_wallet(SMR_CURRENCY_COMMON_SAMPLES, -101) == SMR_API_INSUFFICIENT_FUNDS);
    CHECK(public_api->adjust_wallet(SMR_CURRENCY_COMMON_SAMPLES, INT64_MIN) == SMR_API_INVALID_ARGUMENT);
    CHECK(wallet_writes == 1 && Amount(kCurrencies[COMMON_SAMPLES].id) == 100);

    game_state = HF_STATE_MISSION;
    CHECK(public_api->adjust_wallet(SMR_CURRENCY_COMMON_SAMPLES, -25) == SMR_API_APPLIED);
    CHECK(saved_currency[COMMON_SAMPLES] == 75 && Amount(kCurrencies[COMMON_SAMPLES].id) == 75);
    Put32(manager + INVENTORY_STATUS, 0);
    CHECK(public_api->adjust_wallet(SMR_CURRENCY_FORGE_CREDITS, 1) == SMR_API_NOT_READY && wallet_writes == 2);
    Put32(manager + INVENTORY_STATUS, 2);
    game_state = HF_STATE_SHIP;
    charge.state = CHARGE_QUEUED;
    CHECK(public_api->adjust_wallet(SMR_CURRENCY_REQUISITION, -1) == SMR_API_BUSY && wallet_writes == 2);
    charge.state = CHARGE_IDLE;
    wallet_refused = 1;
    CHECK(public_api->adjust_wallet(SMR_CURRENCY_REQUISITION, -1) == SMR_API_WALLET_FAILED);
    CHECK(shop_failed && saved_wallet == 10250 && wallet_writes == 3);
    CHECK(public_api->adjust_wallet(SMR_CURRENCY_REQUISITION, -1) == SMR_API_NOT_READY && wallet_writes == 3);
    puts("PASS public wallet: ship and mission adjustments, limits, thread and transaction guards, ledger failure");
}

static void TestPublicConfig(void)
{
    ResetExchange();
    const SmrApiV1* public_api = smr_get_api_v1();
    size_t charger = EnemyNamed("Charger");
    Pick(HF_ITEM_R36_ERUPTOR, 0);
    game_state = HF_STATE_MISSION;
    CHECK(public_api->set_exchange_rate(SMR_CURRENCY_COMMON_SAMPLES, 0) == SMR_API_INVALID_ARGUMENT);
    CHECK(public_api->set_kill_reward("Charger", SMR_KILL_MAX_VALUE + 1) == SMR_API_INVALID_ARGUMENT);
    CHECK(public_api->set_price("R-36 Eruptor", UINT32_MAX) == SMR_API_INVALID_ARGUMENT);
    CHECK(public_api->set_price("Missing weapon", 42) == SMR_API_UNKNOWN_KEY);
    CHECK(public_api->set_exchange_rate(SMR_CURRENCY_COMMON_SAMPLES, 25) == SMR_API_QUEUED);
    CHECK(public_api->set_kill_reward("Charger", 0) == SMR_API_QUEUED);
    CHECK(public_api->set_price("R-36 Eruptor", 42) == SMR_API_QUEUED);
    Tick();
    CHECK(exchange_points[COMMON_SAMPLES] == 50 && enemy_value[charger] == 100 && kLoadoutPrices[0].requisition == 750);

    game_state = HF_STATE_SHIP;
    OpenCheckout();
    ApplyPendingConfigs(&mod);
    CHECK(exchange_points[COMMON_SAMPLES] == 50 && enemy_value[charger] == 100 && kLoadoutPrices[0].requisition == 750);
    SmrFinishCheckout(0);
    Tick();
    unsigned debit, credit;
    SmrLoadoutQuote quote;
    CHECK(SmrExchangeQuote(COMMON_SAMPLES, RARE_SAMPLES, 1, &debit, &credit) && debit == 3 && credit == 1);
    CHECK(enemy_value[charger] == 0 && SmrQuoteLoadout(&mod, &quote) && quote.total == 42);

    SmrRequestConfigApply(&mod, "prices.json");
    SmrRequestConfigApply(&mod, "exchange-rates.json");
    SmrRequestConfigApply(&mod, "kill-rewards.json");
    Tick();
    CHECK(exchange_points[COMMON_SAMPLES] == 25 && enemy_value[charger] == 0 && kLoadoutPrices[0].requisition == 42);

    loadout_price_count = PRICE_COUNT + 1;
    loadout_price_keys[PRICE_COUNT] = "author.arsenal:rail_rifle";
    kLoadoutPrices[PRICE_COUNT] = (AccessItem){PRICE_WEAPON, UINT32_C(0xF0000001), "Rail Rifle", 750};
    modded_enemy_count = 1;
    modded_enemies[0] = (SmrModdedEnemy){UINT64_C(0x12345), "author.arsenal:brute", "Brute", 25};
    CHECK(public_api->set_price("author.arsenal:rail_rifle", 600) == SMR_API_QUEUED);
    CHECK(public_api->set_kill_reward("author.arsenal:brute", 10) == SMR_API_QUEUED);
    Tick();
    CHECK(kLoadoutPrices[PRICE_COUNT].requisition == 600 && modded_enemies[0].value == 10);
    modded_enemy_count = 0;
    loadout_price_count = PRICE_COUNT;
    fixture_mission_rate = 250;
    SmrRequestConfigApply(&mod, "mission-rewards.json");
    game_state = HF_STATE_MISSION;
    Tick();
    CHECK(mission_time_rate == 100);
    game_state = HF_STATE_SHIP;
    Tick();
    CHECK(mission_time_rate == 250);
    fixture_mission_rate = 100;
    SmrRequestConfigApply(&mod, "mission-rewards.json");
    Tick();
    CHECK(mission_time_rate == 100);
    puts("PASS public config: validated overrides wait for a safe ship update and survive saved-file reloads");
}

static struct FixtureRuleRow {
    uint32_t bytes;
    unsigned char data[HF_SHARE_VALUE_MAX];
} fixture_rules[HF_SHARE_ROWS];

static int SetFixtureRule(HfMod* mod, uint64_t key, const void* data, uint32_t bytes)
{
    CHECK(session_role != HF_SESSION_JOINER && key >= SMR_RULES_KEY && key - SMR_RULES_KEY < HF_SHARE_ROWS);
    struct FixtureRuleRow* row = &fixture_rules[key - SMR_RULES_KEY];
    row->bytes = bytes;
    if (bytes) memcpy(row->data, data, bytes);
    return 0;
}

static uint32_t GetFixtureRule(HfMod* mod, uint64_t key, void* data, uint32_t capacity)
{
    CHECK(key >= SMR_RULES_KEY && key - SMR_RULES_KEY < HF_SHARE_ROWS);
    const struct FixtureRuleRow* row = &fixture_rules[key - SMR_RULES_KEY];
    if (row->bytes) memcpy(data, row->data, capacity < row->bytes ? capacity : row->bytes);
    return row->bytes;
}

static void RuleFrame(void)
{
    rule_next_batch = 0;
    ApplyPendingConfigs(&mod);
}

static void TestHostConfig(void)
{
    ResetExchange();
    api.share_set = SetFixtureRule;
    api.share_get = GetFixtureRule;
    session_role = HF_SESSION_HOST;
    RuleFrame();
    CHECK(!fixture_rules[0].bytes);
    SmrSetHostConfigSharing(1);
    strcpy(local_config[CONFIG_PRICES], "123");
    strcpy(local_config[CONFIG_EXCHANGE], "25");
    strcpy(local_config[CONFIG_MISSION], "250");
    RuleFrame();
    CHECK(fixture_rules[0].bytes && fixture_rules[1].bytes);
    const struct FixtureRuleRow valid_header = fixture_rules[0];
    strcpy(local_config[CONFIG_PRICES], "750");
    strcpy(local_config[CONFIG_EXCHANGE], "50");
    strcpy(local_config[CONFIG_MISSION], "100");

    session_role = HF_SESSION_JOINER;
    game_state = HF_STATE_MISSION;
    RuleFrame();
    CHECK(exchange_points[COMMON_SAMPLES] == 50 && !SmrUsingHostConfig());
    game_state = HF_STATE_SHIP;
    struct FixtureRuleRow data = fixture_rules[1];
    fixture_rules[1].bytes = 0;
    RuleFrame();
    CHECK(exchange_points[COMMON_SAMPLES] == 50 && !SmrUsingHostConfig());
    fixture_rules[1] = data;
    RuleFrame();
    CHECK(exchange_points[COMMON_SAMPLES] == 25 && kLoadoutPrices[0].requisition == 123 &&
        mission_time_rate == 250 && SmrUsingHostConfig());
    CHECK(!strcmp(local_config[CONFIG_EXCHANGE], "50"));

    const char bad_rules[] = "999\0" "0\0" "{}\0" "{}\0" "{}\0" "{}\0" "{}\0" "100";
    const uint64_t header[] = {sizeof bad_rules, RuleHash(bad_rules, sizeof bad_rules)};
    session_role = HF_SESSION_HOST;
    SetFixtureRule(&mod, SMR_RULES_KEY, header, sizeof header);
    SetFixtureRule(&mod, SMR_RULES_KEY + 1, bad_rules, sizeof bad_rules);
    session_role = HF_SESSION_JOINER;
    RuleFrame();
    CHECK(exchange_points[COMMON_SAMPLES] == 25 && kLoadoutPrices[0].requisition == 123 && SmrUsingHostConfig());

    session_role = HF_SESSION_HOST;
    SmrSetHostConfigSharing(0);
    rule_published_rows = 1;
    StopPublishingRules(&mod);
    CHECK(!fixture_rules[0].bytes && !fixture_rules[1].bytes);
    session_role = HF_SESSION_JOINER;
    RuleFrame();
    CHECK(exchange_points[COMMON_SAMPLES] == 50 && kLoadoutPrices[0].requisition == 750 &&
        mission_time_rate == 100 && !SmrUsingHostConfig());

    fixture_rules[0] = valid_header;
    fixture_rules[1] = data;
    RuleFrame();
    CHECK(SmrUsingHostConfig());
    session_role = HF_SESSION_SOLO;
    RuleFrame();
    CHECK(exchange_points[COMMON_SAMPLES] == 50 && kLoadoutPrices[0].requisition == 750 && !SmrUsingHostConfig());
    api.share_set = NULL;
    api.share_get = NULL;
    puts("PASS host config: opt-in snapshots, safe application, rejected updates, and local restoration");
}

static unsigned railcannon_calls;
static ULONGLONG railcannon_now;
static uint32_t railcannon_avatar = 0x123;
static HfStratagemEvent railcannon_event = {.type = HF_STRATAGEM_ORBITAL_RAILCANNON_STRIKE, .position = {1, 2, 3}};
static HfStratagemSettings railcannon_row = {.type = HF_STRATAGEM_ORBITAL_RAILCANNON_STRIKE,
    .delivery = DELIVERY_ORBITAL, .payload = 1, .payload_count = 1};

static uint64_t FakeRailcannonActivation(void* native_manager, int32_t element, uint32_t thrower, const float* position,
    void* record, uint32_t type, uint64_t s7, uint64_t s8, uint64_t s9, uint64_t s10)
{
    CHECK(native_manager == manager && element == -1 && type == railcannon_event.type);
    CHECK(position[0] == (railcannon_calls ? 4 : 1) && position[1] == 2 && position[2] == 3);
    CHECK(((RailcannonRecord*)record)->avatar == railcannon_avatar);
    ((RailcannonRecord*)record)->spawn_kind = ORBITAL_SPAWN_RECORD;
    ++railcannon_calls;
    stratagem_callback(&mod, &railcannon_event, NULL);
    return 0;
}

static uintptr_t RailcannonFunction(HfMod* mod, const char* name)
{
    return !strcmp(name, "ActivateStratagemBeacon") ? (uintptr_t)FakeRailcannonActivation : 0;
}
static uint32_t RailcannonAvatar(HfMod* mod, uint32_t network)
{
    return network == 7 ? railcannon_avatar : network == 8 ? 0x456 : UINT32_MAX;
}
static ULONGLONG WINAPI RailcannonClock(void) { return railcannon_now; }

static void TestPlayerCompatibility(void)
{
    uint8_t players[0xA50] = {0}, descriptor[12] = {0};
    const uintptr_t previous_players = slot_players;
    const int previous_refusals = player_layout_unavailable_logs;
    slot_players = (uintptr_t)players;
    Put32(players + offsetof(HfPlayerManager, count), 4);
    SetFollowupPlayer(players, 0x2C8, 3, local.peer, descriptor, 0x101, 7);
    compatibility_mod_present = compatibility_mod_loaded = 1;
    SetPlayerSignatures(0);
    CHECK(FindPlayerLayout(&mod, (uintptr_t)image) == &kPlayerLayouts[0]);
    api.mods = NULL;
    CHECK(FindPlayerLayout(&mod, (uintptr_t)image) == &kPlayerLayouts[0]);
    api.mods = Mods;
    uint32_t avatar, version;
    CHECK(!ReadLocalFollowupAvatar(&mod, 0x101, &avatar, &version) && avatar == railcannon_avatar);
    Put32(players + offsetof(HfPlayerManager, count), 5);
    CHECK(ReadLocalFollowupAvatar(&mod, 0x101, &avatar, &version));

    SetPlayerSignatures(1);
    compatibility_mod_present = 0;
    CHECK(!FindPlayerLayout(&mod, (uintptr_t)image));
    compatibility_mod_present = 1;
    compatibility_mod_loaded = 0;
    CHECK(!FindPlayerLayout(&mod, (uintptr_t)image));
    compatibility_mod_loaded = 1;
    compatibility_mod_id = "fixture.unrelated";
    CHECK(!FindPlayerLayout(&mod, (uintptr_t)image));
    compatibility_mod_id = NULL;
    CHECK(!FindPlayerLayout(&mod, (uintptr_t)image));
    compatibility_mod_id = "cowboybingus.complex-operations";
    api.mods = NULL;
    CHECK(!FindPlayerLayout(&mod, (uintptr_t)image));
    api.mods = Mods;
    const uint32_t api_size = api.size;
    api.size = offsetof(HfApi, mods);
    CHECK(!FindPlayerLayout(&mod, (uintptr_t)image));
    api.size = api_size;
    CHECK(!FindPlayerLayout(&mod, 0));
    CHECK(player_layout_unavailable_logs == previous_refusals + 1);
    CHECK(FindPlayerLayout(&mod, (uintptr_t)image) == &kPlayerLayouts[1]);

    Put32(players + offsetof(HfPlayerManager, count), 8);
    SetFollowupPlayer(players, 0x878, 7, local.peer, descriptor, 0x101, 7);
    CHECK(!ReadLocalFollowupAvatar(&mod, 0x101, &avatar, &version) && avatar == railcannon_avatar);
    Put32(players + offsetof(HfPlayerManager, count), 9);
    CHECK(ReadLocalFollowupAvatar(&mod, 0x101, &avatar, &version));
    Put32(players + offsetof(HfPlayerManager, count), 8);

    static const unsigned changed[] = {
        0x5409CA, 0x5409D5, 0x62C733, 0x6094DF, 0x5408F7,
        0x540870, 0x54093E, 0x60CA9E, 0x60CBBD,
        0x62C727, 0x540951, 0xACC625, 0x62C755, 0x5408FF, 0xACC63C, 0xACC670
    };
    for (size_t i = 0; i < sizeof changed / sizeof changed[0]; ++i)
    {
        image[changed[i]] ^= 1;
        const char* reason = ReadLocalFollowupAvatar(&mod, 0x101, &avatar, &version);
        CHECK(reason && !strcmp(reason, "the player manager layout is not recognized"));
        image[changed[i]] ^= 1;
    }
    shadow_player_pin = (uintptr_t)image + 0x62C721;
    image[0x62C721] ^= 1;
    CHECK(api.code_matches(shadow_player_pin, "41 8B C0 44 8B 91 84 00 00 00"));
    CHECK(!FindPlayerLayout(&mod, (uintptr_t)image));
    image[0x62C721] ^= 1;
    image[0x62C727] ^= 1;
    CHECK(!FindPlayerLayout(&mod, (uintptr_t)image));
    image[0x62C727] ^= 1;
    shadow_player_pin = 0;
    unreadable_at = (uintptr_t)image + 0x62C721;
    CHECK(!FindPlayerLayout(&mod, (uintptr_t)image));
    unreadable_at = 0;
    CHECK(player_layout_unavailable_logs == previous_refusals + 2);
    CHECK(!ReadLocalFollowupAvatar(&mod, 0x101, &avatar, &version));
    SetPlayerSignatures(0);
    CHECK(ReadLocalFollowupAvatar(&mod, 0x101, &avatar, &version));
    SetPlayerSignatures(1);
    CHECK(!ReadLocalFollowupAvatar(&mod, 0x101, &avatar, &version));
    SetPlayerSignatures(0);
    compatibility_mod_present = compatibility_mod_loaded = 0;
    slot_players = previous_players;
    puts("PASS player compatibility: verified layouts, mod identity, all witnesses, capacity and late changes");
}

static unsigned eagle_fixture_attempt, eagle_fixture_valid_at;
static uint8_t EagleFixturePlan(void* manager, uint64_t resource, const float* origin, const float* target,
    const void* variant, float* start, uint8_t a, uint8_t b)
{
    float angle = (++eagle_fixture_attempt == eagle_fixture_valid_at ? 9 : 80) / eagle_degrees;
    start[0] = target[0] - 800 * cosf(angle);
    start[1] = target[1] - 800 * sinf(angle);
    start[2] = 1000;
    return 1;
}

static void TestEagleApproach(void)
{
    EagleApproachPlan previous = eagle_approach;
    eagle_approach = EagleFixturePlan;
    const EagleCall call = {.start = {-800, 0, 1000}, .approach_origin = {-10, 0, 0}};
    float target[3], start[3], turn;
    eagle_fixture_attempt = 0;
    eagle_fixture_valid_at = 2;
    CHECK(EaglePlanApproach(NULL, &call, 0, 5, 10 / eagle_degrees, target, start, &turn));
    CHECK(eagle_fixture_attempt == 2 && target[0] == 5 && fabsf(turn - 9) < 0.01f);
    eagle_fixture_attempt = eagle_fixture_valid_at = 0;
    CHECK(!EaglePlanApproach(NULL, &call, 0, 5, 10 / eagle_degrees, target, start, &turn));
    CHECK(eagle_fixture_attempt == 4);
    eagle_approach = previous;
}

static ULONGLONG eagle_fixture_now;
static unsigned eagle_fixture_activations, eagle_fixture_captures, eagle_fixture_followups;
static uint32_t eagle_fixture_credit;
static float eagle_fixture_distance, eagle_fixture_angle;

static ULONGLONG WINAPI EagleFixtureClock(void) { return eagle_fixture_now; }

static uint32_t EagleFixtureTargets(void* manager, uint64_t resource, const float* origin, const float* target,
    uint32_t* out, uint32_t capacity, const void* variant)
{
    out[0] = 42;
    return 1;
}

static uint8_t EagleFixtureApproach(void* manager, uint64_t resource, const float* origin, const float* target,
    const void* variant, float* start, uint8_t a, uint8_t b)
{
    if (!eagle_observing)
    {
        eagle_fixture_distance = hypotf(target[0], target[1]);
        eagle_fixture_angle = fabsf(atan2f(target[1] - origin[1], target[0] - origin[0]) * eagle_degrees);
    }
    start[0] = target[0] - 800;
    start[1] = target[1] - (eagle_observing ? 0 : 110);
    start[2] = target[2] + 1000;
    return 1;
}

static uint64_t EagleFixtureSpawn(void* manager, uint32_t entity, uint64_t resource, const uint8_t* info,
    uint64_t s5, uint64_t s6)
{
    return entity;
}

static uint64_t EagleFixtureActivate(void* manager, int32_t element, uint32_t thrower, const float* position,
    void* record, uint32_t type, uint64_t s7, uint64_t s8, uint64_t s9, uint64_t s10)
{
    ++eagle_fixture_activations;
    if (eagle_observing) ++eagle_fixture_captures;
    EagleContext* context = record;
    const uint64_t resource = EagleResource(&mod, type);
    EagleSpawn spawn = {.context = context};
    context->target_count = EagleObserveTargets(manager, resource, position, position, context->targets,
        EAGLE_TARGET_LIMIT, NULL);
    const float approach[] = {position[0] - 10, position[1], position[2]};
    CHECK(EagleObserveApproach(manager, resource, approach, position, NULL, spawn.pose + 12, 1, 1));
    return EagleObserveSpawn(manager, 0x800 + eagle_fixture_activations, resource, (const uint8_t*)&spawn, 0, 0);
}

static uint8_t* EagleFixtureDescriptor(uint32_t entity) { return NULL; }

static uint32_t* EagleFixtureRequest(uint32_t* entity, uint64_t resource, void* info)
{
    const EagleSpawn* spawn = info;
    CHECK(spawn->context->avatar == eagle_fixture_credit && spawn->context->credit == eagle_fixture_credit &&
        spawn->context->owner == eagle_fixture_credit);
    *entity = 0x900 + ++eagle_fixture_followups;
    return entity;
}

static void TestEagleFollowups(uint32_t type, int relocated)
{
    const uint32_t host_player = 0x111, joiner_player = 0x222;
    const uint64_t host_peer = local.peer, joiner_peer = host_peer + 1;
    const uint32_t peer_offset = relocated ? 0x878 : 0x2C8, host_slot = relocated ? 5 : 1;
    uint8_t players[0xA50] = {0}, host_descriptor[12] = {0}, joiner_descriptor[12] = {0};
    SetPlayerSignatures(relocated);
    compatibility_mod_present = compatibility_mod_loaded = relocated;
    Put32(players + offsetof(HfPlayerManager, count), host_slot + 1);
    SetFollowupPlayer(players, peer_offset, 0, joiner_peer, joiner_descriptor, joiner_player, 8);
    SetFollowupPlayer(players, peer_offset, host_slot, host_peer, host_descriptor, host_player, 7);
    CHECK(!eagle_pending_count);
    eagle_fixture_now = eagle_fixture_activations = eagle_fixture_captures = eagle_fixture_followups = 0;
    const uintptr_t previous_players = slot_players;
    slot_players = (uintptr_t)players;
    PutPointer(EAGLE_MANAGER_CELL, manager);
    eagle_mod = &mod;
    eagle_targets = EagleFixtureTargets;
    eagle_approach = EagleFixtureApproach;
    eagle_native_spawn = EagleFixtureSpawn;
    eagle_activate = EagleFixtureActivate;
    eagle_request = EagleFixtureRequest;
    eagle_describe = EagleFixtureDescriptor;
    eagle_clock = EagleFixtureClock;
    SmrStratagemTuning tuning = {.eagle_follow_up_distance_min = 8.5, .eagle_follow_up_distance_max = 10.5,
        .eagle_follow_up_angle_min_degrees = 13.5, .eagle_follow_up_angle_max_degrees = 15.5};
    size_t index = 0, other = 0;
    while (index < STRATAGEM_UPGRADE_COUNT && kStratagemUpgrades[index].type != type) ++index;
    while (other < STRATAGEM_UPGRADE_COUNT && (kStratagemUpgrades[other].type == type ||
        kStratagemUpgrades[other].first[SMR_TIER_SUPER] != SMR_STRAT_EAGLE_REPEAT)) ++other;
    CHECK(index < STRATAGEM_UPGRADE_COUNT && other < STRATAGEM_UPGRADE_COUNT);
    const unsigned geometry = (1u << SMR_STRAT_VALUE_DISTANCE_MIN) | (1u << SMR_STRAT_VALUE_DISTANCE_MAX) |
        (1u << SMR_STRAT_VALUE_ANGLE_MIN) | (1u << SMR_STRAT_VALUE_ANGLE_MAX);
    SmrStratagemOverrides* unrelated = &tuning.effects[other][SMR_STRAT_EAGLE_REPEAT];
    unrelated->values[SMR_STRAT_VALUE_DISTANCE_MIN] = unrelated->values[SMR_STRAT_VALUE_DISTANCE_MAX] = 99;
    unrelated->values[SMR_STRAT_VALUE_ANGLE_MIN] = unrelated->values[SMR_STRAT_VALUE_ANGLE_MAX] = 8;
    unrelated->set = geometry;
    const float position[3] = {0};
    EagleContext host = {.avatar = RailcannonAvatar(&mod, 7)};
    EagleContext joiner = {.avatar = RailcannonAvatar(&mod, 8)};

    session_role = HF_SESSION_HOST;
    EagleObserveActivation(manager, 0, joiner_player, position, &joiner, type, 0, 0, 0, 0);
    EagleObserveActivation(manager, 0, UINT32_MAX, position, &host, type, 0, 0, 0, 0);
    CHECK(eagle_fixture_activations == 2 && !eagle_fixture_captures && !eagle_pending_count);

    EagleObserveActivation(manager, 0, host_player, position, &host, type, 0, 0, 0, 0);
    CHECK(eagle_pending_count == 1);
    eagle_fixture_now += eagle_delay[type] - 1;
    EagleTick(&mod, &tuning);
    CHECK(!eagle_fixture_followups);
    ++eagle_fixture_now;
    eagle_fixture_credit = host.avatar;
    EagleTick(&mod, &tuning);
    CHECK(eagle_fixture_followups == 1 && !eagle_pending_count);
    CHECK(eagle_fixture_distance > 8.5f && eagle_fixture_distance < 10.5f &&
        eagle_fixture_angle > 13.5f && eagle_fixture_angle < 15.5f);

    session_role = HF_SESSION_JOINER;
    local.peer = joiner_peer;
    SmrStratagemOverrides* selected = &tuning.effects[index][SMR_STRAT_EAGLE_REPEAT];
    selected->values[SMR_STRAT_VALUE_DISTANCE_MIN] = selected->values[SMR_STRAT_VALUE_DISTANCE_MAX] = 7.25;
    selected->values[SMR_STRAT_VALUE_ANGLE_MIN] = selected->values[SMR_STRAT_VALUE_ANGLE_MAX] = 4.5;
    selected->set = geometry;
    EagleObserveActivation(manager, 0, host_player, position, &host, type, 0, 0, 0, 0);
    CHECK(eagle_fixture_captures == 1 && !eagle_pending_count);
    EagleObserveActivation(manager, 0, joiner_player, position, &joiner, type, 0, 0, 0, 0);
    CHECK(eagle_pending_count == 1);
    eagle_fixture_now += eagle_delay[type];
    eagle_fixture_credit = joiner.avatar;
    EagleTick(&mod, &tuning);
    CHECK(eagle_fixture_followups == 2 && !eagle_pending_count);
    CHECK(fabsf(eagle_fixture_distance - 7.25f) < 0.01f && fabsf(eagle_fixture_angle - 4.5f) < 0.01f);

    EagleObserveActivation(manager, 0, joiner_player, position, &joiner, type, 0, 0, 0, 0);
    CHECK(eagle_pending_count == 1);
    local.peer = host_peer;
    eagle_fixture_now += eagle_delay[type];
    EagleTick(&mod, &tuning);
    CHECK(eagle_fixture_followups == 2 && !eagle_pending_count);
    if (relocated)
    {
        session_role = HF_SESSION_HOST;
        image[0x62C733] ^= 1;
        EagleObserveActivation(manager, 0, host_player, position, &host, type, 0, 0, 0, 0);
        CHECK(!eagle_pending_count);
        image[0x62C733] ^= 1;
        EagleObserveActivation(manager, 0, host_player, position, &host, type, 0, 0, 0, 0);
        CHECK(eagle_pending_count == 1);
        image[0x62C733] ^= 1;
        eagle_fixture_now += eagle_delay[type];
        EagleTick(&mod, &tuning);
        CHECK(eagle_fixture_followups == 2 && !eagle_pending_count);
        image[0x62C733] ^= 1;
        EagleObserveActivation(manager, 0, host_player, position, &host, type, 0, 0, 0, 0);
        CHECK(eagle_pending_count == 1);
        eagle_fixture_now += eagle_delay[type];
        eagle_fixture_credit = host.avatar;
        EagleTick(&mod, &tuning);
        CHECK(eagle_fixture_followups == 3 && !eagle_pending_count);
    }
    slot_players = previous_players;
    eagle_clock = GetTickCount64;
    SetPlayerSignatures(0);
    compatibility_mod_present = compatibility_mod_loaded = 0;
}

static void TestEagleCheckout(uint32_t eagle)
{
    ResetExchange();
    const int strafing = eagle == HF_STRATAGEM_EAGLE_STRAFING_RUN;
    const uint32_t other = HF_STRATAGEM_EAGLE_500KG_BOMB;
    const char* name = strafing ? "Eagle Strafing Run" : "Eagle Airstrike";
    double* call_in = strafing ? &strafing_call_in : &eagle_call_in;
    double* uses = strafing ? &strafing_uses : &eagle_uses;
    uint64_t payload = UINT64_C(0x2EA01CB1676ACA29);
    HfStratagemSettings row = {.type = eagle, .delivery = DELIVERY_EAGLE, .payload = (uintptr_t)&payload, .payload_count = 1};
    Put32(image + EXTRA_TABLE_LEA + 3, (uint32_t)(0x5000 - (EXTRA_TABLE_LEA + 7)));
    PutPointer(0x5000 + eagle * sizeof(uintptr_t), &row);
    eagle_listening = 1;
    access[PriceIndex(name)] = 1;
    access[PriceIndex("Eagle 500kg Bomb")] = 1;
    Pick(HF_ITEM_AR23_LIBERATOR, eagle);
    Put32(history + LOADOUT + STRATAGEM_SLOTS + STRATAGEM_STRIDE, other);
    Put32(history + LOADOUT + STRATAGEM_COUNT, 2);
    unsigned char* eagle_left = history + LOADOUT + STRATAGEM_SLOTS + offsetof(ExtraGrantEntry, uses);
    Put32(eagle_left, 4);
    session_role = HF_SESSION_HOST;
    Tick();
    OpenCheckout();
    CHECK(!SmrSelectStratagem(&mod, other, SMR_TIER_SUPER, SMR_STRAT_EAGLE_REPEAT));
    CHECK(SmrSelectStratagem(&mod, eagle, SMR_TIER_SUPER, SMR_STRAT_EAGLE_REPEAT));
    CHECK(SmrSelectStratagem(&mod, eagle, SMR_TIER_ELITE, SMR_STRAT_EAGLE_USE));
    CHECK(BuyCheckout());
    row.payload_count = 0;
    Tick();
    CHECK(!wallet_writes && !SmrCheckoutComplete());
    row.payload_count = 1;
    session_role = HF_SESSION_JOINER;
    Tick();
    CHECK(BuyCheckout());
    Tick();
    CHECK(wallet_writes == 1 && Amount(kCurrencies[SUPER_SAMPLES].id) == 45);

    const HfStateEvent prep = {.from = HF_STATE_SHIP, .to = HF_STATE_PREPARE_MISSION};
    const HfStateEvent abort = {.from = HF_STATE_PREPARE_MISSION, .to = HF_STATE_SHIP};
    const double before = *call_in, other_before = second_eagle_call_in;
    game_state = HF_STATE_PREPARE_MISSION;
    UpgradeStateChanged(&mod, &prep, NULL);
    CHECK(eagle_delay[eagle] == 750 && !eagle_delay[other]);
    CHECK(*call_in == before + 2 && second_eagle_call_in == other_before && *uses == 4);
    game_state = HF_STATE_SHIP;
    UpgradeStateChanged(&mod, &abort, NULL);
    CHECK(!eagle_delay[eagle] && *call_in == before && StratagemPicksAny(&stratagem_purchased));
    upgrade_purchased = SMR_UPGRADE_EAGLE;
    game_state = HF_STATE_PREPARE_MISSION;
    UpgradeStateChanged(&mod, &prep, NULL);
    game_state = HF_STATE_MISSION;
    MissionStart(&mod, NULL, NULL);
    const double destroyer_extra = SmrGetUpgradeTuning(SMR_UPGRADE_EAGLE)->call_in_extra_seconds;
    CHECK(*call_in == before + destroyer_extra + 2 && second_eagle_call_in == other_before + destroyer_extra);
    CHECK(eagle_delay[eagle] == 750 && wallet_writes == 1 && *(uint32_t*)eagle_left == 5);
    TestEagleFollowups(eagle, 0);
    TestEagleFollowups(eagle, 1);
    game_state = HF_STATE_SHIP;
    MissionEnd(&mod, NULL, NULL);
    CHECK(!eagle_delay[eagle] && !StratagemPicksAny(&stratagem_purchased) && *call_in == before);
    PutPointer(0x5000 + eagle * sizeof(uintptr_t), NULL);
    eagle_listening = 0;
    ResetExchange();
    printf("PASS %s: co-op checkout, local throwers, correct credit, both layouts and mission consumption.\n", name);
}

static void TestRailcannon(int relocated)
{
    CHECK(stratagem_callback);
    ResetExchange();
    const uint32_t local_thrower = 0x101, remote_thrower = 0x202;
    const uint64_t local_peer = local.peer, remote_peer = local_peer + 1;
    const uint32_t peer_offset = relocated ? 0x878 : 0x2C8, local_slot = relocated ? 5 : 1;
    uint8_t players[0xA50] = {0}, remote_descriptor[12] = {0}, local_descriptor[12] = {0};
    SetPlayerSignatures(relocated);
    compatibility_mod_present = compatibility_mod_loaded = relocated;
    Put32(players + offsetof(HfPlayerManager, count), local_slot + 1);
    SetFollowupPlayer(players, peer_offset, 0, remote_peer, remote_descriptor, remote_thrower, 8);
    SetFollowupPlayer(players, peer_offset, local_slot, local_peer, local_descriptor, local_thrower, 7);
    CHECK(!railcannon_pending_count);
    railcannon_calls = 0;
    railcannon_now = 0;
    railcannon_avatar = 0x123;
    railcannon_event.position[0] = 1;
    railcannon_event.thrower = local_thrower;
    uintptr_t previous_players = slot_players;
    slot_players = (uintptr_t)players;
    PutPointer(RAILCANNON_MANAGER_CELL, manager);
    Put32(image + EXTRA_TABLE_LEA + 3, (uint32_t)(0x5000 - (EXTRA_TABLE_LEA + 7)));
    PutPointer(0x5000 + railcannon_row.type * sizeof(uintptr_t), &railcannon_row);
    railcannon_clock = RailcannonClock;
    const uint32_t railcannon = railcannon_row.type;
    const size_t railcannon_access = PriceIndex("Orbital Railcannon Strike");
    access[railcannon_access] = 1;
    Pick(HF_ITEM_AR23_LIBERATOR, railcannon);
    session_role = HF_SESSION_HOST;
    Tick();
    OpenCheckout();
    const SmrStratagemStatus status = SmrStratagems();
    CHECK(status.railcannon_available && status.count == 1);
    const unsigned delay = 3250;
    SmrStratagemOverrides* effect = &stratagem_tuning.effects[status.rows[0].config_index][SMR_STRAT_RAILCANNON_REPEAT];
    *effect = (SmrStratagemOverrides){{delay}, 1u << SMR_STRAT_VALUE_AMOUNT};
    CHECK(SmrSelectStratagem(&mod, railcannon, SMR_TIER_SUPER, SMR_STRAT_RAILCANNON_REPEAT) && BuyCheckout());
    railcannon_row.payload_count = 0;
    Tick();
    CHECK(!SmrCheckoutComplete() && !wallet_writes && Amount(kCurrencies[SUPER_SAMPLES].id) == 50);
    railcannon_row.payload_count = 1;
    session_role = HF_SESSION_JOINER;
    Tick();
    CHECK(SmrStratagems().railcannon_available);
    CHECK(BuyCheckout());
    Tick();
    CHECK(SmrCheckoutComplete() && wallet_writes == 1 && Amount(kCurrencies[SUPER_SAMPLES].id) == 45);

    const HfStateEvent prep = {.from = HF_STATE_SHIP, .to = HF_STATE_PREPARE_MISSION};
    const HfStateEvent abort = {.from = HF_STATE_PREPARE_MISSION, .to = HF_STATE_SHIP};
    game_state = HF_STATE_PREPARE_MISSION;
    UpgradeStateChanged(&mod, &prep, NULL);
    CHECK(!railcannon_delay_ms);
    UpgradeStateChanged(&mod, &abort, NULL);
    CHECK(StratagemPicksAny(&stratagem_purchased));
    Pick(HF_ITEM_AR23_LIBERATOR, 0);
    game_state = HF_STATE_MISSION;
    MissionStart(&mod, NULL, NULL);
    stratagem_callback(&mod, &railcannon_event, NULL);
    railcannon_now = 1000;
    Tick();
    CHECK(!railcannon_calls);
    game_state = HF_STATE_SHIP;
    MissionEnd(&mod, NULL, NULL);
    CHECK(StratagemPicksAny(&stratagem_purchased));

    Pick(HF_ITEM_AR23_LIBERATOR, railcannon);
    session_role = HF_SESSION_HOST;
    game_state = HF_STATE_MISSION;
    MissionStart(&mod, NULL, NULL);
    HfStratagemEvent other_event = railcannon_event;
    other_event.thrower = remote_thrower;
    stratagem_callback(&mod, &other_event, NULL);
    other_event.thrower = UINT32_MAX;
    stratagem_callback(&mod, &other_event, NULL);
    CHECK(!railcannon_pending_count);

    const ULONGLONG first_due = railcannon_now + delay;
    local.peer = remote_peer;
    stratagem_callback(&mod, &railcannon_event, NULL);
    CHECK(!railcannon_pending_count);
    local.peer = local_peer;
    stratagem_callback(&mod, &railcannon_event, NULL);
    railcannon_now = first_due - 1;
    Tick();
    CHECK(!railcannon_calls);
    railcannon_now = first_due;
    Tick();
    CHECK(railcannon_calls == 1);

    session_role = HF_SESSION_JOINER;
    railcannon_event.position[0] = 4;
    stratagem_callback(&mod, &railcannon_event, NULL);
    railcannon_event.position[0] = 999;
    railcannon_now += delay;
    Tick();
    CHECK(railcannon_calls == 2);
    railcannon_now += delay;
    Tick();
    CHECK(railcannon_calls == 2 && wallet_writes == 1);

    if (relocated)
    {
        stratagem_callback(&mod, &railcannon_event, NULL);
        CHECK(railcannon_pending_count == 1);
        image[0x6094DF] ^= 1;
        railcannon_now += delay;
        Tick();
        CHECK(!railcannon_pending_count && railcannon_calls == 2);
        image[0x6094DF] ^= 1;
    }
    stratagem_callback(&mod, &railcannon_event, NULL);
    local.peer = remote_peer;
    railcannon_now += delay;
    RailcannonTick(&mod);
    local.peer = local_peer;
    CHECK(!railcannon_pending_count && railcannon_calls == 2);

    stratagem_callback(&mod, &railcannon_event, NULL);
    ++railcannon_avatar;
    railcannon_now += delay;
    Tick();
    CHECK(railcannon_calls == 2);
    stratagem_callback(&mod, &railcannon_event, NULL);
    game_state = HF_STATE_SHIP;
    MissionEnd(&mod, NULL, NULL);
    CHECK(!StratagemPicksAny(&stratagem_purchased));
    game_state = HF_STATE_MISSION;
    MissionStart(&mod, NULL, NULL);
    railcannon_now += delay;
    Tick();
    stratagem_callback(&mod, &railcannon_event, NULL);
    railcannon_now += delay;
    Tick();
    CHECK(railcannon_calls == 2);
    MissionEnd(&mod, NULL, NULL);
    slot_players = previous_players;
    railcannon_clock = GetTickCount64;
    *effect = (SmrStratagemOverrides){0};
    SetPlayerSignatures(0);
    compatibility_mod_present = compatibility_mod_loaded = 0;
    ResetExchange();
    printf("PASS Railcannon (%s): local throwers, delayed calls, revalidation and mission cleanup.\n",
        relocated ? "Complex Operations" : "original");
}

typedef struct GatlingFixtureEnemy {
    GatlingDescriptor descriptor;
    uint8_t settings[0x2C];
    float position[3];
    int alive, valid;
} GatlingFixtureEnemy;
static GatlingFixtureEnemy gatling_enemies[4];
static GatlingDescriptor gatling_barrages[2];
static uint32_t gatling_indices[4], gatling_index_count, gatling_spawn_entity;
static float gatling_last_scatter, gatling_scatter_direction;
static int gatling_write_fail_after, gatling_chained_change;

static int GatlingFixtureWrite(uintptr_t at, const void* data, size_t size)
{
    if (!gatling_write_fail_after) return 1;
    if (gatling_write_fail_after > 0) --gatling_write_fail_after;
    memcpy((void*)at, data, size);
    return 0;
}

static uint8_t* GatlingFixtureDescriptor(uint32_t entity)
{
    for (size_t i = 0; i < 2; ++i)
        if (gatling_barrages[i].entity == entity) return (uint8_t*)&gatling_barrages[i];
    for (size_t i = 0; i < 4; ++i)
        if (gatling_enemies[i].descriptor.entity == entity) return (uint8_t*)&gatling_enemies[i].descriptor;
    return NULL;
}

static void* GatlingFixtureHealth(void* descriptor)
{
    for (size_t i = 0; i < 4; ++i)
        if (&gatling_enemies[i].descriptor == descriptor) return gatling_enemies[i].settings;
    return NULL;
}

static uint8_t GatlingFixtureValid(void* unused, uint32_t entity, void* info)
{
    for (size_t i = 0; i < 4; ++i)
        if (gatling_enemies[i].descriptor.entity == entity) return (uint8_t)gatling_enemies[i].valid;
    return 0;
}

static uint8_t GatlingFixtureAlive(uint32_t unit)
{
    for (size_t i = 0; i < 4; ++i)
        if (gatling_enemies[i].descriptor.unit == unit) return (uint8_t)gatling_enemies[i].alive;
    return 0;
}

static const float* GatlingFixturePosition(uint32_t unit, int32_t node)
{
    CHECK(node == 0);
    for (size_t i = 0; i < 4; ++i)
        if (gatling_enemies[i].descriptor.unit == unit) return gatling_enemies[i].position;
    return NULL;
}

static uint32_t GatlingFixtureSearch(uint32_t radius, uint32_t* indices, uint32_t capacity,
    const float* center, float distance, uint32_t factions, uint32_t exclude, const void* cone)
{
    CHECK(radius == 35 && distance == 35 && capacity == GATLING_FACTION_LIMIT &&
        !center[0] && !center[1] && !center[2] && factions == UINT32_C(0xFFFFFFDE) && !exclude && !cone);
    memcpy(indices, gatling_indices, gatling_index_count * sizeof *indices);
    return gatling_index_count;
}

static float* GatlingFixtureAim(void* barrage, float* out, uint32_t index, float scatter)
{
    uintptr_t records;
    memcpy(&records, (uint8_t*)barrage + 0x58, sizeof records);
    uint8_t* record = (uint8_t*)records + index * GATLING_RECORD_STRIDE;
    float center[3];
    uint64_t seed;
    memcpy(center, record + GATLING_RECORD_AIM, sizeof center);
    memcpy(&seed, record + 0x20, sizeof seed);
    ++seed;
    memcpy(record + 0x20, &seed, sizeof seed);
    gatling_last_scatter = scatter;
    out[0] = center[0] + gatling_scatter_direction * scatter * 0.5f;
    out[1] = center[1] - gatling_scatter_direction * scatter * 0.25f;
    out[2] = center[2];
    if (gatling_chained_change)
    {
        const float changed[3] = {-7, -8, -9};
        memcpy(record + GATLING_RECORD_AIM, changed, sizeof changed);
    }
    return out;
}

static uint64_t GatlingFixtureSpawn(void* native, uint32_t entity, uint64_t resource, const uint8_t* info,
    uint64_t s5, uint64_t s6)
{
    return 73;
}

static uint64_t GatlingFixtureActivate(void* native, int32_t element, uint32_t thrower, const float* position,
    void* record, uint32_t type, uint64_t s7, uint64_t s8, uint64_t s9, uint64_t s10)
{
    const uint8_t authority = 1;
    CHECK(GatlingObserveSpawn(native, gatling_spawn_entity, kGatlingPayload, &authority, 0, 0) == 73);
    return 91;
}

static void TestGatlingChaff(void)
{
    ResetExchange();
    HfClock clock = {.now = 1000000};
    fixture_clock = &clock;
    const uint32_t type = HF_STRATAGEM_ORBITAL_GATLING_BARRAGE, local_thrower = 0x101;
    uint8_t engine[0x20] = {0}, scene[0x728] = {0}, players[0xA50] = {0}, player[12] = {0};
    uint8_t barrage[0x60] = {0}, records[2 * GATLING_RECORD_STRIDE] = {0};
    uint8_t* factions = calloc(1, GATLING_FACTION_ENTRIES + 4 * 8);
    CHECK(factions);
    uintptr_t ptr = (uintptr_t)scene;
    memcpy(engine + 0x18, &ptr, sizeof ptr);
    ptr = (uintptr_t)GatlingFixturePosition;
    memcpy(scene + 0x88, &ptr, sizeof ptr);
    ptr = (uintptr_t)GatlingFixtureAlive;
    memcpy(scene + 0x720, &ptr, sizeof ptr);
    PutPointer(GATLING_ENGINE_API, engine);
    PutPointer(GATLING_FACTIONS, factions);
    uint64_t payload = kGatlingPayload;
    HfStratagemSettings row = {.type = type, .delivery = DELIVERY_BARRAGE,
        .payload = (uintptr_t)&payload, .payload_count = 1};
    Put32(image + EXTRA_TABLE_LEA + 3, (uint32_t)(0x5000 - (EXTRA_TABLE_LEA + 7)));
    PutPointer(0x5000 + type * sizeof(uintptr_t), &row);
    SetPlayerSignatures(0);
    Put32(players + offsetof(HfPlayerManager, count), 1);
    SetFollowupPlayer(players, 0x2C8, 0, local.peer, player, local_thrower, 7);
    const uintptr_t previous_players = slot_players;
    slot_players = (uintptr_t)players;
    gatling_mod = &mod;
    gatling_aim = GatlingFixtureAim;
    gatling_search = GatlingFixtureSearch;
    gatling_descriptor = GatlingFixtureDescriptor;
    gatling_valid_target = GatlingFixtureValid;
    gatling_health_settings = GatlingFixtureHealth;
    gatling_alive = GatlingFixtureAlive;
    gatling_position = GatlingFixturePosition;
    gatling_activate = GatlingFixtureActivate;
    gatling_spawn = GatlingFixtureSpawn;
    int (*previous_write)(uintptr_t, const void*, size_t) = api.write;
    api.write = GatlingFixtureWrite;
    gatling_write_fail_after = -1;
    gatling_scatter_direction = 1;
    gatling_chained_change = 0;
    gatling_listening = 0;
    access[PriceIndex("Orbital Gatling Barrage")] = 1;
    Pick(HF_ITEM_AR23_LIBERATOR, type);
    Tick();
    OpenCheckout();
    SmrSavedStratagemPick pick = {type, SMR_TIER_SUPER, SMR_STRAT_GATLING_CHAFF};
    SmrSavedUpgrades saved = {.stratagems = &pick, .stratagem_count = 1};
    unsigned skipped, gear, price[CURRENCY_COUNT];
    int pending;
    CHECK(!SmrStratagems().gatling_chaff_available &&
        !SmrSelectStratagem(&mod, type, SMR_TIER_SUPER, SMR_STRAT_GATLING_CHAFF));
    CHECK(SmrApplyUpgradeLoadout(&mod, &saved, &skipped) && skipped == 1);
    gatling_listening = 1;
    fixture_clock = NULL;
    Tick();
    CHECK(!SmrStratagems().gatling_chaff_available);
    fixture_clock = &clock;
    Tick();
    CHECK(SmrStratagems().gatling_chaff_available &&
        SmrSelectStratagem(&mod, type, SMR_TIER_SUPER, SMR_STRAT_GATLING_CHAFF));
    CHECK(SmrCheckout(&gear, price, &pending) == SMR_CHECKOUT_PURCHASE &&
        !gear && !pending && price[SUPER_SAMPLES] == 5);
    gatling_listening = 0;
    CHECK(BuyCheckout());
    Tick();
    CHECK(!wallet_writes && Amount(kCurrencies[SUPER_SAMPLES].id) == 50 && !StratagemPicksAny(&stratagem_purchased));
    gatling_listening = 1;
    Tick();
    unavailable_field = &kCooldown;
    CHECK(BuyCheckout());
    Tick();
    CHECK(!wallet_writes && Amount(kCurrencies[SUPER_SAMPLES].id) == 50 && !StratagemPicksAny(&stratagem_purchased));
    unavailable_field = NULL;
    Tick();
    const SmrStratagemStatus status = SmrStratagems();
    const float default_speed = (float)SmrStratagemEffectValue(&stratagem_tuning, status.rows[0].config_index,
        SMR_STRAT_GATLING_CHAFF, SMR_STRAT_VALUE_TRACKING_SPEED);
    CHECK(default_speed == 20 && SmrStratagemEffectValue(&stratagem_tuning, status.rows[0].config_index,
        SMR_STRAT_GATLING_CHAFF, SMR_STRAT_VALUE_COOLDOWN) == 20);
    SmrStratagemOverrides* chaff = &stratagem_tuning.effects[status.rows[0].config_index][SMR_STRAT_GATLING_CHAFF];
    *chaff = (SmrStratagemOverrides){.values = {[SMR_STRAT_VALUE_TRACKING_SPEED] = 10},
        .set = 1u << SMR_STRAT_VALUE_TRACKING_SPEED};
    CHECK(BuyCheckout());
    Tick();
    CHECK(SmrCheckoutComplete() && Amount(kCurrencies[SUPER_SAMPLES].id) == 45);

    gatling_barrages[0] = (GatlingDescriptor){.resource = kGatlingPayload, .entity = 4001, .network = 0x7FFF, .flags = 1};
    gatling_barrages[1] = (GatlingDescriptor){.resource = kGatlingPayload, .entity = 4002, .network = 0x7FFF, .flags = 1};
    uintptr_t descriptor_addresses[] = {(uintptr_t)&gatling_barrages[0], (uintptr_t)&gatling_barrages[1]};
    Put32(barrage + 0x20, 2);
    ptr = (uintptr_t)descriptor_addresses; memcpy(barrage + 0x48, &ptr, sizeof ptr);
    ptr = (uintptr_t)records; memcpy(barrage + 0x58, &ptr, sizeof ptr);
    const float native_center[3] = {100, 200, 300};
    memcpy(records + GATLING_RECORD_AIM, native_center, sizeof native_center);
    memcpy(records + GATLING_RECORD_STRIDE + GATLING_RECORD_AIM, native_center, sizeof native_center);
    const uint32_t sizes[] = {2, 0, 0, 1};
    const float distances[] = {3, 35, 36, 2};
    for (size_t i = 0; i < 4; ++i)
    {
        gatling_enemies[i] = (GatlingFixtureEnemy){
            .descriptor = {.resource = kEnemies[0].resource, .entity = (uint32_t)(5000 + i), .unit = (uint32_t)(6000 + i)},
            .position = {distances[i], 0, 0}, .alive = 1, .valid = 1};
        Put32(gatling_enemies[i].settings + 0x28, sizes[i]);
        Put32(factions + GATLING_FACTION_ENTRIES + i * 8, gatling_enemies[i].descriptor.entity);
        Put32(factions + GATLING_FACTION_ENTRIES + i * 8 + 4, 2);
        gatling_indices[i] = (uint32_t)i;
    }
    gatling_enemies[1].position[0] = 0;
    gatling_enemies[1].position[1] = 21;
    gatling_enemies[1].position[2] = 28;
    gatling_index_count = 4;
    const HfStateEvent prepare = {.from = HF_STATE_SHIP, .to = HF_STATE_PREPARE_MISSION};
    game_state = HF_STATE_PREPARE_MISSION;
    UpgradeStateChanged(&mod, &prepare, NULL);
    CHECK(!GatlingEnabled() && gatling_cooldown == 50);
    game_state = HF_STATE_MISSION;
    MissionStart(&mod, NULL, NULL);
    CHECK(GatlingEnabled() && gatling_radius == 35 && gatling_speed == 10 && fabs(gatling_cooldown - 60) < 0.0001);
    const float beacon[3] = {0, 0, 0};
    float tracked_beacon[3], radius, out[3];
    int heavy;
    GatlingTarget light_target, heavy_target;
    CHECK(GatlingChoose(beacon, 35, 0, &light_target) && light_target.size == 0);
    CHECK(GatlingChoose(beacon, 35, 1, &heavy_target) && heavy_target.size == 2);
    gatling_spawn_entity = gatling_barrages[0].entity;
    CHECK(GatlingObserveActivation(manager, 0, 0x202, beacon, &row, type, 0, 0, 0, 0) == 91 &&
        !GatlingTracked(gatling_barrages[0].entity, 0x7FFF, tracked_beacon, &radius, &heavy));
    CHECK(GatlingObserveActivation(manager, 0, local_thrower, beacon, &row, type, 0, 0, 0, 0) == 91 &&
        GatlingTracked(gatling_barrages[0].entity, 0x7FFF, tracked_beacon, &radius, &heavy) && !heavy);
    gatling_spawn_entity = gatling_barrages[1].entity;
    CHECK(GatlingObserveActivation(manager, 0, local_thrower, beacon, &row,
        HF_STRATAGEM_ORBITAL_PRECISION_STRIKE, 0, 0, 0, 0) == 91 &&
        !GatlingTracked(gatling_barrages[1].entity, 0x7FFF, tracked_beacon, &radius, &heavy));
    CHECK(GatlingAim(barrage, out, 1, 7) == out && out[0] == 103.5f && gatling_last_scatter == 7);
    CHECK(GatlingAim(barrage, out, 0, 7) == out && out[0] == 3.5f && out[1] == 19.25f && out[2] == 28 &&
        gatling_last_scatter == 7);
    CHECK(!memcmp(records + GATLING_RECORD_AIM, native_center, sizeof native_center));
    gatling_scatter_direction = -1;
    CHECK(GatlingAim(barrage, out, 0, 7) == out && out[0] == -3.5f && out[1] == 22.75f && out[2] == 28);
    CHECK(GatlingAim(barrage, out, 0, 0) == out && out[0] == 0 && out[1] == 21 && out[2] == 28 &&
        gatling_last_scatter == 0 && !memcmp(records + GATLING_RECORD_AIM, native_center, sizeof native_center));
    uint64_t seed;
    memcpy(&seed, records + 0x20, sizeof seed);
    CHECK(seed == 3);
    gatling_scatter_direction = 1;
    gatling_enemies[1].position[0] = 35.01f;
    gatling_enemies[1].position[1] = gatling_enemies[1].position[2] = 0;
    clock.now += 6000000;
    CHECK(GatlingAim(barrage, out, 0, 7) == out && out[0] == 5.5f && gatling_last_scatter == 7);
    gatling_enemies[3].valid = 0;
    clock.now += 6000000;
    CHECK(GatlingAim(barrage, out, 0, 7) == out && out[0] == 6.5f);
    gatling_enemies[1].position[0] = 20;
    gatling_enemies[2].position[0] = 1;
    clock.now += 6000000;
    CHECK(GatlingAim(barrage, out, 0, 7) == out && out[0] == 4.5f);
    gatling_enemies[1].alive = gatling_enemies[2].alive = gatling_enemies[0].valid = 0;
    CHECK(GatlingAim(barrage, out, 0, 7) == out && out[0] == 103.5f && gatling_last_scatter == 7);
    gatling_enemies[0].valid = 1;
    Put32(factions + GATLING_FACTION_ENTRIES + 4, 1);
    CHECK(GatlingAim(barrage, out, 0, 7) == out && out[0] == 103.5f && gatling_last_scatter == 7);
    Put32(factions + GATLING_FACTION_ENTRIES + 4, 2);
    gatling_enemies[0].descriptor.resource = UINT64_C(0xDEADBEEF);
    CHECK(GatlingAim(barrage, out, 0, 7) == out && out[0] == 103.5f && gatling_last_scatter == 7);
    gatling_enemies[0].descriptor.resource = kEnemies[0].resource;
    gatling_indices[0] = GATLING_FACTION_LIMIT;
    CHECK(GatlingAim(barrage, out, 0, 7) == out && out[0] == 103.5f && gatling_last_scatter == 7);
    gatling_indices[0] = 0;
    CHECK(GatlingAim(barrage, out, 0, 0) == out && out[0] == 3);
    gatling_enemies[0].position[0] = 23;
    clock.now += 500000;
    CHECK(GatlingAim(barrage, out, 0, 0) == out && out[0] == 8);
    CHECK(GatlingAim(barrage, out, 0, 7) == out && out[0] == 11.5f && gatling_last_scatter == 7);
    CHECK(GatlingObserveActivation(manager, 0, local_thrower, beacon, &row, type, 0, 0, 0, 0) == 91 &&
        GatlingTracked(gatling_barrages[1].entity, 0x7FFF, tracked_beacon, &radius, &heavy));
    CHECK(GatlingAim(barrage, out, 1, 0) == out && out[0] == 23);
    clock.now += 500000;
    CHECK(GatlingAim(barrage, out, 0, 0) == out && out[0] == 13);
    CHECK(GatlingAim(barrage, out, 1, 0) == out && out[0] == 23);
    clock.now += 2000000;
    CHECK(GatlingAim(barrage, out, 0, 0) == out && out[0] == 23);
    gatling_enemies[3].valid = 1;
    gatling_enemies[3].position[0] = 3;
    clock.now += 500000;
    CHECK(GatlingAim(barrage, out, 0, 0) == out && out[0] == 18);
    gatling_enemies[3].position[0] = 5;
    clock.now += 500000;
    CHECK(GatlingAim(barrage, out, 0, 0) == out && out[0] == 13);
    gatling_enemies[3].valid = 0;
    clock.now += 500000;
    CHECK(GatlingAim(barrage, out, 0, 0) == out && out[0] == 18);
    gatling_enemies[0].valid = 0;
    CHECK(GatlingAim(barrage, out, 0, 0) == out && out[0] == 100);
    gatling_enemies[0].valid = 1;
    CHECK(GatlingAim(barrage, out, 0, 0) == out && out[0] == 23);
    gatling_enemies[0].position[0] = 20;
    gatling_enemies[0].position[1] = 4;
    clock.now += 250000;
    CHECK(GatlingAim(barrage, out, 0, 0) == out && out[0] == 21.5f && out[1] == 2);
    clock.now += 250000;
    CHECK(GatlingAim(barrage, out, 0, 0) == out && out[0] == 20 && out[1] == 4);
    gatling_enemies[0].position[0] = 23;
    gatling_enemies[0].position[1] = 0;
    clock.now += 500000;
    CHECK(GatlingAim(barrage, out, 0, 0) == out && out[0] == 23 && out[1] == 0);
    fixture_clock = NULL;
    CHECK(GatlingAim(barrage, out, 0, 0) == out && out[0] == 100);
    fixture_clock = &clock;
    CHECK(GatlingAim(barrage, out, 0, 0) == out && out[0] == 23);
    unreadable_at = (uintptr_t)&clock.now;
    CHECK(GatlingAim(barrage, out, 0, 0) == out && out[0] == 100);
    unreadable_at = 0;
    CHECK(GatlingAim(barrage, out, 0, 0) == out && out[0] == 23);
    clock.now = 1;
    CHECK(GatlingAim(barrage, out, 0, 0) == out && out[0] == 100);
    CHECK(GatlingAim(barrage, out, 0, 0) == out && out[0] == 23);
    StartGatling(35, default_speed, 0);
    gatling_spawn_entity = gatling_barrages[0].entity;
    CHECK(GatlingObserveActivation(manager, 0, local_thrower, beacon, &row, type, 0, 0, 0, 0) == 91);
    CHECK(GatlingAim(barrage, out, 0, 0) == out && out[0] == 23);
    gatling_enemies[0].position[0] = 3;
    clock.now += 250000;
    CHECK(GatlingAim(barrage, out, 0, 0) == out && out[0] == 18);
    clock.now += 750000;
    CHECK(GatlingAim(barrage, out, 0, 0) == out && out[0] == 3);
    gatling_write_fail_after = 0;
    CHECK(GatlingAim(barrage, out, 0, 7) == out && out[0] == 103.5f &&
        !memcmp(records + GATLING_RECORD_AIM, native_center, sizeof native_center));
    gatling_write_fail_after = -1;
    gatling_chained_change = 1;
    CHECK(GatlingAim(barrage, out, 0, 7) == out && out[0] == 6.5f);
    const float chained_center[3] = {-7, -8, -9};
    CHECK(!memcmp(records + GATLING_RECORD_AIM, chained_center, sizeof chained_center));
    gatling_chained_change = 0;
    memcpy(records + GATLING_RECORD_AIM, native_center, sizeof native_center);
    InterlockedExchange(&gatling_aim_busy, 1);
    CHECK(GatlingAim(barrage, out, 0, 7) == out && out[0] == 103.5f);
    InterlockedExchange(&gatling_aim_busy, 0);
    gatling_write_fail_after = 1;
    CHECK(GatlingAim(barrage, out, 0, 7) == out && out[0] == 6.5f && !GatlingEnabled());
    gatling_write_fail_after = -1;
    memcpy(records + GATLING_RECORD_AIM, native_center, sizeof native_center);
    const uint8_t authority = 1;
    CHECK(GatlingObserveSpawn(manager, gatling_barrages[0].entity, kGatlingPayload, &authority, 0, 0) == 73 &&
        !GatlingTracked(gatling_barrages[0].entity, 0x7FFF, tracked_beacon, &radius, &heavy));
    MissionEnd(&mod, NULL, NULL);
    CHECK(!GatlingEnabled() && !StratagemPicksAny(&stratagem_purchased) && gatling_cooldown == 50 &&
        GatlingAim(barrage, out, 0, 7) == out && out[0] == 103.5f && gatling_last_scatter == 7);
    for (int late = 0; late < 2; ++late)
    {
        ResetExchange();
        const SmrStratagemEffect targeting = late ? SMR_STRAT_GATLING_HEAVY : SMR_STRAT_GATLING_CHAFF;
        const uint32_t precision = HF_STRATAGEM_ORBITAL_PRECISION_STRIKE;
        access[PriceIndex("Orbital Gatling Barrage")] = access[PriceIndex("Orbital Precision Strike")] = 1;
        Pick(HF_ITEM_AR23_LIBERATOR, type);
        unsigned char* loadout = history + LOADOUT;
        Put32(loadout + STRATAGEM_COUNT, 2);
        Put32(loadout + STRATAGEM_SLOTS + STRATAGEM_STRIDE, precision);
        Tick();
        OpenCheckout();
        CHECK(SmrSelectUpgrade(&mod, SMR_UPGRADE_ORBITAL, 0));
        CHECK(SmrSelectStratagem(&mod, type, SMR_TIER_ELITE, SMR_STRAT_GATLING_COOLDOWN));
        CHECK(SmrSelectStratagem(&mod, type, SMR_TIER_SUPER, targeting));
        SmrStratagemOverrides* targetTuning =
            &stratagem_tuning.effects[status.rows[0].config_index][targeting];
        *targetTuning = (SmrStratagemOverrides){.values = {[SMR_STRAT_VALUE_COOLDOWN] = 5},
            .set = 1u << SMR_STRAT_VALUE_COOLDOWN};
        const size_t index = status.rows[0].config_index;
        if (!late)
        {
            SetStratagemFieldOverride(index, SMR_STRAT_GATLING_COOLDOWN, SMR_FIELD_COOLDOWN, SMR_STRAT_OP_ADD, -30);
            SetStratagemFieldOverride(index, targeting, SMR_FIELD_COOLDOWN, SMR_STRAT_OP_ADD, -30);
            CHECK(BuyCheckout());
            Tick();
            CHECK(!SmrCheckoutComplete() && Amount(kCurrencies[SUPER_SAMPLES].id) == 50);
            stratagem_tuning.field_override_count = 0;
        }
        SetStratagemFieldOverride(index, targeting, SMR_FIELD_COOLDOWN, SMR_STRAT_OP_CAP, 10);
        CHECK(BuyCheckout());
        Tick();
        CHECK(!SmrCheckoutComplete() && Amount(kCurrencies[SUPER_SAMPLES].id) == 50);
        SetStratagemFieldOverride(index, targeting, SMR_FIELD_COOLDOWN, SMR_STRAT_OP_PERCENT, late ? 40 : 20);
        CHECK(BuyCheckout());
        Tick();
        CHECK(SmrCheckoutComplete());
        if (late) refused_type = precision;
        game_state = HF_STATE_PREPARE_MISSION;
        UpgradeStateChanged(&mod, &prepare, NULL);
        CHECK(fabs(gatling_cooldown - (late ? 25 : 8.5)) < 0.0001 && !GatlingEnabled());
        game_state = HF_STATE_MISSION;
        if (!late)
        {
            refused_type = type;
            refused_field = &kCooldown;
        }
        MissionStart(&mod, NULL, NULL);
        if (!late)
        {
            CHECK(!GatlingEnabled() && fabs(gatling_cooldown - 8.5) < 0.0001 &&
                stratagem_purchased.rows[status.rows[0].config_index][SMR_TIER_SUPER] == targeting);
            refused_type = 0;
            refused_field = NULL;
            const uint32_t equipped[] = {type, precision};
            ApplyStratagems(&mod, (uintptr_t)loadout, equipped, 2, 0, 0);
        }
        CHECK(GatlingEnabled() && gatling_heavy == late &&
            fabs(gatling_cooldown - (late ? 35 : 10.2)) < 0.0001);
        if (late)
        {
            ApplyUpgrade(&mod, (uintptr_t)loadout, 0);
            CHECK(!upgraded_count && fabs(gatling_cooldown - 35) < 0.0001);
            refused_type = 0;
            ApplyUpgrade(&mod, (uintptr_t)loadout, 0);
            CHECK(upgraded_count && fabs(gatling_cooldown - 11.9) < 0.0001);
        }
        MissionEnd(&mod, NULL, NULL);
        CHECK(!GatlingEnabled() && !StratagemPicksAny(&stratagem_purchased) && gatling_cooldown == 50);
        stratagem_tuning.field_override_count = 0;
    }
    *chaff = (SmrStratagemOverrides){0};
    stratagem_tuning.effects[status.rows[0].config_index][SMR_STRAT_GATLING_HEAVY] = (SmrStratagemOverrides){0};
    gatling_listening = 0;
    fixture_clock = NULL;
    api.write = previous_write;
    slot_players = previous_players;
    PutPointer(0x5000 + type * sizeof(uintptr_t), NULL);
    PutPointer(GATLING_ENGINE_API, NULL);
    PutPointer(GATLING_FACTIONS, NULL);
    free(factions);
    ResetExchange();
    puts("PASS Gatling Chaff: purchase, cooldown stacking, targeting, timed tracking, scatter, fallback and cleanup.");
}

static void TestPickerTint(uint32_t priced_key, size_t price, size_t alternate_price, uint32_t machine_gun_key,
    uint32_t hellbomb_key, uint32_t mission_hellbomb_key)
{
    const uintptr_t briefing = game_base + BRIEFING_PICKER_FRAME_RETURN;
    unsigned char* list = tint_wrapper + PICKER_WRAPPER_LIST;
    unsigned char* row = list + PICKER_ROW_START;
    unsigned char* tile = row + PICKER_TILE_START;
    unsigned char* rgb = tile + 0xE68 + PICKER_ELEMENT_RGB;
    unsigned char* free_rgb = rgb + PICKER_TILE_STRIDE;
    unsigned char* icon = tile + 0x7D0 + PICKER_ELEMENT_RGB;
    unsigned char* corner = tile + 0x1D70;
    unsigned char* free_corner = corner + PICKER_TILE_STRIDE;
    const float vanilla[3] = {0.4f, 0.4f, 0.4f}, selected[3] = {1.0f, 0.914f, 0.0f}, hovered[3] = {1.0f, 1.0f, 1.0f};
    const float hidden_icon[4] = {0.694f, 0.694f, 0.694f, 0.0f}, opaque = 1.0f, transparent = 0.0f;
    const float requisition_opacity = 0.65f;
    const uint64_t requisition = UINT64_C(0x123456789DEF), native_corner = UINT64_C(0x75D1636987E353DF);
    pins_match = 0;
    InitPickerTint(&mod);
    CHECK(!picker_frame);
    pins_match = 1;
    memcpy(image + 0x32E51B0, &requisition, sizeof requisition);
    InitPickerTint(&mod);
    CHECK(picker_frame == OriginalPickerFrame);
    picker_set_colour = PickerColour;
    picker_set_image = PickerImage;
    picker_set_opacity = PickerOpacity;
    Put32(list + PICKER_LIST_KIND, PICKER_STRATAGEM_KIND);
    Put32(list + PICKER_VISIBLE_ROWS, 1);
    Put32(row + PICKER_ROW_TILES, 2);
    Put32(tile + PICKER_TILE_KEY, priced_key);
    Put32(tile + PICKER_TILE_STRIDE + PICKER_TILE_KEY, machine_gun_key);
    memcpy(rgb, vanilla, sizeof vanilla);
    memcpy(free_rgb, vanilla, sizeof vanilla);
    memcpy(rgb + sizeof vanilla, &opaque, sizeof opaque);
    memcpy(free_rgb + sizeof vanilla, &opaque, sizeof opaque);
    memcpy(icon, hidden_icon, sizeof hidden_icon);
    Put32(corner, 0xC0000);
    Put32(free_corner, 0xC0000);
    PickerImage(corner, native_corner);
    PickerImage(free_corner, native_corner);

    UpdatePickerForCaller(0, tint_wrapper, 0);
    CHECK(picker_frames == 1 && !picker_colour_calls);
    CHECK(PickerShowsImage(corner, native_corner, 0.0f));
    UpdatePickerForCaller(briefing, tint_wrapper, 0);
    CHECK(picker_frames == 2 && picker_colour_calls == 1);
    float amber[3];
    memcpy(amber, rgb, sizeof amber);
    CHECK(amber[0] > 0.7f && amber[0] > amber[1] && amber[1] > amber[2]);
    CHECK(amber[0] - amber[2] <= 0.3f * amber[0]);
    CHECK(!memcmp(free_rgb, vanilla, sizeof vanilla) &&
        !memcmp(rgb + sizeof vanilla, &opaque, sizeof opaque) && !memcmp(icon, hidden_icon, sizeof hidden_icon));
    CHECK(PickerShowsImage(corner, requisition, requisition_opacity) && PickerShowsImage(free_corner, native_corner, 0.0f));
    UpdatePickerForCaller(briefing, tint_wrapper, 0);
    CHECK(picker_colour_calls == 1 && !memcmp(rgb, amber, sizeof amber));

    picker_frame_rgb = selected;
    UpdatePickerForCaller(briefing, tint_wrapper, 0);
    CHECK(picker_colour_calls == 1 && !memcmp(rgb, selected, sizeof selected));
    picker_frame_rgb = hovered;
    UpdatePickerForCaller(briefing, tint_wrapper, 0);
    CHECK(picker_colour_calls == 1 && !memcmp(rgb, hovered, sizeof hovered));
    CHECK(PickerShowsImage(corner, requisition, requisition_opacity));
    tile[0x2B5A] = 0x80;
    PickerOpacity(corner, 0.5f);
    UpdatePickerForCaller(briefing, tint_wrapper, 0);
    CHECK(PickerShowsImage(corner, native_corner, 0.5f));
    tile[0x2B5A] = 0;
    PickerOpacity(corner, 0.0f);
    picker_frame_rgb = vanilla;
    UpdatePickerForCaller(briefing, tint_wrapper, 0);
    picker_frame_rgb = NULL;
    CHECK(picker_colour_calls == 2 && !memcmp(rgb, amber, sizeof amber));
    CHECK(PickerShowsImage(corner, requisition, requisition_opacity));

    memcpy(rgb + sizeof vanilla, &transparent, sizeof transparent);
    UpdatePickerForCaller(briefing, tint_wrapper, 0);
    CHECK(picker_colour_calls == 3 && !memcmp(rgb, vanilla, sizeof vanilla));
    UpdatePickerForCaller(briefing, tint_wrapper, 0);
    CHECK(picker_colour_calls == 3 && !memcmp(rgb + sizeof vanilla, &transparent, sizeof transparent));
    memcpy(rgb + sizeof vanilla, &opaque, sizeof opaque);
    UpdatePickerForCaller(briefing, tint_wrapper, 0);
    CHECK(picker_colour_calls == 4 && !memcmp(rgb, amber, sizeof amber));

    Put32(tile + PICKER_TILE_KEY, machine_gun_key);
    UpdatePickerForCaller(briefing, tint_wrapper, 0);
    CHECK(picker_colour_calls == 5 && !memcmp(rgb, vanilla, sizeof vanilla));
    CHECK(PickerShowsImage(corner, native_corner, 0.0f));

    Put32(tile + PICKER_TILE_KEY, priced_key);
    kLoadoutPrices[price].requisition = 0;
    UpdatePickerForCaller(briefing, tint_wrapper, 0);
    CHECK(picker_colour_calls == 5);
    kLoadoutPrices[alternate_price].requisition = 500;
    UpdatePickerForCaller(briefing, tint_wrapper, 0);
    CHECK(picker_colour_calls == 6 && !memcmp(rgb, amber, sizeof amber));
    kLoadoutPrices[alternate_price].requisition = 0;
    UpdatePickerForCaller(briefing, tint_wrapper, 0);
    CHECK(picker_colour_calls == 7 && !memcmp(rgb, vanilla, sizeof vanilla));
    CHECK(PickerShowsImage(corner, native_corner, 0.0f));
    kLoadoutPrices[price].requisition = 500;
    Put32(list + PICKER_LIST_KIND, 9);
    UpdatePickerForCaller(briefing, tint_wrapper, 0);
    CHECK(picker_colour_calls == 7);
    Put32(list + PICKER_LIST_KIND, PICKER_STRATAGEM_KIND);
    UpdatePickerForCaller(briefing, tint_wrapper, 0);
    CHECK(picker_colour_calls == 8);
    unreadable_at = (uintptr_t)tile + PICKER_TILE_KEY;
    UpdatePickerForCaller(briefing, tint_wrapper, 0);
    unreadable_at = 0;
    CHECK(picker_colour_calls == 9 && !memcmp(rgb, vanilla, sizeof vanilla));
    UpdatePickerForCaller(briefing, tint_wrapper, 0);
    Put32(list + PICKER_VISIBLE_ROWS, 0);
    UpdatePickerForCaller(briefing, tint_wrapper, 0);
    CHECK(picker_colour_calls == 11 && !memcmp(rgb, vanilla, sizeof vanilla));
    CHECK(PickerShowsImage(corner, native_corner, 0.0f));
    puts("PASS picker tint: local priced stratagems only, native focus, recycled tiles, live price changes.");
    puts("PASS Requisition badge: native corner image, status precedence, and restoration.");

    size_t machine_gun_price = PriceIndex("MG-43 Machine Gun");
    Put32(list + PICKER_VISIBLE_ROWS, 1);
    Pick(HF_ITEM_AR23_LIBERATOR, HF_STRATAGEM_MG43_MACHINE_GUN);
    SmrLoadoutQuote quote;
    CHECK(SmrQuoteLoadout(&mod, &quote) && quote.count == 0 && quote.total == 0);
    UpdatePickerForCaller(briefing, tint_wrapper, 0);
    CHECK(PickerShowsImage(free_corner, native_corner, 0.0f));
    kLoadoutPrices[machine_gun_price].requisition = 250;
    UpdatePickerForCaller(briefing, tint_wrapper, 0);
    CHECK(!memcmp(free_rgb, amber, sizeof amber) && PickerShowsImage(free_corner, requisition, requisition_opacity));
    CHECK(SmrQuoteLoadout(&mod, &quote) && quote.count == 1 && quote.total == 250 &&
        !strcmp(quote.items[0].name, "MG-43 Machine Gun") && quote.items[0].due == 250);
    puts("PASS MG-43 pricing: changing its price marks the stratagem card and adds it to the checkout quote.");

    Put32(tile + PICKER_TILE_KEY, hellbomb_key);
    Pick(HF_ITEM_AR23_LIBERATOR, HF_STRATAGEM_HELLBOMB_BACKPACK);
    UpdatePickerForCaller(briefing, tint_wrapper, 0);
    CHECK(!memcmp(rgb, amber, sizeof amber) && PickerShowsImage(corner, requisition, requisition_opacity));
    CHECK(SmrQuoteLoadout(&mod, &quote) && quote.count == 1 && quote.total == 500 &&
        !strcmp(quote.items[0].name, "B-100 Portable Hellbomb") && quote.items[0].due == 500);

    Put32(tile + PICKER_TILE_KEY, mission_hellbomb_key);
    Pick(HF_ITEM_AR23_LIBERATOR, HF_STRATAGEM_B100_PORTABLE_HELLBOMB);
    UpdatePickerForCaller(briefing, tint_wrapper, 0);
    CHECK(!memcmp(rgb, vanilla, sizeof vanilla) && PickerShowsImage(corner, native_corner, 0.0f));
    CHECK(SmrQuoteLoadout(&mod, &quote) && quote.count == 0 && quote.total == 0);
    puts("PASS B-100 pricing: the selectable Hellbomb is marked and quoted, but the mission grant is not.");
}

static void TestEquipmentPickerTint(uint32_t primary, uint32_t secondary, uint32_t throwable, uint32_t free_key)
{
    const uintptr_t briefing = game_base + BRIEFING_PICKER_FRAME_RETURN;
    unsigned char* list = tint_wrapper + PICKER_WRAPPER_LIST;
    unsigned char* row = list + PICKER_ROW_START;
    unsigned char* tile = row + PICKER_TILE_START;
    unsigned char* rgb = tile + PICKER_TILE_BORDER + PICKER_ELEMENT_RGB;
    unsigned char* corner = tile + PICKER_TILE_CORNER;
    const float idle[3] = {0.4f, 0.4f, 0.4f};
    const struct { uint32_t kind, key; const char* name; } cases[] = {
        {PICKER_WEAPON_KIND, primary, "R-36 Eruptor"},
        {PICKER_WEAPON_KIND, secondary, "GP-20 Ultimatum"},
        {PICKER_THROWABLE_KIND, throwable, "G-48 Giga Grenade"}
    };

    Put32(row + PICKER_ROW_TILES, 1);
    Put32(tile + PICKER_TILE_KEY, primary);
    UpdatePickerForCaller(briefing, tint_wrapper, 0);
    CHECK(!memcmp(rgb, idle, sizeof idle) && PickerShowsImage(corner, picker_native_corner_image, 0.0f));

    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; ++i)
    {
        size_t price = PriceIndex(cases[i].name);
        uint32_t original = kLoadoutPrices[price].requisition;
        kLoadoutPrices[price].requisition = 500;
        Put32(list + PICKER_LIST_KIND, cases[i].kind);
        Put32(tile + PICKER_TILE_KEY, cases[i].key);
        UpdatePickerForCaller(briefing, tint_wrapper, 0);
        CHECK(memcmp(rgb, idle, sizeof idle) && PickerShowsImage(corner, picker_req_sprite, 0.65f));
        Put32(tile + PICKER_TILE_KEY, free_key);
        UpdatePickerForCaller(briefing, tint_wrapper, 0);
        CHECK(!memcmp(rgb, idle, sizeof idle) && PickerShowsImage(corner, picker_native_corner_image, 0.0f));
        kLoadoutPrices[price].requisition = original;
    }
    puts("PASS priced equipment: primary variants, secondaries and throwables mark only priced briefing tiles.");
}

static void TestPickerFilterInstall(void)
{
    const uint8_t prologue[] = {0x40, 0x53, 0x48, 0x83, 0xEC, 0x20};
    memcpy(image + PICKER_APPEND, prologue, sizeof prologue);
    image[PICKER_WEAPON_CALL] = image[PICKER_STRATAGEM_CALL] = 0xE8;
    uintptr_t weapon = game_base + PICKER_WEAPON_CALL, stratagem = game_base + PICKER_STRATAGEM_CALL;
    Put32(image + PICKER_WEAPON_CALL + 1, PICKER_APPEND - PICKER_WEAPON_CALL - PICKER_CALL_SIZE);
    Put32(image + PICKER_STRATAGEM_CALL + 1, PICKER_APPEND - PICKER_STRATAGEM_CALL - PICKER_CALL_SIZE);
    pins_match = 0;
    InitPickerFilter(&mod);
    SmrTogglePickerFilter();
    CHECK(SmrGetPickerFilter() == SMR_PICKER_FILTER_UNAVAILABLE);
    pins_match = 1;
    picker_refused_write = stratagem + 1;
    InitPickerFilter(&mod);
    CHECK(SmrGetPickerFilter() == SMR_PICKER_FILTER_UNAVAILABLE && PickerCallsNative(&api, weapon) &&
        PickerCallsNative(&api, stratagem));
    picker_refused_write = 0;
    InitPickerFilter(&mod);
    CHECK(SmrGetPickerFilter() == SMR_PICKER_SHOW_PRICED && !PickerCallsNative(&api, weapon) &&
        !PickerCallsNative(&api, stratagem) && !memcmp(image + PICKER_APPEND, prologue, sizeof prologue));
    int32_t weapon_offset, stratagem_offset;
    CHECK(!Read(weapon + 1, &weapon_offset, sizeof weapon_offset) &&
        !Read(stratagem + 1, &stratagem_offset, sizeof stratagem_offset));
    CHECK(weapon + PICKER_CALL_SIZE + weapon_offset == stratagem + PICKER_CALL_SIZE + stratagem_offset);
    picker_append = OriginalPickerAppend;
}

static void TestPickerFilter(void)
{
    enum {
        ERUPTOR_KEY = 123, ERUPTOR_VARIANT_KEY = 321, FREE_WEAPON_KEY = 456, SILO_KEY = 789,
        MACHINE_GUN_KEY = 790, ULTIMATUM_KEY = 791, GIGA_GRENADE_KEY = 792, HELLBOMB_KEY = 793,
        MISSION_HELLBOMB_KEY = 794, SILO_STABLE_ID = 987, HELLBOMB_STABLE_ID = 0x02BBFF50,
        MISSION_HELLBOMB_STABLE_ID = 0x3ECC4BAE
    };
    PickerCatalogueEntry entries[] = {
        {0, ERUPTOR_KEY, HF_ITEM_R36_ERUPTOR, 0, {0}},
        {0, ERUPTOR_VARIANT_KEY, 999, 1, {0}},
        {0, FREE_WEAPON_KEY, 998, 0, {0}},
        {0, ULTIMATUM_KEY, HF_ITEM_GP20_ULTIMATUM, 0, {0}},
        {0, GIGA_GRENADE_KEY, HF_ITEM_G48_GIGA_GRENADE, 0, {0}},
        {0, SILO_KEY, SILO_STABLE_ID, 0, {0}},
        {0, MACHINE_GUN_KEY, HF_ITEM_MG43_MACHINE_GUN, 0, {0}},
        {0, HELLBOMB_KEY, HELLBOMB_STABLE_ID, 0, {0}},
        {0, MISSION_HELLBOMB_KEY, MISSION_HELLBOMB_STABLE_ID, 0, {0}}
    };
    Put32(manager + INVENTORY_COUNT, sizeof entries / sizeof entries[0]);
    memcpy(manager + INVENTORY_RECORDS + kOriginalInventory.capacity * INVENTORY_STRIDE, entries, sizeof entries);
    HfStratagemSettings silo = {.type = HF_STRATAGEM_MS11_SOLO_SILO, .stable_id = SILO_STABLE_ID};
    HfStratagemSettings alternate = {.type = HF_STRATAGEM_ORBITAL_RAILCANNON_STRIKE, .stable_id = SILO_STABLE_ID};
    HfStratagemSettings machine_gun = {.type = HF_STRATAGEM_MG43_MACHINE_GUN, .stable_id = HF_ITEM_MG43_MACHINE_GUN};
    HfStratagemSettings hellbomb = {.type = HF_STRATAGEM_HELLBOMB_BACKPACK, .stable_id = HELLBOMB_STABLE_ID};
    HfStratagemSettings mission_hellbomb = {
        .type = HF_STRATAGEM_B100_PORTABLE_HELLBOMB, .stable_id = MISSION_HELLBOMB_STABLE_ID};
    Put32(image + EXTRA_TABLE_LEA + 3, (uint32_t)(0x5000 - (EXTRA_TABLE_LEA + 7)));
    PutPointer(0x5000 + silo.type * sizeof(uintptr_t), &silo);
    PutPointer(0x5000 + alternate.type * sizeof(uintptr_t), &alternate);
    PutPointer(0x5000 + machine_gun.type * sizeof(uintptr_t), &machine_gun);
    PutPointer(0x5000 + hellbomb.type * sizeof(uintptr_t), &hellbomb);
    PutPointer(0x5000 + mission_hellbomb.type * sizeof(uintptr_t), &mission_hellbomb);
    const uintptr_t weapon = game_base + PICKER_WEAPON_CALL + PICKER_CALL_SIZE;
    const uintptr_t stratagem = game_base + PICKER_STRATAGEM_CALL + PICKER_CALL_SIZE;
    const size_t eruptor_price = PriceIndex("R-36 Eruptor");
    const size_t silo_price = PriceIndex("MS-11 Solo Silo");
    const size_t alternate_price = PriceIndex("Orbital Railcannon Strike");
    kLoadoutPrices[eruptor_price].requisition = 1000;
    kLoadoutPrices[silo_price].requisition = 2500;
    kLoadoutPrices[alternate_price].requisition = 0;
    access[eruptor_price] = 1;
    TestPickerFilterInstall();

    AppendPickerCard(weapon, image, ERUPTOR_KEY, 2, 1, 0);
    AppendPickerCard(stratagem, image, SILO_KEY, 2, 1, 0);
    CHECK(picker_appends == 2);
    SmrTogglePickerFilter();
    AppendPickerCard(weapon, image, ERUPTOR_KEY, 2, 1, 0);
    AppendPickerCard(weapon, image, ERUPTOR_VARIANT_KEY, 2, 1, 0);
    AppendPickerCard(stratagem, image, SILO_KEY, 2, 1, 0);
    CHECK(picker_appends == 2);
    AppendPickerCard(weapon, image, FREE_WEAPON_KEY, 2, 1, 0);
    AppendPickerCard(0, image, ERUPTOR_KEY, 2, 1, 0);
    CHECK(picker_appends == 4);
    Put32(picker_menu, 0);
    AppendPickerCard(weapon, image, ERUPTOR_KEY, 2, 1, 0);
    Put32(picker_menu, 11);
    kLoadoutPrices[eruptor_price].requisition = 0;
    AppendPickerCard(weapon, image, ERUPTOR_KEY, 2, 1, 0);
    CHECK(picker_appends == 6);
    SmrTogglePickerFilter();
    AppendPickerCard(stratagem, image, SILO_KEY, 2, 1, 0);
    CHECK(picker_appends == 7 && access[eruptor_price] == 1 &&
        *(uint32_t*)(history + LOADOUT) == HF_ITEM_R36_ERUPTOR &&
        *(uint32_t*)(history + LOADOUT + STRATAGEM_SLOTS) == HF_STRATAGEM_MS11_SOLO_SILO);
    SmrTogglePickerFilter();
    kLoadoutPrices[silo_price].requisition = 0;
    kLoadoutPrices[alternate_price].requisition = 2500;
    AppendPickerCard(stratagem, image, SILO_KEY, 2, 1, 0);
    CHECK(picker_appends == 7);
    SmrTogglePickerFilter();
    kLoadoutPrices[silo_price].requisition = 2500;
    kLoadoutPrices[alternate_price].requisition = 0;
    puts("PASS picker filter: priced briefing cards omitted and restored without changing ownership or selections.");
    TestPickerTint(SILO_KEY, silo_price, alternate_price, MACHINE_GUN_KEY, HELLBOMB_KEY, MISSION_HELLBOMB_KEY);
    TestEquipmentPickerTint(ERUPTOR_VARIANT_KEY, ULTIMATUM_KEY, GIGA_GRENADE_KEY, FREE_WEAPON_KEY);
}

int main(int argc, char** argv)
{
    size_t silo = PriceIndex("MS-11 Solo Silo");
    image = VirtualAlloc(NULL, 0x3480000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    manager = calloc(1, 0xE0000);
    history = calloc(1, 0x2D204);
    profile = calloc(1, 0x200);
    CHECK(image && manager && history && profile);
    SetBriefingSignature(0);
    SetPlayerSignatures(0);
    PutPointer(INVENTORY_CELL, manager);
    PutPointer(HISTORY_CELL, history);
    PutPointer(0x347CDD8, profile);
    Put32(manager + INVENTORY_COUNT, CURRENCY_COUNT);
    Put32(manager + CATALOGUE_STATUS, 2);
    Put32(manager + INVENTORY_STATUS, 2);
    for (size_t i = 0; i < CURRENCY_COUNT; ++i)
        Put32(manager + INVENTORY_RECORDS + i * INVENTORY_STRIDE + 4, kCurrencies[i].id);
    api.version = 16; api.size = sizeof api; api.log = Log; api.read = Read;
    api.write_u32_if = WriteU32If;
    api.module_base = Base; api.build_id = Build; api.game_state = State; api.code_matches = Matches; api.mods = Mods;
    api.global = Global; api.subscribe = Subscribe; api.on = OnEvent; api.on_game_thread = OnTick;
    api.hook = Hook;
    api.hook_function = HookFunction;
    api.logs_folder = Logs;
    api.session = Session; api.get_live = GetLive; api.set_live = SetLive;
    api.get_stat = GetStat; api.set_stat = SetStat;
    api.heal = Heal; api.heal_limb = HealLimb;
    api.function = RailcannonFunction;
    api.entity_of_network = RailcannonAvatar;
    CHECK(smr_get_api_v1()->adjust_wallet(SMR_CURRENCY_REQUISITION, 1) == SMR_API_NOT_READY);
    prices_refused = 1;
    CHECK(SmrInit(&api, &mod) != 0 && !subscription_calls && config_file_checks == 1);
    config_attention = 1;
    CHECK(SmrInit(&api, &mod) == 0 && !subscription_calls && shop_failed && config_file_checks == 2);
    config_attention = shop_failed = 0;
    if (argc == 2 && !strcmp(argv[1], "--config"))
    {
        puts("PASS config initialization: failed prices keep only the warning overlay enabled.");
        return 0;
    }
    prices_refused = 0;
    CHECK(SmrInit(&api, &mod) == 0 && config_file_checks == 3);
    stratagem_uses_for = NativeStartingUses;
    PutPointer(STRATAGEM_CUSTOMIZATION, manager);
    CHECK(entities_ready_callback);
    entities_ready_callback(&mod, HF_EVENT_ENTITIES_READY, NULL);
    pins_match = 0;
    Tick();
    CHECK(!game_base && !inventory_ready);
    pins_match = 1;
    TestInventoryLayouts();
    game_base = (uintptr_t)image;
    inventory_remove = Remove;
    inventory_add = Add;
    SetAmount(REQUISITION, 5000);
    local.peer = 123;
    PutPointer(READY_MENU, picker_menu);
    uintptr_t screen = (uintptr_t)picker_screen;
    memcpy(picker_menu + READY_SCREEN, &screen, sizeof screen);
    Put32(picker_menu, 11);
    memcpy(PickerCard() + READY_PEER, &local.peer, sizeof local.peer);
    SetPickerSelection(history + LOADOUT);
    memcpy(history, &local.peer, sizeof local.peer);
    uint64_t other = 456;
    memcpy(history + RECORD_STRIDE, &other, sizeof other);
    Put32(history + HISTORY_COUNT, 2);
    Put32(history + RECORD_STRIDE + LOADOUT, HF_ITEM_R36_ERUPTOR);
    Pick(HF_ITEM_R36_ERUPTOR, HF_STRATAGEM_MS11_SOLO_SILO);
    Tick();
    CHECK(*(uint32_t*)(history + LOADOUT) == HF_ITEM_R36_ERUPTOR);
    CHECK(*(uint32_t*)(history + RECORD_STRIDE + LOADOUT) == HF_ITEM_R36_ERUPTOR);
    CHECK(*(uint32_t*)(history + LOADOUT + STRATAGEM_COUNT) == 1 &&
        *(uint32_t*)(history + LOADOUT + STRATAGEM_SLOTS) == HF_STRATAGEM_MS11_SOLO_SILO &&
        *(uint32_t*)(profile + 0x40) == HF_ITEM_R36_ERUPTOR &&
        *(uint32_t*)(profile + 0x4C) == 0x4FB52679u);
    CHECK(Amount(REQUISITION) == 5000);
    if (argc == 2 && !strcmp(argv[1], "--picker-filter"))
    {
        TestPickerFilter();
        return 0;
    }
    if (argc == 2 && !strcmp(argv[1], "--exchange"))
    {
        TestExchanges();
        return 0;
    }
    if (argc == 2 && !strcmp(argv[1], "--kill-rewards"))
    {
        TestKillRewards();
        return 0;
    }
    if (argc == 2 && !strcmp(argv[1], "--mission-rewards"))
    {
        TestMissionRewards();
        return 0;
    }
    if (argc == 2 && !strcmp(argv[1], "--public-api"))
    {
        TestPublicConfig();
        TestPublicWallet();
        return 0;
    }
    if (argc == 2 && !strcmp(argv[1], "--host-config"))
    {
        TestHostConfig();
        return 0;
    }
    if (argc == 2 && !strcmp(argv[1], "--stratagems"))
    {
        TestStratagems();
        TestEagleFieldDecrease();
        TestStratagemFieldTargets();
        TestGatlingUpgrades();
        TestSteadySpread();
        TestGatlingChaff();
        TestJumpPackUpgrades();
        TestHoverPackUpgrades();
        TestExosuitUpgrades();
        TestEagleApproach();
        TestEagleCheckout(HF_STRATAGEM_EAGLE_AIRSTRIKE);
        TestEagleCheckout(HF_STRATAGEM_EAGLE_STRAFING_RUN);
        TestRailcannon(0);
        TestRailcannon(1);
        return 0;
    }
    if (argc == 2 && !strcmp(argv[1], "--gatling-chaff"))
    {
        TestGatlingChaff();
        return 0;
    }
    if (argc == 2 && !strcmp(argv[1], "--equipment"))
    {
        TestEquipment();
        return 0;
    }
    if (argc == 2 && !strcmp(argv[1], "--upgrade-loadouts"))
    {
        TestUpgradeLoadouts();
        return 0;
    }
    if (argc == 2 && !strcmp(argv[1], "--extra-slot"))
    {
        TestExtraSlot();
        return 0;
    }
    if (argc == 2 && !strcmp(argv[1], "--compatibility"))
    {
        TestBriefingCompatibility();
        TestPlayerCompatibility();
        return 0;
    }
    CHECK(!BuyItem(PRICE_COUNT));
    TestReadyGate();
    TestBriefingCompatibility();
    TestPlayerCompatibility();
    TestExpandedCatalog();
    TestAdditionalEquipmentPrices();
    TestModdedLoadoutItem();
    TestDestroyer();
    TestUpgradeEffects();
    TestHelldiverAmmo();
    TestHelldiver();
    TestEquipment();
    TestUpgradeLoadouts();
    TestStratagems();
    TestEagleFieldDecrease();
    TestStratagemFieldTargets();
    TestGatlingUpgrades();
    TestSteadySpread();
    TestGatlingChaff();
    TestJumpPackUpgrades();
    TestHoverPackUpgrades();
    TestExosuitUpgrades();
    TestEagleApproach();
    TestEagleCheckout(HF_STRATAGEM_EAGLE_AIRSTRIKE);
    TestEagleCheckout(HF_STRATAGEM_EAGLE_STRAFING_RUN);
    TestRailcannon(0);
    TestRailcannon(1);
    TestExtraSlot();
    TestExchanges();
    TestKillRewards();
    TestMissionRewards();
    TestLoadoutRefresh();
    CHECK(Amount(REQUISITION) == 5000 && !access[0] && !access[silo]);
    SmrLoadoutQuote quote;
    Pick(HF_ITEM_AR23_LIBERATOR, 0);
    Tick();
    CHECK(SmrQuoteLoadout(&mod, &quote) && quote.total == 0 && quote.count == 0 && quote.balance == 5000);
    unreadable_at = (uintptr_t)history + LOADOUT + STRATAGEM_COUNT;
    Tick();
    CHECK(!SmrQuoteLoadout(&mod, &quote));
    unreadable_at = 0;
    Pick(HF_ITEM_R36_ERUPTOR, HF_STRATAGEM_MS11_SOLO_SILO);
    Tick();
    CHECK(SmrQuoteLoadout(&mod, &quote) && quote.total == 2750 && quote.count == 2 &&
        quote.balance_ready && quote.balance == 5000);
    CHECK(!strcmp(quote.items[0].name, "R-36 Eruptor") && quote.items[0].due == 750);
    CHECK(!strcmp(quote.items[1].name, "MS-11 Solo Silo") && quote.items[1].due == 2000);
    CHECK(!wallet_writes && !SmrTakeCheckoutRequest());
    unsigned total;
    int pending;
    CHECK(GearCheckout(&total, &pending) && total == 2750 && !pending);
    OpenCheckout();
    CHECK(BuyCheckout());
    CHECK(!BuyCheckout());
    Tick();
    CHECK(access[0] && access[silo] && saved_wallet == 2250 && Amount(REQUISITION) == 2250 && wallet_writes == 1);
    CHECK(SmrQuoteLoadout(&mod, &quote) && quote.total == 0 && quote.count == 2 &&
        quote.items[0].due == 0 && quote.items[1].due == 0 && quote.balance == 2250);
    CHECK(SmrCheckoutComplete());
    SmrFinishCheckout(0);
    CHECK(!GearCheckout(&total, &pending) && !total && !pending);
    access[silo] = 0;
    CHECK(GearCheckout(&total, &pending) && total == 2000);
    OpenCheckout();
    CHECK(BuyCheckout());
    Pick(HF_ITEM_R36_ERUPTOR, 0);
    Tick();
    CHECK(charge.state == CHARGE_IDLE && !access[silo] && wallet_writes == 1);
    CHECK(!SmrCheckoutComplete());
    access[0] = 0;
    SetAmount(REQUISITION, 5000);
    Tick();
    wallet_writes = 0;

    CHECK(BuyItem(0));
    CHECK(!access[0] && Amount(REQUISITION) == 5000);
    CHECK(!BuyItem(0) && !BuyItem(silo));
    WaitFor(CHARGE_IDLE);
    CHECK(wallet_writes == 1 && saved_wallet == 4250);
    CHECK(access[0] && Amount(REQUISITION) == 4250);
    CHECK(access[0] && !access[silo]);
    CHECK(!BuyItem(0));
    game_state = HF_STATE_MISSION;
    CHECK(!BuyItem(silo));
    Pick(HF_ITEM_R36_ERUPTOR, 0);
    MissionStart(&mod, NULL, NULL);
    Tick();
    CHECK(access[0] && deployed_access[0]);
    CHECK(access[0] && !access[silo]);
    HfPlayerEvent spawn = {0};
    spawn.local = 1; spawn.peer = local.peer;
    PlayerSpawn(&mod, &spawn, NULL);
    Tick();
    CHECK(deployed_access[0] && Amount(REQUISITION) == 4250);
    MissionEnd(&mod, NULL, NULL);
    CHECK(!access[0] && !deployed_access[0]);
    CHECK(!access[0] && !access[silo]);
    MissionEnd(&mod, NULL, NULL);
    CHECK(!access[0] && !access[silo]);
    game_state = HF_STATE_SHIP;
    Tick();
    CHECK(Amount(REQUISITION) == 4250);

    CHECK(BuyItem(silo));
    WaitFor(CHARGE_IDLE);
    CHECK(access[silo] && Amount(REQUISITION) == 2250);
    Pick(HF_ITEM_AR23_LIBERATOR, 0);
    game_state = HF_STATE_MISSION;
    MissionStart(&mod, NULL, NULL);
    Tick();
    CHECK(access[silo] && !deployed_access[silo]);
    CHECK(!access[0] && access[silo]);
    MissionEnd(&mod, NULL, NULL);
    game_state = HF_STATE_SHIP;
    Tick();
    CHECK(access[silo] && Amount(REQUISITION) == 2250);
    game_state = HF_STATE_MISSION;
    Pick(HF_ITEM_AR23_LIBERATOR, HF_STRATAGEM_MS11_SOLO_SILO);
    local_ready = 0;
    MissionStart(&mod, NULL, NULL);
    CHECK(waiting_for_spawn && access[silo]);
    Tick();
    local_ready = 1;
    PlayerSpawn(&mod, &spawn, NULL);
    Tick();
    CHECK(!waiting_for_spawn && access[silo] && deployed_access[silo]);
    CHECK(!access[0] && access[silo]);
    PlayerSpawn(&mod, &spawn, NULL);
    CHECK(deployed_access[silo]);
    MissionEnd(&mod, NULL, NULL);
    CHECK(!access[silo] && !deployed_access[silo]);
    CHECK(!access[0] && !access[silo]);
    game_state = HF_STATE_SHIP;
    Tick();
    CHECK(Amount(REQUISITION) == 2250);

    CHECK(BuyItem(0));
    game_state = HF_STATE_MISSION;
    Tick();
    CHECK(charge.state == CHARGE_IDLE && wallet_writes == 2 && Amount(REQUISITION) == 2250);
    game_state = HF_STATE_SHIP;
    Tick();
    remove_failed = 1;
    CHECK(BuyItem(0));
    Tick();
    CHECK(shop_failed && !inventory_ready && !access[0] && wallet_writes == 2 && Amount(REQUISITION) == 2250);
    shop_failed = 0;
    charge.state = CHARGE_IDLE;
    remove_failed = 0;
    SetAmount(REQUISITION, 749);
    Tick();
    CHECK(!BuyItem(0));
    Put32(manager + INVENTORY_STATUS, 0);
    Tick();
    unsigned balance;
    CHECK(!SmrBalance(&balance) && !BuyItem(0));
    Put32(manager + INVENTORY_STATUS, 2);
    Tick();
    SmrItem item;
    CHECK(!shop_failed && inventory_ready);
    CHECK(SmrShopItem(0, &item) && item.selected && !BuyItem(0));
    SetAmount(REQUISITION, 2250);
    Tick();
    wallet_refused = 1;
    CHECK(BuyItem(0));
    Tick();
    CHECK(shop_failed && !inventory_ready);
    CHECK(!SmrCheckoutComplete());
    CHECK(!BuyItem(0) && !BuyItem(silo));
    CHECK(!access[0] && Amount(REQUISITION) == 1500 && saved_wallet == 2250);
    puts("PASS native shop: native deduction before wallet save, access after success only, partial failures stop shop, Ready gate and mission lifetime");
    TestWalletPersistence();
    TestHostConfig();
    TestPublicConfig();
    TestPublicWallet();
    VirtualFree(image, 0, MEM_RELEASE);
    free(manager); free(history); free(profile);
    return 0;
}
