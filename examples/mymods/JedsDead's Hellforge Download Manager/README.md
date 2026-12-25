# JedsDead's HellForge Download Manager

<!-- diataxis: how-to -->

A Windows app that checks your installed HellForge ZIPs for updates on Nexus Mods and installs the ones you approve.
HellForge still handles activation, load order, building and playing.

## Update your mods

1. Start `HellForgeDownloadManager.exe` and choose your HellForge folder.
2. Select **Nexus account** and paste your personal API key. It is kept in Windows Credential Manager.
3. Select **Check all**.
4. Select **Update** on a mod, or **Update all**, and approve the listed files.
5. Without Nexus Premium, download each file in the browser page that opens. Then select **Choose downloaded ZIP**.

Close your HellForge session first. The list and updates wait until it has ended.

## Work with some mods only

Select rows as in Windows Explorer. The two buttons then name the selection, such as **Check 3 mods**.

| To | Do this |
|---|---|
| Select one mod | Click its row |
| Add or remove one | Hold Ctrl and click, or use its tick box |
| Select a range | Click the first, then hold Shift and click the last |
| Select by dragging | Press on a row or an empty place and drag. Hold Ctrl to keep the earlier selection |
| Select all, or none | Press Ctrl+A, or Esc |

To check one mod without selecting it, select **More**, then **Check for updates**.

## What each status asks of you

| Status | What to do |
|---|---|
| Update available | The author linked a newer file to yours. Select **Update**. |
| Review files | The page changed, but no file is linked as your update. Choose a file, or stay on your version. |
| Choose file | Say which file on the page you installed. |
| Not linked | Paste the address of the mod's Nexus page. |
| New version | Select **Get it**, then install the download with HellForge's **Add mods**. |
| Manual | The manager can't update this mod. The row says why, and offers **Link page** where that helps. |
| Could not check | Nexus did not answer, refused the key or reached its request limit. Nothing is known about updates. |

HellForge keeps cosmetic packs, `.rar` and `.7z` mods as folders, so the manager can't replace, back up or restore them.
Link a folder mod's Nexus page and a check tells you when it has a new version. Mods that come with HellForge
update with it.

## Go back to an earlier version

Select **More**, then **Restore previous version**. The manager keeps every version it replaces.

If an update is interrupted, the manager checks the installed file when you open it again. It offers the backup when the
mod is missing.

## Check the storage used

Select **Storage** on the left to see how much space the manager uses and which versions of each mod it keeps.
Nothing is deleted automatically. To free space, select **Delete** on a version you no longer need.

## Where files are kept

Everything is in `%LocalAppData%\JedsDead\HellForgeDownloadManager`, separate for each installation: links, backups and
the log. The log leaves out keys and signed download links.

Earlier versions are in `installations\<installation>\backups\<mod>`, as the original ZIPs. **Open folder** on the
Storage page takes you there. Delete them on that page, so that the manager's list stays right.

## Build and test

You need the .NET 10 SDK. Run this in this folder to test the app and compile it into one EXE:

```text
powershell -ExecutionPolicy Bypass -File Build-Exe.ps1
```

The result is `bin\HellForgeDownloadManager.exe`. It needs no .NET and no other files, so you can move it anywhere.
Close the app before you build again.

- To share the app, add `-Zip`. This also makes `bin\HellForge Download Manager <version>.zip`, with a
  [README for players](package/README.txt) and the licences of the included libraries.
- Raise the version in `Directory.Build.props` before you share a new build.
- To run the tests alone, use `dotnet run --project tests`. To build without them, add `-SkipTests`.
- To change the icon, edit and run `Build-Icon.ps1`, then build again.
- Set `HFDM_TEST_HELLFORGE` to a HellForge installation to test against its real CLI. The test copies the program and
  leaves that installation unchanged.
- Set `HFDM_TEST_PICTURES` to a folder to keep pictures of the windows.

Personal API keys are for private testing. Register the app with Nexus Mods before a public release, as its
[API policy](https://help.nexusmods.com/article/114-api-acceptable-use-policy) asks.
