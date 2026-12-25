namespace HellForgeDownloadManager.Core;

// Which Nexus file an installed mod is. It holds for one InstalledMod.Identity only, kept as ArchiveSha256.
public sealed record ModMapping(string ModId, string ArchiveSha256, string ManifestVersion, string Game, long NexusModId, long FileId,
    string Variant, string FileVersion)
{
    // The page state the player looked at and chose to stay on (UpdateResult.ReviewKey).
    public string? ReviewedKey { get; init; }

    public static ModMapping Of(string id, string sha256, string manifestVersion, long nexusModId, NexusFile file) =>
        new(id, sha256, manifestVersion, NexusLinks.Game, nexusModId, file.FileId, file.Name, file.Version);
}

public sealed record Backup(string ModId, string Sha256, string Version, string File, DateTime SavedUtc, ModMapping? Mapping);

public enum OperationKind { Update, Restore }

// A replacement that was started. Saved before HellForge is asked to replace anything, and cleared once its end is known.
public sealed record PendingOperation(string ModId, string ModName, OperationKind Kind, string OldSha256, string NewSha256,
    string OldVersion, string NewVersion, string BackupFile, string? StagedFile, ModMapping? OldMapping, ModMapping? NewMapping, DateTime StartedUtc);

public sealed record InstallState(string Installation)
{
    public int Format { get; init; } = 1;
    public IReadOnlyList<ModMapping> Mappings { get; init; } = [];
    public IReadOnlyList<Backup> Backups { get; init; } = [];
    public PendingOperation? Pending { get; init; }
    // The list read last, shown while a session keeps it from being read again.
    public Inventory? LastInventory { get; init; }

    public ModMapping? Mapping(string id) => Mappings.FirstOrDefault(m => m.ModId == id);

    public InstallState WithMapping(string id, ModMapping? mapping) =>
        this with { Mappings = [.. Mappings.Where(m => m.ModId != id), .. mapping == null ? Array.Empty<ModMapping>() : [mapping]] };
}

// One installation's saved state and private folders.
public interface IStateStore
{
    string StagingFolder { get; }
    string BackupFolder { get; }
    InstallState Load();
    void Save(InstallState state);
}
