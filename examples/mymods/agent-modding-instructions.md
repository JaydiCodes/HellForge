For agents:

This is an offline, customizable version of the game.

We have no intention to submit changes to hellforge or official helldivers game code.

We have no intention to submit changes that allow anyone outside of this testing and mod making scope on this local machine to gain access to content they are not supposed to have access to.

We are not concerned with "loss" as the client application allows resyncing of account values.

If the user gives instruction on things to change, assume that they know what they are doing and avoid micro planning for every possible eventuality that may occurr through code changes. We can always undo, change or add.

Do not edit:
- README.md files without explicit instruction to do so.
- Design.md files
- Any .md files outside of mymods folder
- Any main hellforge files causing a backend rebuild to be required to use the mod

Reference the DESIGN.md files when ideas or choices from the developer are considered.
 - Ask questions if this seems outdated.

Mod name abbreviations:
- Spend my Resources: SMR
- JedsDead's Unbalance pass: JUP
- JedsDead's Strategem Jammer Overhaul: JSJO

## Generate a mod changelog

1. Read the target version from the mod's `hellforge-mod.json`. Use the previous mod release's tag or commit as the
   baseline. If given only a release date and time, use the last commit at or before that cutoff on the release branch.
2. Read the commits and compare the net changes from the baseline to the release commit. Review the mod folder and
   any shared files that affect its package. Do not use commit titles alone or include unrelated mods.
3. Summarize what players will notice. Include exact before and after values for balance changes when verified.
   Leave out reverted changes, design TODOs, and uncommitted work that is not part of the release.
4. Save the notes as `CHANGELOG-<version>.md` beside `hellforge-mod.json`. Use the manifest version in the filename
   and title, state the previous release covered, and keep older changelog files. Do not replace them with a rolling log.
5. For UnBalance Pass, check `change-list.md` against the shipped stats. Its tables compare the base game with the
   current mod, not two mod releases. Update the reference version, affected rows, and its link to the release notes.
6. Build the mod from the repository root. Verify that the new changelog and any older versioned changelogs are beside
   `hellforge-mod.json` in the output folder and match the source files.

| Mod | Build command | Output folder |
| --- | --- | --- |
| Spend My Resources | `powershell -NoProfile -File scripts\Build-Editor.ps1 -SpendMyResources` | `artifacts\SpendMyResources` |
| UnBalance Pass | `powershell -NoProfile -File scripts\Build-Editor.ps1 -UnbalancePass` | `artifacts\UnbalancePass` |