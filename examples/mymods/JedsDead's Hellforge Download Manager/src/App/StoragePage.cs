using HellForgeDownloadManager.Core;

namespace HellForgeDownloadManager.App;

// One reading of the manager's storage, largest mod first.
public sealed class StoragePage
{
    public StoragePage(StorageUsage usage, string folder, IShell shell, Func<StoredVersion, Task> delete, Func<bool> ready)
    {
        Total = Sizes.Text(usage.TotalBytes);
        Free = Sizes.Text(usage.FreeBytes);
        Versions = Sizes.Text(usage.VersionBytes);
        Rest = Sizes.Text(usage.RestBytes);
        OtherInstallations = Sizes.Text(usage.OtherInstallationBytes);
        HasOtherInstallations = usage.OtherInstallationBytes > 0;
        Folder = folder;
        Mods = [.. usage.Versions.GroupBy(v => v.Backup.ModId).OrderByDescending(g => g.Sum(v => v.Bytes ?? 0))
            .Select(g => new StoredMod(g.First().ModName, g.Count() == 1 ? "1 version" : $"{g.Count()} versions", Sizes.Text(g.Sum(v => v.Bytes ?? 0)),
                [.. g.OrderByDescending(v => v.Backup.SavedUtc).Select(v => new StoredVersionRow(v, new(() => delete(v), () => !v.InUse && ready())))]))];
        OpenFolder = new(() => shell.OpenFolder(folder));
    }

    public string Total { get; }
    public string Free { get; }
    public string Versions { get; }
    public string Rest { get; }
    public string OtherInstallations { get; }
    public bool HasOtherInstallations { get; }
    public string Folder { get; }
    public IReadOnlyList<StoredMod> Mods { get; }
    public bool IsEmpty => Mods.Count == 0;
    public Command OpenFolder { get; }

    public void RefreshCommands()
    {
        foreach (var version in Mods.SelectMany(m => m.Versions)) version.Delete.Refresh();
    }
}

public sealed record StoredMod(string Name, string Count, string Size, IReadOnlyList<StoredVersionRow> Versions);

public sealed record StoredVersionRow(StoredVersion Stored, Command Delete)
{
    public string Version => Stored.Backup.Version;
    public string Size => Stored.Bytes is { } bytes ? Sizes.Text(bytes) : "File missing";
    public string Detail => $"Saved {Stored.Backup.SavedUtc.ToLocalTime():g}" + (Stored.InUse ? "  ·  needed by an unfinished update" : Stored.Installed ? "  ·  installed now" : "");
}

public sealed partial class MainViewModel
{
    StoragePage? storagePage;

    public Command ShowStorage { get; }
    public Command ShowMods { get; }
    public StoragePage? StoragePage { get => storagePage; private set { if (Set(ref storagePage, value)) Raise(nameof(IsStorageOpen)); } }
    public bool IsStorageOpen => StoragePage != null;

    async Task MeasureStorageAsync()
    {
        var session = state!;
        var usage = await Task.Run(() => Storage.Read(services.Folder.Root, session, services.Disk));
        StoragePage = new(usage, session.Store.BackupFolder, services.Shell, version => FlowAsync("", () => DeleteVersionAsync(version)), () => !IsBusy);
    }

    async Task DeleteVersionAsync(StoredVersion version)
    {
        var note = $"This frees {Sizes.Text(version.Bytes ?? 0)}. You can no longer restore this version from here. The installed mod does not change.";
        if (!await AskAsync(new ApprovalPrompt($"Delete {version.ModName} {version.Backup.Version}?", [], note, "Delete"))) return;
        await replacer!.DeleteBackupAsync(version.Backup);
        Show(inventory); // the rows count what can be restored
        await MeasureStorageAsync();
    }
}
