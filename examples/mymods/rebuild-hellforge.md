# Rebuild HellForge after backend changes

<!-- diataxis: how-to -->

Rebuild the engine after changing the local backend. Run these commands in PowerShell from the repository root,
the folder containing `HellForge.slnx`.

## Requirements

- Windows 10 or 11
- The .NET 10 SDK
- Visual Studio 2022 Build Tools with the C++ workload
- The supported HELLDIVERS 2 build installed through Steam

## Update an existing installation

1. Close the installation's launcher and all running sessions.
2. Replace the example path with the folder containing `hellforge-install.json`, then run:

   ```powershell
   powershell -NoProfile -File .\scripts\Publish-HellForge.ps1 -InstallRoot "C:\Path\To\HellForge"
   ```

3. When the build succeeds, open HellForge as usual.

Publishing builds the engine from the current source and replaces the installation's `app` folder. It leaves the
game, profiles, user data and logs untouched.

## Test from the source checkout

```powershell
powershell -NoProfile -File .\scripts\Build-Engine.ps1
if ($LASTEXITCODE -eq 0) { .\Launch.cmd }
```

The repository launcher uses the engine staged in `artifacts\engine-package\staging`. It does not load an
installation's mods.

## Create an installer

```powershell
powershell -NoProfile -File .\scripts\Package-HellForge.ps1
```

The Windows installer is `artifacts\package\HellForge-Setup.exe`.

## Why the engine must be rebuilt

`Launch.cmd` builds the solution but does not update the staged engine. Do not copy only the backend executable:
the session runner checks the backend folder's digest.

See the [engine build guide](../../docs/engine.md) for more options.
