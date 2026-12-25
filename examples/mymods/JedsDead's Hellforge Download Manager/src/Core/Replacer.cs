namespace HellForgeDownloadManager.Core;

public enum Outcome { Completed, Unchanged, Missing, Unexpected }

public sealed record ReplaceResult(string ModId, Outcome Outcome, string Message, Inventory Inventory);

// Replaces a mod's ZIP through HellForge, with a verified backup and a saved record of the attempt. HellForge deletes the
// old ZIP before it copies the new one, so what happened is always read from the installed bytes, never from the command.
public sealed class Replacer(IHellForgeCli cli, StateSession state, IDiskSpace disk)
{
    readonly SemaphoreSlim one = new(1, 1);
    readonly InventoryReader reader = new(cli);
    string Installation => state.Current.Installation;

    public Task<ReplaceResult> UpdateAsync(Approval approval, StagedZip zip) => ExclusiveAsync(async () =>
    {
        var mapping = ModMapping.Of(approval.ModId, zip.Hashes.Sha256, zip.Mod.Version, approval.NexusModId, approval.Target);
        try { return await ReplaceAsync(approval.ModId, approval.OldSha256, new(OperationKind.Update, zip.File, zip.Hashes, zip.Mod.Version, mapping)); }
        finally { DropStaged(zip.File); }
    });

    // expectedSha256: the installed bytes the player saw when they asked for the older version.
    public Task<ReplaceResult> RestoreAsync(Backup backup, string expectedSha256) => ExclusiveAsync(async () =>
    {
        var hashes = await VerifiedBackupAsync(backup.File, backup.Sha256);
        return await ReplaceAsync(backup.ModId, expectedSha256, new(OperationKind.Restore, backup.File, hashes, backup.Version, backup.Mapping));
    });

    sealed record Replacement(OperationKind Kind, string File, FileHashes Hashes, string Version, ModMapping? Mapping);

    async Task<ReplaceResult> ReplaceAsync(string id, string oldSha256, Replacement next)
    {
        if (state.Current.Pending != null) throw new UpdateRefusedException("An earlier update did not finish. Resolve it first.");
        var installed = (await reader.ReadAsync(Installation)).Find(id) ?? throw new UpdateRefusedException("The mod is not installed any more.");
        if (!installed.CanReplace) throw new UpdateRefusedException(installed.ManualReason!);
        if (installed.ArchiveSha256 != oldSha256) throw new UpdateRefusedException("The installed ZIP changed since you approved this. Check for updates again.");
        disk.Require(Path.Combine(Installation, "mods"), next.Hashes.Bytes);

        var backup = await BackUpAsync(installed);
        var staged = next.Kind == OperationKind.Update ? next.File : null;
        state.Update(s => s with
        {
            Backups = [.. s.Backups.Where(b => b.ModId != id || b.Sha256 != backup.Sha256), backup],
            Pending = new(id, installed.Mod.Name, next.Kind, oldSha256, next.Hashes.Sha256, installed.Mod.Version, next.Version,
                backup.File, staged, backup.Mapping, next.Mapping, DateTime.UtcNow)
        });
        // the last look before the write: a backup of a large mod takes long enough for a session to start or a file to change
        string? failure = null;
        try
        {
            await RecheckAsync(installed, oldSha256);
            await cli.AddAsync(Installation, next.File);
        }
        catch (Exception error) when (error is HellForgeException or UpdateRefusedException or SessionRunningException or IOException or UnauthorizedAccessException)
        {
            failure = error.Message;
        }
        return await ReconcileAsync(failure);
    }

    async Task RecheckAsync(InstalledMod installed, string oldSha256)
    {
        if ((await cli.StatusAsync(Installation)).SessionRunning) throw new SessionRunningException();
        if ((await Hashes.OfFileAsync(installed.Mod.Archive!)).Sha256 != oldSha256)
            throw new UpdateRefusedException("The installed ZIP changed since you approved this.");
    }

    async Task<Backup> BackUpAsync(InstalledMod installed)
    {
        var sha = installed.ArchiveSha256!;
        var folder = Path.Combine(state.Store.BackupFolder, FolderName(installed.Id), sha[..16]);
        var file = Path.Combine(folder, Path.GetFileName(installed.Mod.Archive!));
        var mapping = state.Current.Mapping(installed.Id) is { } saved && saved.ArchiveSha256 == sha ? saved : null;
        try
        {
            if (!File.Exists(file) || (await Hashes.OfFileAsync(file)).Sha256 != sha)
            {
                Folders.TryDelete(folder);
                Directory.CreateDirectory(folder);
                disk.Require(folder, new FileInfo(installed.Mod.Archive!).Length);
                await Hashes.CopyFileAsync(installed.Mod.Archive!, file);
                await VerifiedBackupAsync(file, sha);
            }
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException)
        {
            throw new UpdateRefusedException("The installed version could not be backed up, so nothing was changed: " + error.Message, error);
        }
        return new(installed.Id, sha, installed.Mod.Version, file, DateTime.UtcNow, mapping);
    }

    static async Task<FileHashes> VerifiedBackupAsync(string file, string sha256)
    {
        if (!File.Exists(file)) throw new UpdateRefusedException("The backup is gone: " + file);
        var hashes = await Hashes.OfFileAsync(file);
        return hashes.Sha256 == sha256 ? hashes : throw new UpdateRefusedException("The backup is damaged: " + file);
    }

