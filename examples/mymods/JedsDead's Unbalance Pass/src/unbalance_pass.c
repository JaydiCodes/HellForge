#include "unbalance_pass.h"
#include <stdatomic.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#define BLUNT_FORCE_MITIGATION 40u
#define KNOCKDOWN_ROW (BLUNT_FORCE_MITIGATION * 16u)

static const struct { HfRef entity; uint32_t projectile; } primarySwaps[] = {
    {HF_ENTITY_AR11_ARBITRATOR, 276},
    {HF_ENTITY_AR61_TENDERIZER, 135},
    {HF_ENTITY_ARGL21_ONETWO, 135},
    {HF_ENTITY_M7S_SMG, 215},
    {HF_ENTITY_MA5C_ASSAULT_RIFLE, 135},
    {HF_ENTITY_R2_AMENDMENT, 305},
    {HF_ENTITY_SMG203_GALLANT, 276},
    {HF_ENTITY_GATLING_SENTRY, 275},
    {HF_ENTITY_AMG43_MACHINE_GUN_SENTRY, 135},
    {0xA32621E3BDE13379ull, 276}, /* AX/AR-23 Guard Dog / gun */
    {0x08F6089289C83D22ull, 275}, /* EXO-45 Patriot Exosuit / right_gun */
    {0xE5F64DCC3BFE9DD1ull, 115}, /* EXO-49 Emancipator Exosuit / left_gun */
    {0xFF9878576A4C543Bull, 115}, /* EXO-49 Emancipator Exosuit / right_gun */
    {0x4DF41F84668D07FBull, 276}, /* M-103 Supply FRV / gun */
    {HF_ENTITY_SMG32_REPRIMAND, 135},
    {HF_ENTITY_SMGFLAM34_STOKER, 215},
    {HF_ENTITY_GL21_GRENADE_LAUNCHER, 89},
    {HF_ENTITY_RL77_AIRBURST_ROCKET_LAUNCHER, 36},
};

/* The standard-ammo delta overrides the Dominator's ProjectileWeapon field when the game builds the weapon. */
static const HfStat dominatorProjectile = {
    "EntityDelta", "321:0", 0xA103FE63AC6F7614ull, 91, 164784, HF_TYPE_U32
};

static atomic_int requested = UNBALANCE_DEFAULT_MITIGATION;
static atomic_int mitigationState = UNBALANCE_WAITING;
static atomic_int swapsRequested = 1;
static int swapsApplied; /* what UpdateSwaps last wrote; nothing is applied before the first tick */
static int dominatorApplied, dominatorNeedsRelease, dominatorPackage, dominatorFailed, dominatorWaitNoted;
static float dominatorDelay, dominatorWait;
static int overrideActive;

void UnbalanceRequestMitigation(int percent)
{
    atomic_store(&requested, percent < 0 ? 0 : percent > 100 ? 100 : percent);
}

void UnbalanceSetProjectileSwaps(int enabled)
{
    atomic_store(&swapsRequested, enabled != 0);
}

UnbalanceMitigationState UnbalanceMitigationStatus(void)
{
    return (UnbalanceMitigationState)atomic_load(&mitigationState);
}

static void UpdateMitigation(HfMod* mod, const HfPassives* passives, int readable)
{
    const HfApi* api = HF_API(mod);
    int solo = readable && passives->players == 1;
    int wanted = solo ? atomic_load(&requested) : UNBALANCE_DEFAULT_MITIGATION;
    UnbalanceMitigationState state = solo ? UNBALANCE_SOLO :
        readable && passives->players > 1 ? UNBALANCE_COOP : UNBALANCE_WAITING;
    const HfField field = HF_FIELD(PassiveModifier, value);
    HfLiveValue current;
    if (solo)
    {
        const HfValue value = HF_F32((100 - wanted) / 100.0);
        if (!api->get_live(mod, KNOCKDOWN_ROW, &field, &current))
            state = UNBALANCE_WAITING;
        else if (!overrideActive || fabs(current.now.number - value.number) > 0.000001)
        {
            if (api->set_live(mod, KNOCKDOWN_ROW, &field, &value, HF_LIVE_SHARED))
                overrideActive = 1;
            else
                state = UNBALANCE_REFUSED;
        }
    }
    else if (overrideActive)
    {
        /* Release only this override, leaving the stats file and other mods in place. */
        if (api->set_live(mod, KNOCKDOWN_ROW, &field, NULL, HF_LIVE_SHARED))
            overrideActive = 0;
        else
            state = UNBALANCE_RESTORE_REFUSED;
    }
    atomic_store(&mitigationState, state);
}

