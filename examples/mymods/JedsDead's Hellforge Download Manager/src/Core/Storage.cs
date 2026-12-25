namespace HellForgeDownloadManager.Core;

// Bytes: null when the file is gone from the disk. InUse: an unfinished update may still need it.
public sealed record StoredVersion(Backup Backup, string ModName, long? Bytes, bool Installed, bool InUse);

// VersionBytes: this installation's kept versions. OtherInstallationBytes: everything kept for other HellForge folders.
public sealed record StorageUsage(IReadOnlyList<StoredVersion> Versions, long VersionBytes, long OtherInstallationBytes, long TotalBytes, long FreeBytes)
{
    public long RestBytes => TotalBytes - VersionBytes - OtherInstallationBytes;
}

public static class Storage
{
    // Measured on the disk, so files the saved state does not know are counted too.
    public static StorageUsage Read(string managerFolder, StateSession state, IDiskSpace disk)
    {
        var now = state.Current;
        var own = Path.GetDirectoryName(state.Store.BackupFolder)!;
        var versions = now.Backups.Select(backup =>
        {
            var mod = now.LastInventory?.Find(backup.ModId);
            var file = new FileInfo(backup.File);
            return new StoredVersion(backup, mod?.Mod.Name ?? backup.ModId, file.Exists ? file.Length : null,
                mod?.ArchiveSha256 == backup.Sha256, now.Pending?.BackupFile == backup.File);
        }).ToList();
        return new(versions, SizeOf(state.Store.BackupFolder), SizeOf(Path.GetDirectoryName(own)!) - SizeOf(own), SizeOf(managerFolder),
            disk.FreeBytes(managerFolder));
    }

    static long SizeOf(string folder)
    {
        var options = new EnumerationOptions { RecurseSubdirectories = true, IgnoreInaccessible = true, AttributesToSkip = FileAttributes.ReparsePoint };
        long total = 0;
        foreach (var file in new DirectoryInfo(folder).EnumerateFiles("*", options))
        {
            try { total += file.Length; }
            catch (IOException) { } // gone since it was listed
        }
        return total;
    }
}
