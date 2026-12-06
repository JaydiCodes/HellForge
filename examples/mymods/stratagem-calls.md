# Call a stratagem without throwing a second beacon

<!-- diataxis: how-to -->

Use the native activation function with a fresh record and `element = -1` to make a second Orbital Railcannon Strike
call at the original beacon's position. The game handles targeting and delivery. This recipe is for solo HellForge
on game build `25480438` with SDK 16 or later. It is not a generic recipe for Eagles, other orbitals, or co-op.

## Run the example

1. Build Spend My Resources:

   ```powershell
   powershell -NoProfile -File scripts\Build-Editor.ps1 -SpendMyResources
   ```

2. With the game closed, install the build from `artifacts\SpendMyResources`.
3. Equip Orbital Railcannon Strike in a regular slot. In solo checkout, open **Stratagems** and buy
   **Super > Follow-up Strike** for the Railcannon. The price comes from `stratagem-upgrades.json`.
4. During the mission, throw a Railcannon beacon in range of suitable targets. Each activation queues one follow-up
   at the same position without another throw or another charge. Set `delay_ms` under the Super tier's `effects`
   to change the default delay of 2,000 ms.
5. Check for two strikes and read `mod-jedsdead.spend-my-resources.log` in the session logs. A payload request in the
   log means native dispatch reached the orbital spawn path. It does not prove that the second strike hit.

## Use the pattern in a mod

Use [the Spend My Resources implementation](SpendMyResources/src/gameplay/railcannon.c) as the example.
Keep the queue and the call on the game thread:

1. Subscribe with `hf_on_stratagem`. In `QueueRailcannon`, require the active upgrade and filter for Orbital
   Railcannon Strike in a solo mission with exactly one player. Copy the event's three position floats by value.
2. Resolve the sole player's Helldiver with `entity_of_network`. Store the entity ID and session version with the
   copied position, not pointers to game objects. Set the deadline relative to the event, not impact.
3. Use `hf_on_game_thread` to check deadlines. Clear pending calls on mission exit. Suppress queuing while submitting
   the follow-up, since activation raises `HF_ON_STRATAGEM` again.
4. Recheck the session and Helldiver, then read the current stratagem manager. Verify the built-in definition through
   the live table, as [`ExtraRow`](SpendMyResources/src/gameplay/extra_slot.c) does. The SDK's `stratagem_row` lookup
   only returns registered mod-added definitions.
5. Resolve `hf_fn_ActivateStratagemBeacon` and skip the call if it is unavailable. Use a fresh record as shown below.
   Log the request or the reason it did not run. Do not subtract a charge or reset a cooldown.

The normal beacon's record is retired after activation. Its pointer, its slot, and any pointers copied out of the
record are not valid inputs for the delayed call.

## Prepare the no-beacon call

For the reviewed Railcannon definition, use an orbital delivery with default origin and call-in types and exactly one
payload. The [SDK signature](../../native/mod-sdk/hellforge_functions.h) names the native entry point. For this build,
the implementation reads the manager pointer from `game.dll + 0x33266B0` and creates a zero-initialized `0x8A8`-byte record
aligned to 16 bytes. Set the Helldiver entity ID at offset `0x3A4`.

```c
_Alignas(16) RailcannonRecord record = {.avatar = avatar};
activate(manager, -1, 0, position, &record,
    HF_STRATAGEM_ORBITAL_RAILCANNON_STRIKE, 0, 0, 0, 0);
```

For this call, `-1` selects the no-slot path. The record supplies attribution, so the separate `thrower` argument is
zero. The four trailing zeroes apply to this recipe, not to other stratagems or calls forwarded through a detour.
Do not substitute a different type without verifying its native inputs and delivery in game.
