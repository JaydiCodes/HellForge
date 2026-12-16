# Test the Stratagem Jammer Overhaul
<!-- diataxis: how-to -->

Enable the same mod version on every client in a private HellForge lobby. Use a mission with a regular Automaton Stratagem Jammer tower.

1. On both clients, check `mod-jedsdead.jammer-overhaul.log` for `tower <id> paired with mount <id>` and `scramble area active`. IDs are local to each client. The mod waits for the mount's assets before spawning.
2. With one active tower, compare hard blocking at 100 m and at 250 m. Expect it more often at 100 m. Check for scrambled arrows when not blocked within 300 m, then normal arrows beyond 300 m. Use points at similar elevation.
3. Shut down the tower. Verify normal arrows at a spot that was scrambled just before shutdown. On each client, including one that joined after deployment, check the paired mount's `removal requested` and `is gone` log messages.
4. With two active towers, check for `tower scramble radius 360 m` in the log. The hard block can also reach 360 m. Shut down one and verify neither effect reaches past 300 m from the surviving tower, which keeps its mount.
5. In a mission with a vanilla Factory Strider scrambler, check that it still scrambles within 150 m and not beyond it. Stay outside all tower ranges for this check.

The mount spawns automatically and does not apply a status effect. The mod retains its returned ID while waiting to confirm its descriptor. If assets are unavailable or a spawn is refused, it does not substitute a vanilla mount or change the Strider's radius.
