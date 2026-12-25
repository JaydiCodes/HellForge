namespace HellForgeDownloadManager.Core;

// What the player agreed to: this file in place of these installed bytes.
public sealed record Approval(string ModId, string ModName, string OldSha256, string OldVersion, long NexusModId, NexusFile Target);

public sealed record StagedZip(string File, FileHashes Hashes, ModZip Mod);

public sealed class UpdateRefusedException(string message, Exception? inner = null) : Exception(message, inner);

// Gets an approved file into a private folder and proves that it is the approved file.
public sealed class Stager(INexusClient nexus, IStateStore store, IDiskSpace disk)
{
    static readonly string[] Partial = [".crdownload", ".part", ".partial", ".download", ".tmp"];

    // The player's own download is copied and never moved or changed.
    public async Task<StagedZip> FromFileAsync(Approval approval, string file, CancellationToken cancel = default)
    {
        var extension = Path.GetExtension(file).ToLowerInvariant();
        if (Partial.Contains(extension)) throw new UpdateRefusedException("That download is not finished yet.");
        if (extension != ".zip") throw new UpdateRefusedException("Choose the .zip you downloaded. HellForge's Add mods takes other archives.");
        return await StageAsync(approval, Path.GetFileName(file), async target =>
        {
            disk.Require(store.StagingFolder, new FileInfo(file).Length);
            await Hashes.CopyFileAsync(file, target, cancel);
        }, cancel);
    }

    public Task<StagedZip> DownloadAsync(Approval approval, IProgress<long>? progress, CancellationToken cancel = default) =>
        StageAsync(approval, SafeName(approval), async target =>
        {
            disk.Require(store.StagingFolder, approval.Target.Bytes ?? 0);
            await nexus.DownloadAsync(approval.NexusModId, approval.Target.FileId, target + ".partial", progress, cancel);
            File.Move(target + ".partial", target);
        }, cancel);

    static string SafeName(Approval approval)
    {
        var name = Path.GetFileName(approval.Target.FileName.Replace('\\', '/'));
        foreach (var bad in Path.GetInvalidFileNameChars()) name = name.Replace(bad, '_');
        return name.EndsWith(".zip", StringComparison.OrdinalIgnoreCase) && name.Length is > 4 and < 160 ? name
            : $"nexus-{approval.NexusModId}-{approval.Target.FileId}.zip";
    }

    async Task<StagedZip> StageAsync(Approval approval, string name, Func<string, Task> fill, CancellationToken cancel)
    {
        var folder = Path.Combine(store.StagingFolder, Guid.NewGuid().ToString("N")[..12]);
        Directory.CreateDirectory(folder);
        try
        {
            var target = Path.Combine(folder, name);
            await fill(target);
            var hashes = await Hashes.OfFileAsync(target, cancel);
            return new(target, hashes, await VerifyAsync(approval, target, hashes, cancel));
        }
        catch (Exception error)
        {
            Folders.TryDelete(folder);
            if (error is ModZipException) throw new UpdateRefusedException(error.Message, error);
            if (error is IOException or UnauthorizedAccessException) throw new UpdateRefusedException("The ZIP could not be copied: " + error.Message, error);
            throw;
        }
    }

    async Task<ModZip> VerifyAsync(Approval approval, string file, FileHashes hashes, CancellationToken cancel)
    {
        if (hashes.Sha256 == approval.OldSha256) throw new UpdateRefusedException("That ZIP is the version you have installed already.");
        var mod = ModArchive.Read(file);
        if (mod.Id != approval.ModId) throw new UpdateRefusedException($"That ZIP is {mod.Name} ({mod.Id}), not {approval.ModName} ({approval.ModId}).");
        var matches = await nexus.FindByMd5Async(hashes.Md5, cancel);
        if (matches.Any(m => m.ModId == approval.NexusModId && m.File.FileId == approval.Target.FileId)) return mod;
        throw new UpdateRefusedException(matches.Count == 0
            ? "Nexus does not know this ZIP, so it cannot be checked. Download it again, or add it with HellForge's Add mods."
            : $"That ZIP is another Nexus file ({matches[0].File.Name} {matches[0].File.Version}), not {approval.Target.Name} {approval.Target.Version}.");
    }

    // Finished downloads that look like the approved file. Nexus names files freely, so the size counts first.
    public static IReadOnlyList<string> Suggest(string downloads, NexusFile target)
    {
        try
        {
            return [.. new DirectoryInfo(downloads).EnumerateFiles("*.zip")
                .Where(f => target.Bytes is { } bytes ? f.Length == bytes : f.Name.Equals(target.FileName, StringComparison.OrdinalIgnoreCase))
                .OrderByDescending(f => f.LastWriteTimeUtc).Take(3).Select(f => f.FullName)];
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException) { return []; }
    }
}

public interface IDiskSpace
{
    long FreeBytes(string folder);
}

public sealed class DiskSpace : IDiskSpace
{
    public long FreeBytes(string folder) => new DriveInfo(Path.GetPathRoot(Path.GetFullPath(folder))!).AvailableFreeSpace;
}

public static class DiskSpaceRule
{
    // Room for Windows and HellForge to go on working beside the copy.
    const long Spare = 64L << 20;

    public static void Require(this IDiskSpace disk, string folder, long bytes)
    {
        if (disk.FreeBytes(folder) < bytes + Spare)
            throw new UpdateRefusedException($"There is not enough free space on {Path.GetPathRoot(Path.GetFullPath(folder))} ({(bytes + Spare) >> 20} MB needed).");
    }
}

public static class Folders
{
    public static void TryDelete(string folder)
    {
        try { if (Directory.Exists(folder)) Directory.Delete(folder, recursive: true); }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException) { }
    }
}