static void UpdateDominator(HfMod* mod, int wanted, float dt)
{
    const HfApi* api = HF_API(mod);
    if (dominatorFailed || (wanted ? dominatorApplied : !dominatorNeedsRelease)) return;
    dominatorWait += dt;
    if (dominatorDelay > 0)
    {
        dominatorDelay -= dt;
        if (dominatorDelay > 0) return;
    }
    if (wanted && !dominatorPackage)
    {
        int state = api->load_package(mod, 0x9514615D563612F1ull);
        if (!state)
        {
            dominatorFailed = 1;
            api->log(mod, "Dominator projectile: Bolt Pistol package refused; toggle projectile swaps to retry");
            return;
        }
        if (state == HF_PACKAGE_RESIDENT) dominatorPackage = 1;
    }
    HfLiveValue current;
    if ((wanted && !dominatorPackage) || !api->get_stat(mod, &dominatorProjectile, &current))
    {
        if (dominatorWait >= 30 && !dominatorWaitNoted)
        {
            api->log(mod, "Dominator projectile: still waiting for the ammunition data or Bolt Pistol package");
            dominatorWaitNoted = 1;
        }
        dominatorDelay = 2.0f;
        return;
    }
    const HfValue value = HF_U32(HF_PROJECTILE_P40K_BOLT_PISTOL);
    int result = api->set_stat(mod, &dominatorProjectile, wanted ? &value : NULL, 0);
    dominatorApplied = result && wanted;
    dominatorNeedsRelease = !result || wanted;
    if (!result)
    {
        dominatorDelay = 5.0f;
        return;
    }
    api->log(mod, "Dominator projectile swap %s; expected after re-equipping or respawning", wanted ? "on" : "off");
}

/* Live edits let the F7 menu release the swaps without changing other mods' values. */
static void UpdateSwaps(HfMod* mod, float dt)
{
    int wanted = atomic_load(&swapsRequested);
    const HfApi* api = HF_API(mod);
    if (wanted == swapsApplied) { UpdateDominator(mod, wanted, dt); return; }
    dominatorFailed = dominatorWaitNoted = 0;
    dominatorDelay = dominatorWait = 0;
    const HfField projectile = HF_FIELD(ProjectileWeapon, projectile);
    const HfField rounds = HF_FIELD(WeaponRounds, primary_projectile);
    const HfValue constitution = HF_U32(305);
    const size_t primaryCount = sizeof primarySwaps / sizeof primarySwaps[0];
    size_t refused = 0;
    for (size_t i = 0; i < primaryCount; i++)
    {
        const HfValue value = HF_U32(primarySwaps[i].projectile);
        if (!api->set_live(mod, primarySwaps[i].entity, &projectile, wanted ? &value : NULL, 0)) refused++;
    }
    if (!api->set_live(mod, HF_ENTITY_R2124_CONSTITUTION, &rounds, wanted ? &constitution : NULL, 0)) refused++;
    swapsApplied = wanted;
    const size_t editCount = primaryCount + 1;
    api->log(mod, "Projectile swaps %s: %zu %s, %zu refused", wanted ? "on" : "off",
        editCount - refused, wanted ? "applied" : "released", refused);
    UpdateDominator(mod, wanted, dt);
}

static void CheckPassives(HfMod* mod, float dt, void* user)
{
    static float elapsed = 0.25f;
    static char previous[256];
    char status[256];
    HfPassives passives;
    const HfApi* api = HF_API(mod);

    elapsed += dt;
    if (elapsed < 0.25f) return;
    UpdateSwaps(mod, elapsed);
    elapsed = 0.0f;

    int readable = api->get_passives(mod, &passives);
    UpdateMitigation(mod, &passives, readable);
    if (passives.want_armor != HF_PASSIVE_KIT || passives.want_second != BLUNT_FORCE_MITIGATION)
        snprintf(status, sizeof status, "override changed by another caller (armor %u, second %u): %s",
            passives.want_armor, passives.want_second, passives.status);
    else
        snprintf(status, sizeof status, "%s%s", readable ? "" : "record unreadable: ", passives.status);

    if (strcmp(status, previous))
    {
        api->log(mod, "Blunt-Force Mitigation: %s", status);
        memcpy(previous, status, strlen(status) + 1);
    }
}

int UnbalanceInit(const HfApi* api, HfMod* mod)
{
    if (api->version < 9 || api->size < offsetof(HfApi, set_stat) + sizeof api->set_stat || !api->set_stat ||
        !api->get_stat || !api->load_package ||
        !api->set_passives || !api->get_passives || !api->set_live || !api->get_live || !api->on_game_thread)
    {
        api->log(mod, "UnBalance Pass requires the SDK 9 passive, game-thread and live stats APIs");
        return 1;
    }
    if (!api->set_passives(mod, HF_PASSIVE_KIT, BLUNT_FORCE_MITIGATION))
    {
        api->log(mod, "Could not request Blunt-Force Mitigation as the second passive");
        return 1;
    }
    if (!api->on_game_thread(mod, CheckPassives, NULL))
    {
        api->log(mod, "Could not monitor the passive override; releasing it");
        if (!api->set_passives(mod, HF_PASSIVE_KIT, HF_PASSIVE_KIT))
            api->log(mod, "Could not release the passive override");
        return 1;
    }
    api->log(mod, "Requested Blunt-Force Mitigation as the second passive; solo only");
    return 0;
}

#ifndef UNBALANCE_OVERLAY
HF_MOD_EXPORT int hellforge_mod_init(const HfApi* api, HfMod* mod)
{
    return UnbalanceInit(api, mod);
}
#endif