    // Finds out how a started replacement ended; also after the manager itself was closed halfway. Null without one.
    public Task<ReplaceResult?> ResumeAsync() => ExclusiveAsync(async () =>
        state.Current.Pending == null ? null : await ReconcileAsync("The manager was closed before the update finished."));

    async Task<ReplaceResult> ReconcileAsync(string? failure)
    {
        var pending = state.Current.Pending!;
        var inventory = await reader.ReadAsync(Installation);
        var installed = inventory.Find(pending.ModId);
        if (installed?.ArchiveSha256 == pending.NewSha256)
        {
            Finish(pending, pending.NewMapping);
            var done = pending.Kind == OperationKind.Update ? "updated to" : "restored to";
            return new(pending.ModId, Outcome.Completed, $"{pending.ModName} was {done} {pending.NewVersion}.", inventory);
        }
        if (installed?.ArchiveSha256 == pending.OldSha256)
        {
            Finish(pending, pending.OldMapping);
            return new(pending.ModId, Outcome.Unchanged, $"{pending.ModName} was not changed. {failure ?? "HellForge did not replace it."}", inventory);
        }
        // HellForge lists neither copy when two share an ID, so a mod that is not listed is not always gone
        if (installed == null && !HoldsMod(pending.ModId))
            return new(pending.ModId, Outcome.Missing, $"{pending.ModName} is missing from HellForge. {failure}", inventory);
        return new(pending.ModId, Outcome.Unexpected, $"{pending.ModName} is neither the old nor the new version. Check it in HellForge.", inventory);
    }

    bool HoldsMod(string id)
    {
        var mods = Path.Combine(Installation, "mods");
        if (!Directory.Exists(mods)) return false;
        foreach (var file in Directory.EnumerateFiles(mods, "*.zip"))
        {
            try { if (ModArchive.Read(file).Id == id) return true; }
            catch (Exception error) when (error is ModZipException or IOException or UnauthorizedAccessException) { }
        }
        return false;
    }

    // Puts the backed-up ZIP back after a replacement that left the mod missing.
    public Task<ReplaceResult> RestoreMissingAsync() => ExclusiveAsync(async () =>
    {
        var pending = state.Current.Pending ?? throw new UpdateRefusedException("There is nothing to restore.");
        await VerifiedBackupAsync(pending.BackupFile, pending.OldSha256);
        var now = await ReconcileAsync(null);
        if (now.Outcome != Outcome.Missing) return now;
        string? failure = null;
        try { await cli.AddAsync(Installation, pending.BackupFile); }
        catch (HellForgeException error) { failure = error.Message; }
        var result = await ReconcileAsync(failure);
        return result.Outcome == Outcome.Unchanged ? result with { Message = $"{pending.ModName} {pending.OldVersion} is back." } : result;
    });

    // The player looked at unexpected bytes and keeps them. The backup stays, and the mod is matched with Nexus again.
    public Task AcceptInstalledAsync() => ExclusiveAsync(() =>
    {
        if (state.Current.Pending is { } pending)
        {
            state.Update(s => s.WithMapping(pending.ModId, null) with { Pending = null });
            DropStaged(pending.StagedFile);
        }
        return Task.FromResult(true);
    });

    // Every backup stays, also of the version that is installed now: only the player deletes one (DeleteBackupAsync).
    void Finish(PendingOperation pending, ModMapping? mapping)
    {
        state.Update(s => s.WithMapping(pending.ModId, mapping) with { Pending = null });
        DropStaged(pending.StagedFile);
    }

    public Task DeleteBackupAsync(Backup backup) => ExclusiveAsync(() =>
    {
        if (state.Current.Pending?.BackupFile == backup.File) throw new UpdateRefusedException("An unfinished update still needs this version.");
        var folder = Path.GetDirectoryName(Path.GetFullPath(backup.File))!;
        var backups = Path.GetFullPath(state.Store.BackupFolder) + Path.DirectorySeparatorChar;
        if (!folder.StartsWith(backups, StringComparison.OrdinalIgnoreCase)) throw new UpdateRefusedException("That file is not in the manager's backups.");
        try { if (File.Exists(backup.File)) File.Delete(backup.File); }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException)
        {
            throw new UpdateRefusedException("The version could not be deleted: " + error.Message, error);
        }
        Folders.TryDelete(folder);
        state.Update(s => s with { Backups = [.. s.Backups.Where(b => b.ModId != backup.ModId || b.Sha256 != backup.Sha256)] });
        return Task.FromResult(true);
    });

    void DropStaged(string? file)
    {
        // a pending operation's ZIP stays: it is the evidence of what was being installed
        if (file == null || state.Current.Pending?.StagedFile == file) return;
        Folders.TryDelete(Path.GetDirectoryName(file)!);
    }

    static string FolderName(string id) =>
        new string([.. id.Take(60).Select(c => char.IsAsciiLetterOrDigit(c) || c is '-' or '_' ? c : '_')]) + "-" +
        Convert.ToHexStringLower(System.Security.Cryptography.SHA256.HashData(System.Text.Encoding.UTF8.GetBytes(id)))[..8];

    async Task<T> ExclusiveAsync<T>(Func<Task<T>> work)
    {
        await one.WaitAsync();
        try { return await work(); }
        finally { one.Release(); }
    }
}
