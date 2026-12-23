# Mod agent requests

<!-- diataxis: reference -->

Copy a request into chat. Replace `<mod>` with a mod name and other placeholders with your values.
These are natural-language prompts, not terminal commands. The first three follow the
[modding instructions](agent-modding-instructions.md); the rest are examples based on local tools, guides and tests.

## Versions and releases

The first three requests cover all mods with manifests unless you name a subset.
Audits include shared dependencies and uncommitted work. A pending version increase counts toward the target.

| Request | Action |
| --- | --- |
| Audit mod versions | Report each baseline commit, current and proposed versions, reasons and files. Flag uncertain baselines. No edits or builds. |
| Update mod versions | Audit, apply warranted bumps and write versioned changelogs. Stop before building. |
| Prepare mods for release | Update versions, build and test affected mods, then verify packaged manifests and changelogs. Do not deploy or publish. |
| Generate a mod changelog for `<mod>` since `<tag or commit>` | Summarize player-visible changes at the manifest version, retain older notes, build and verify the packaged notes. |
| Verify the release package for `<mod>` | Compare packaged files with the source manifest, required assets and release notes. Report missing or stale files. |

Use the highest applicable bump once: patch for fixes or balance changes, minor for features, major for breaking changes or major reworks.
Documentation alone, internal cleanup and reverted changes do not warrant a bump.

## Builds, tests and installation

| Request | Action |
| --- | --- |
| List my mods | Report manifest names, IDs, versions and build requirements. Separate projects without manifests from installable mods. |
| Build `<mod>` | Produce the local package without installing it or changing the version. |
| Build and test `<mod>` | Run the available mod and shared tests. Report failures and anything requiring in-game verification. |
| Test the shared menu | Check menu and frontend behavior, including integration with the mods that use it. |
| Check which mods depend on `<file>` | Trace shared code, assets and packaging inputs to identify affected builds and tests. |
| Deploy mods to `<mods folder>` | With the game closed, run [Deploy-Mods.cmd](Deploy-Mods.cmd). It builds the three prebuilt mods and deploys **all** manifest mods, including Jump Pack. |
| Explain how to rebuild HellForge | Summarize [engine rebuild options](rebuild-hellforge.md) for existing backend changes. This is separate from building mods. |

## Gameplay and configuration

| Request | Action |
| --- | --- |
| Apply these stats to UnBalance Pass: `<JSON>` | Merge specified fields, preserve unrelated overrides, update the [change list](JedsDead's%20Unbalance%20Pass/change-list.md) and validate the result. |
| Audit the UnBalance Pass change list | Compare documented base-game and mod values with the shipped overrides. Check the version and release link. |
| Test UnBalance Pass settings | Check settings, menu integration, passive overrides and projectile swaps. |
| Check upgrade overlap between SMR and UnBalance Pass | Compare effects with either mod alone and both together. Report conflicts separately from [planned behavior](TODO.md). |
| Update SMR defaults for `<setting>` | Change the relevant [Spend My Resources blueprint](SpendMyResources/src/config/blueprints) and check how existing user settings are handled. |
| Test SMR checkout and currency | Check prices, picker quotes, purchases, ledger balances and checkout rendering. |
| Check SMR support for `<modded item>` | Review modded-content registration, pricing and shop tests for that item. |
| Assess an SMR reward for `<event>` | Compare [mission data](SpendMyResources/mission-end-data.md) with current reward logic and identify co-op limitations. |
| Test Jammer Overhaul | Check tower pairs, settings and menu behavior in the Stratagem Jammer Scramble project. |
| Review Jump Pack Rework takeoff | Compare stationary and moving launch behavior against the manifest description. Identify in-game checks. |
| Explain the no-beacon Railcannon follow-up | Review the [solo example](stratagem-calls.md) and its build restrictions. Do not assume it works for Eagles or co-op. |

## Artwork and planning

| Request | Action |
| --- | --- |
| Export game icons from `<installation>` | Extract local icons for artwork using the [rendering guide](create-thumbnail.md). Keep exports local and uncommitted. |
| Render the thumbnail and icon for `<mod>` | Render either or both PNGs from the mod's HTML templates and check the output dimensions. |
| Review outstanding mod tasks | Compare [TODOs](TODO.md) with current code and tests. Separate completed work from open items. |
| Assess feasibility of `<feature>` for `<mod>` | Review design notes, investigations and existing implementations. Report constraints and a test plan without editing design files. |
| Update the README for `<mod>` | Explicitly request player-facing documentation changes. Other requests leave READMEs alone. |
