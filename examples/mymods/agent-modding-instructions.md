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

## Mod version audit

Use these requests for all mods under `examples/mymods` unless the user names a subset.

| Request | Action |
| --- | --- |
| Audit mod versions | Report only. Do not edit files or build. |
| Update mod versions | Audit, update affected manifests and write versioned changelogs. Stop before the build step. |
| Prepare mods for release | Update versions, build and test affected mods, then verify packaged manifests and changelogs. |

1. Discover each `hellforge-mod.json`. Compare its working version with the index and `HEAD`.
2. Follow manifest renames through Git history. Find the most recent commit that changed the version field, not just the file.
   Use that commit's tree as the baseline, including the changes shipped in that commit.
   For a new mod without a confirmed release, report the initial version for review rather than bumping it.
3. Compare the baseline with the working tree, including staged, unstaged and relevant untracked files.
   Check shared code, assets and packaging changes for each mod that consumes them.
   Inspect net changes, not just commit messages. Ignore reverted changes, unrelated work, documentation alone and behavior-neutral cleanup.
4. Apply only the highest matching increment once per mod. Reset lower components to zero.

   | Increment | Changes |
   | --- | --- |
   | Major | Breaking changes or major reworks |
   | Minor | New features or mechanics |
   | Patch | Bug fixes, compatibility fixes or balance adjustments |
   | None | No change to shipped behavior or compatibility |

5. Report each mod's baseline commit, current and proposed versions, reasons and supporting files.
   Distinguish uncommitted work. Flag missing or ambiguous baselines instead of guessing.
6. Treat an uncommitted version increase as a pending release. Calculate the target from the committed version, never from the pending version.
   Reuse a sufficient pending bump and refresh its notes. Flag conflicting versions or existing released notes for review rather than overwriting them.
7. For updates, follow the changelog procedure below using the audit baseline. Include uncommitted changes intended for this release.
   Keep the version bump and its changes together in the same release commit. Do not commit unless asked.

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