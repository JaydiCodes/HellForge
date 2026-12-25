# Implement JedsDead's HellForge Download Manager

<!-- diataxis: how-to -->

Build a Windows companion that checks installed HellForge ZIPs for Nexus updates, asks before downloading and hands approved replacements to HellForge. Prove one complete update and rollback before adding batch downloads.

Follow the [design](DESIGN.md) and the [HellForge CLI contract](../../../docs/external-launchers.md). Leave mod activation, load order, building, deployment and game launch to HellForge.

## 1. Prove the update path

- [x] Use a disposable installation with an existing gameplay ZIP and a second version with the same manifest ID. Record its enabled state, order and archive hash.
- [x] Run the installed `app\cli\HellForge.Cli.exe` with `status`, then `mods`. Capture sanitized JSON fixtures, including a disabled mod and a warning.
- [x] Install the second ZIP with `mod-add --file <absolute-path>`. Repeat with the original ZIP. Verify one entry, expected bytes, enabled state and order after each operation.
- [ ] Test [Nexus mod 20083](https://www.nexusmods.com/helldivers2/mods/20083) with a personal test account. Check file variants, update links, archive format and the relationship between Nexus and manifest versions.
- [ ] Confirm which metadata identifies the selected download and whether the game offers manager downloads. Use another accessible HellForge ZIP if the example is unavailable.

**Exit when** a disposable install survives both directions and a real Nexus file can be matched to an installed ZIP. Record any unsupported cases as manual actions in the UI.

## 2. Set up the application and local inventory

- [x] Create a standalone .NET 10 solution here with `App`, `Core`, `Adapters` and `Tests` projects. Use Avalonia to match the existing launcher. Keep HellForge integration behind the installed CLI.
- [x] Look for HellForge under Windows' Documents known folder and the user profile. Offer Browse for custom locations. Validate the installation marker, CLI and `status` before remembering the selection.
- [x] Run CLI commands with separate arguments and capture JSON, exit code and standard error. Handle missing commands, malformed output and paths containing spaces or apostrophes.
- [x] Check session state before refreshing. The [mods command](../../../src/HellForge.Cli/Launch.cs) can process dropped archives. Defer refresh and installation during play.
- [x] Read `mods[]` and `problems[]`. Show ID, name, version, source URL, archive and eligibility. Allow replacement only for removable, supported gameplay ZIPs with an unambiguous ID.
- [x] Store mappings, staged files and backups under `%LocalAppData%\JedsDead\HellForgeDownloadManager`, isolated by installation. Write JSON through a temporary file and atomic replacement.

**Exit when** a user can select a custom installation, restart and see the correct inventory offline. Folder mods, bundled mods, cosmetic packs and conflicting entries must explain why they need manual handling.

## 3. Match Nexus files and check updates

- [x] Add a Nexus client using [Nexus API methods](https://github.com/Nexus-Mods/node-nexus-api/blob/master/docs/classes/_nexus_.nexus.md). Identify the application and version in requests. Store credentials in Windows Credential Manager and redact keys and signed URLs from logs.
- [x] On **Check updates**, reuse confirmed mappings. Otherwise parse a trusted Nexus Helldivers 2 URL from the manifest or accept a pasted page URL.
- [x] Use the original ZIP's MD5 for Nexus lookup when needed. Ask the user to resolve multiple matches or pick a variant. Use SHA-256 separately to detect local file changes.
- [x] Save the installation, HellForge ID, archive hash, manifest version, Nexus game, mod ID, file ID, variant and Nexus file version. Reconcile external changes before reusing a mapping.
- [x] Follow explicit file replacements for the chosen variant. If the chain branches or only a page version changes, show **Review files**. Never choose by upload date alone.
- [x] Cache results per Nexus page for each check. Respect rate limits and distinguish unavailable data from **Current**. Keep local inventory available if authentication expires.

**Exit when** a new optional file cannot trigger a main-file update. Test missing URLs, duplicate matches, nonnumeric versions, removed files, expired credentials and rate limits with fixtures.

## 4. Deliver the first usable update

- [x] Show installed and available versions, source, status and one action per row. Summarize available updates in the window. Ask for approval with the exact file, variant and version.
- [x] For free accounts, open the selected Nexus file in the browser. Offer **Choose downloaded ZIP**. Suggest matching completed downloads only during an approved request and leave the user's original intact.
- [x] Copy the selected ZIP into private staging outside `mods`. Verify its Nexus file identity and expected HellForge ID before calling the CLI. Reject partial downloads, mismatches and ambiguous archives.
- [x] Start with one root `hellforge-mod.json` per ZIP. Limit manifest reads and reject conflicting manifests or nested archives. Direct unsupported formats to HellForge's Add mods action.
- [x] Serialize replacements. Recheck session state, installed ID and old hash immediately before writing. Stop if anything changed since approval.
- [x] Copy the current ZIP to a verified backup and persist a pending operation before invoking `mod-add`. Abort if the backup fails. [ModInstaller.Add](../../../src/HellForge.Core/ModInstaller.cs) deletes the old copy before copying its replacement.
- [x] Refresh inventory and verify the new ID and archive hash. Only then commit the new mapping, clear the pending operation and report success.
- [x] On failure or restart, compare installed bytes with both hashes. Finalize a completed update, clear an unchanged attempt or offer restoration if missing. Require review for unexpected bytes.
- [x] Implement **Restore previous version** through the same verified CLI path. Keep every prior ZIP until the user deletes it on the Storage page. Never delete a backup needed by a pending operation.

**Exit when** a free user can check, approve, download, update and restore one mod. Test cancellation, a wrong ZIP, insufficient disk space, CLI failure after deletion and interruption before recording success.

## 5. Reduce download friction and prepare distribution

- [x] For eligible Premium accounts, request a fresh download link after approval. Stream to a partial file with progress and cancellation. Reuse the same validation and recovery path.
- [x] Add **Update selected** with one confirmation listing all files. Process each independently, pause for browser steps when necessary and report failures per mod.
- [ ] Consider optional `nxm://` support only after confirming game support and testing coexistence with existing managers. Keep browser downloads available.
- [ ] Follow the [Nexus API policy](https://help.nexusmods.com/article/114-api-acceptable-use-policy). Use personal keys for private testing. Submit a working build for registration before public release and integrate registered sign-in.
- [ ] Publish a self-contained Windows x64 build. Test on a clean machine with redirected Documents, a custom installation and both account types. Keep live account tests separate from automated tests.

**Exit when** a clean installation can complete the applicable download flow without manual file placement. Confirm no credentials ship in artifacts and no version history appears inside HellForge's mod list.

## Coordinate optional subagents

The implementation lead may spawn (Sonnet 5.6) subagents as needed. Complete phase 1 first, then agree on shared records and interfaces for inventory, Nexus file selection, staged downloads and installation results.

| Owner | Work area | Hand-off |
|---|---|---|
| Lead | Solution, shared contracts, integration and release | Own project files, review changes and run end-to-end tests |
| HellForge agent | CLI adapter, ZIP validation, backup and recovery | Disposable-install tests and failure fixtures |
| Nexus agent | Account access, matching, update selection and downloads | Sanitized fixtures and fake HTTP tests |
| Desktop agent | Inventory, linking, approval, progress and recovery screens | UI tests against fake adapters |

Run independent work in parallel after contracts stabilize. Give each agent its own test files. Keep live credentials and real installation changes with the lead. Integrate the browser flow before Premium and batch features.

Run the solution tests and both repository lints before hand-off. Keep the original design and unrelated mod projects unchanged.
