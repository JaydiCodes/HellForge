<!-- diataxis: how-to -->
# Migrate UnBalance Pass to reversible live stats

Let players enable and undo JUP changes on the Destroyer without restarting. Keep [hellforge-stats.json](hellforge-stats.json) as the editable build source. Use the existing SDK without changing the loader or backend.

## 1. Generate the live definitions

- [x] Extend the JUP build in [Build-Editor.ps1](../../../scripts/Build-Editor.ps1) to resolve the JSON through HellForge's `StatsData` parser and current game schema.
- [x] Generate typed definitions grouped by section and target. Preserve menu keys, value types, application timing and shared flags. Leave base-game sharing intact.
- [x] Map component and table edits to `set_live` and entity deltas to `set_stat`. Resolve stable stratagem IDs to runtime types using supported mappings.
- [x] Fail the build on missing mappings, unsupported types or duplicate destinations. Report the section, target and field. Compare generated values and destinations against the parser output.

Use these counts as the migration baseline, not permanent limits. Static matches do not prove the game accepts each write.

| SDK route | Immediate | Respawn or rebuild | Next mission | Total |
| --- | ---: | ---: | ---: | ---: |
| `set_live` | 510 | 374 | 8 | 892 |
| `set_stat` | 0 | 19 | 0 | 19 |
| Total | 510 | 393 | 8 | 911 |

## 2. Transfer ownership from the stats file

- [x] Embed the generated definitions in the DLL. Stop shipping, regenerating or deleting the installed stats file from the menu. Remove stale copies from build output and check the archive.
- [x] Require a clean mod upgrade before launch. Preserve user settings and back up any custom stats file outside the installation. Never remove the repository source.
- [x] Detect a leftover installed stats file. Warn that the loader may already have applied it and require a clean restart before enabling live controls.
- [x] Load existing master, section, target, projectile, mitigation and key settings. Retire pending file writes without losing saved selections.

## 3. Apply and release changes on the game thread

- [x] Wait for the Destroyer and required tables. Apply saved selections on first readiness. Track applied edits separately from requested settings and reconcile only differences.
- [x] Release disabled edits with a null value, not a hard-coded vanilla value or forced base reset. Preserve other mods' underlying edits.
- [x] Coordinate the mitigation slider and perk default through one writer. Respect solo and co-op rules. Disabling the perk or master switch must release both effects.
- [x] Gate projectile swaps through the master, weapons and swaps switches. Preserve individual choices when a parent switch is off.
- [x] On refusal, identify the failed field, roll back the toggle where possible and surface any remaining mismatch. Never report a partial application as successful.

## 4. Restrict configuration to the Destroyer

- [x] Disable balance controls outside `HF_STATE_SHIP`, including unknown state. Recheck on the game thread before committing requests. Reject stale requests without changing saved choices.
- [x] Keep applied changes active through missions. Do not reset them when leaving the ship. Reconcile on return, including reloaded data.
- [x] Replace restart guidance with the ship restriction and timing hints. Explain when changes require re-equipping, respawning or starting another mission.

## 5. Verify before release

Run the automated checks with `powershell -NoProfile -File scripts\Build-Editor.ps1 -UnbalancePass -Test`.

- [x] Cover nested toggles, repeated cycles, mitigation, refused writes, ship transitions and persistence in the settings and gameplay fixtures.
- [x] Check fresh installs and upgrades with existing disabled selections in the fixtures. Confirm no stats file is packaged or regenerated.
- [ ] In game, compare all enabled values with the JSON pass. Disable all changes and compare against a no-JUP baseline. Repeat with another mod supplying an underlying value.
- [ ] Test individual targets and sections, including an attachment, a stratagem and a perk. Verify each timing category at its effective point and confirm mission controls cannot change settings.
- [ ] After disabling changes, verify restored difficulty values in the next mission and original projectile behavior in co-op.
- [ ] Block release on unexplained refusals, missing edits or failed restoration.
