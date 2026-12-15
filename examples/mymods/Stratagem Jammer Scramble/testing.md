# Test the Stratagem Jammer Overhaul
<!-- diataxis: how-to -->

Enable the same mod version on every client in a private HellForge lobby. Use a mission with a regular Automaton Stratagem Jammer tower.

1. On both clients, check `mod-jedsdead.jammer-overhaul.log` for `tower <id> paired with mount <id>` and `250 m area active`. IDs are local to each client. The mod waits for the mount's assets before spawning.
2. For an isolated tower, check scrambled arrows between 50 m and 250 m from its base and normal arrows beyond 250 m. Use points at similar elevation because the radius is three-dimensional.
3. Shut down the tower. Verify normal arrows at a spot that was scrambled just before shutdown. Check that each client removed its own paired mount, including a client that joined after deployment.
4. If two towers overlap, shut down just one. Check that its paired mount disappears and the other tower still scrambles codes. Destroying a tower should also remove its mount.
5. In a mission with a vanilla Factory Strider scrambler, check that it still scrambles within 150 m and not beyond it. Stay outside all tower ranges for this check.

The mount spawns automatically and does not apply a status effect. If the log reports unavailable assets or a refused spawn, the mod does not substitute a vanilla mount or change the Strider's radius.
