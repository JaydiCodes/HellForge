# Stratagem Jammer investigation
<!-- diataxis: explanation -->

The regular Automaton tower pulses its **50-300 m hard block** once a second, favoring values near 50 m.
Each additional active tower adds 60 m to the hard-block cap and the **300 m code-scramble radius**.
The hard-block minimum stays at 50 m. When towers go offline, the mod rescales the current roll to the lower cap.
Vanilla Factory Strider scramblers keep their **150 m** range.

## What is confirmed

| Finding | Evidence |
| --- | --- |
| The tower's native hard-block radius can be edited live. | Each distance check reads the tower's type record. The radius uses 3D distance. The live enabled flag, not the spawn setting, tells us whether the tower is jamming. |
| A Factory Strider scrambler mount works without its hull. | The standalone mount scrambled arrows nearby. Arrows were normal beyond 150 m and returned to normal inside that range once the mount was removed. |
| Scrambling does not need status injection. | The native area changes the input code without applying a status. Direct injection of status 63 caused crashes and is not part of the mod. |
| The tower-only mount owns its scramble record. | The loader gives the clone private records in all eight components. The scramble check reads the clone's area record on each query. |
| The live blocker list can be inspected. | Two read-only snapshots found zero blockers and zero scramble areas in the inspected mission. That mission did not exercise automatic pairing. |

## How v0.2.0 works

[The mod code](src/jammer_scramble.c) targets SDK 16 and game build `25480438`. It scans for active
`cy_stratagem_blocker` towers throughout the mission and spawns one local mount at each tower's world-space root.
It retains each returned mount ID until the mount can be identified. A disabled or missing tower removes only its own
locally authoritative mount, so overlapping towers cannot remove each other's mounts.

The mod updates the clone's private area record as the number of active towers changes, without respawning surviving mounts.
It requests package `0xA2A2EB28BC511575` and waits for both the package and the mount's unit before spawning.
The vanilla Strider's area record is never edited.

Each modded client mirrors the tower's replicated on/off state and requests its own mount.
The hard-block pulse is drawn locally, so its timing and radius can differ across clients.

## Next steps

1. Keep multiplayer enabled and deploy alone in an Automaton mission with a known active tower. Check the mod log
   for the package request, `tower <id> paired with mount <id>`, and `scramble area active`.
2. Follow the [live test guide](testing.md) for the changing boundaries and cleanup. Confirm the same spot returns to
   normal after shutdown, and that disabling one tower does not remove another tower's mount.
3. If a known active tower produces no pair, check its live enabled flag and the mod's readiness messages.
   Distinguish an undetected tower from a private-record, asset, or spawn refusal before changing the code.

The proposed 20% failure chance for thrown stratagems landing within 100 m is separate. The landing position is
available, but no cancellation path has been verified. A timed weather controller uses the hard-block component,
but the specific Ion Storm settings are unconfirmed.
