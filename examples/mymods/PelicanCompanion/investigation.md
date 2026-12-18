# Pelican Companion feasibility

<!-- diataxis: explanation -->

The air-support portion is feasible in principle using existing HellForge code. A new booster and reusable passenger
transport remain unproven, so the complete [design](README.md) is high risk.

This assessment is based on repository source inspection. The proposed mod has not been tested in game.

## Features

- **Deployment and cooldown:** The [Pelican support example](../../mods/stratagem-compendium/src/pelicans.c) already
  orbits and fires. Its extended behavior permits a [600-second hold](../../../native/mod-loader/behaviours.c#L170);
  stratagem settings allow an [8-minute cooldown](../../../docs/modding/content.md#values).
  The hold begins when hovering starts, not at call-down. Deferring departure until the current task finishes needs
  additional logic.
- **Spawn action:** The separate `spawn_pelican` action allows at most
  [120 seconds of hover](../../../native/mod-loader/actions.c#L511). It is host-only, and its extended hover is
  [solo-only](../../../docs/modding/runtime.md#actions). It is not equivalent to the registered support behavior.
- **Support and loiter:** A 100 m orbit around a beacon is within the existing behavior's limits.
  Switching destinations and following the center of all players need custom flight control.
- **Targeting:** The existing custom turret selects targets within
  [120 m in three dimensions](../../../native/mod-loader/behaviour_turret.c#L116). The requested 200 m radius around
  the beacon, beacon priority, and safe targets within 50 m of players need custom targeting logic.
- **Damage and return to destroyer:** [Pre-damage events](../../../docs/modding/runtime.md#game-events) can change or
  cancel hits, providing a possible way to prevent destruction and order departure. Enemy targeting and reliable
  damage thresholds need in-game verification.
- **Booster and commands:** The SDK has no documented way to register a new booster. The
  [booster's granted stratagem field](../../../native/mod-sdk/hellforge_components.h#L3046) is unverified.
  [Spend My Resources](../SpendMyResources/src/gameplay/extra_slot.c#L291) demonstrates granting one extra mission
  stratagem to one player. Identifying the booster owner, granting five commands, and showing them only when available
  need further work.
- **Pickup and redeployment:** The support example uses a delivery Pelican with the extraction Pelican's model.
  That does not establish passenger boarding. Landing, boarding, flying to a second location, and disembarking
  without ending the mission need a prototype.
- **Map ping:** A [teammate-marker RPC](../../../native/mod-sdk/hellforge_rpcs.h#L18982) contains a position, but
  whether it represents the required map ping is unproven. Solo play also needs a local input path.
- **Co-op:** Commands and aircraft state need explicit authority and synchronization.
  The [SDK roadmap](../../../docs/sdk-roadmap.md#co-op-sync-phase-6) says Pelican facing and custom aim height
  currently appear only on the controlling machine.

## Cooldown question

The design gives an 8-minute cooldown and a 10-minute deployment, but also says a 10-minute dismiss reduces the
cooldown by 50% to 4 minutes. It does not define whether those 10 minutes are elapsed or remaining.
It also does not say when the cooldown starts or whether the reduction applies to its base or remaining duration.

## Prototype order

1. Adapt the support Pelican and test a 600-second hold, 100 m orbit, and one-active-aircraft restriction.
2. Before building the booster interface, prove pickup, flight, a second landing, and disembarkation without extraction.
3. Add owner-only commands, damage-triggered return, cooldown adjustments, and co-op synchronization.
