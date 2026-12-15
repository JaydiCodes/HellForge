# Stratagem Jammer investigation
<!-- diataxis: explanation -->

The regular Automaton tower keeps a **50 m hard block** and gets a separate **250 m code-scramble area**.
Vanilla Factory Strider scramblers keep their **150 m** range. The remaining test is to verify the automatic mount
lifecycle in a mission with a known active tower, with multiplayer enabled and only one player present.

## What is confirmed

| Finding | Evidence |
| --- | --- |
| The tower's native hard-block radius can be edited. | A stats edit worked in game. The radius uses 3D distance. The tower's live enabled flag, not its spawn setting, tells us whether it is jamming. |
| A Factory Strider scrambler mount works without its hull. | The standalone mount scrambled arrows nearby. Arrows were normal beyond 150 m and returned to normal inside that range once the mount was removed. |
| Scrambling does not need status injection. | The native area changes the input code without applying a status. Direct injection of status 63 caused crashes and is not part of the mod. |
| The tower-only mount can own its own scramble record. | The loader registered the cloned mount with private records in all eight components, including the scramble area. This does not yet prove a live 250 m area. |
| The live blocker list can be inspected. | Two read-only snapshots found zero blockers and zero scramble areas in the inspected mission. That mission did not exercise automatic pairing. |

## How v0.2.0 works

[The mod code](src/jammer_scramble.c) targets SDK 16 and game build `25480438`. It scans for active
`cy_stratagem_blocker` towers throughout the mission and spawns one local mount at each tower's world-space root.
It pairs exact tower and mount IDs so overlapping towers cannot remove each other's mounts.

The mod checks that the clone has a private area record before setting 250 m. It requests package
`0xA2A2EB28BC511575` and waits for both the package and the mount's unit to be resident before spawning. The
vanilla Strider's area record is never edited.

Each modded client mirrors the tower's replicated on/off state and manages its own mount. No mount is replicated
by the mod. The code has no player-count gate and does not require multiplayer to be disabled. Co-op with a
second client remains untested.

## Next steps

1. Keep multiplayer enabled and deploy alone in an Automaton mission with a known active tower. Check the mod log
   for the package request, `tower <id> paired with mount <id>`, and `250 m area active`.
2. Follow the [live test guide](testing.md) for the 250 m boundary and cleanup. Confirm the same spot returns to
   normal after shutdown, and that disabling one tower does not remove another tower's mount.
3. If a known active tower produces no pair, check its live enabled flag and the mod's readiness messages.
   Distinguish an undetected tower from a private-record, asset, or spawn refusal before changing the code.

The proposed 20% failure chance for thrown stratagems landing within 100 m is separate. The landing position is
available, but no cancellation path has been verified. A timed weather controller uses the hard-block component,
but the specific Ion Storm settings are unconfirmed.
