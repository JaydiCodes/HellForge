namespace HellForgeDownloadManager.Core;

// One mod as HellForge.Cli's "mods" lists it.
public sealed record CliMod(string Id, string Name, string Version, bool Enabled, string? Unsupported, string? Url,
    string Group, IReadOnlyList<string> Tags, string? Archive, bool Removable)
{
    public string? Icon { get; init; }
    public string? Folder { get; init; }
}

public sealed record CliInventory(IReadOnlyList<CliMod> Mods, IReadOnlyList<string> Problems);

public sealed record CliStatus(string Install, string HellForgeVersion, bool SessionRunning);

// A mod with what the manager needs to replace it. ManualReason: why it has to be handled in HellForge itself, or null.
public sealed record InstalledMod(CliMod Mod, string? ArchiveSha256, string? ManualReason)
{
    public string Id => Mod.Id;
    public bool CanReplace => ManualReason == null;
    // Of a folder mod that can be linked to Nexus, to hear about new versions: names what is installed, as a ZIP's hash does.
    public string? FolderStamp { get; init; }
    public bool CanWatch => !CanReplace && FolderStamp != null;
    public string? Identity => ArchiveSha256 ?? FolderStamp;
}

public sealed record Inventory(IReadOnlyList<InstalledMod> Mods, IReadOnlyList<string> Problems, DateTime ReadUtc)
{
    public InstalledMod? Find(string id) => Mods.FirstOrDefault(m => m.Id == id);
}

// What HellForge says about an installation, and the one change the manager makes to it.
public interface IHellForgeCli
{
    Task<CliStatus> StatusAsync(string installation, CancellationToken cancel = default);
    Task<CliInventory> ModsAsync(string installation, CancellationToken cancel = default);
    // Not cancellable: HellForge deletes the old copy before it copies the new one.
    Task AddAsync(string installation, string zip);
}

public sealed class HellForgeException(string message, Exception? inner = null) : Exception(message, inner);

public static class Eligibility
{
    public static string? ManualReason(CliMod mod, string installation, IReadOnlyList<CliMod> all)
    {
        if (all.Count(m => m.Id == mod.Id) > 1) return "Several mods use this ID. Remove the extra copy in HellForge.";
        if (mod.Tags.Contains("bundled") || mod.Tags.Contains("local-stats")) return "Comes with HellForge and updates with it.";
        if (mod.Archive == null) return "HellForge keeps this mod as a folder, so it can't be updated here.";
        if (mod.Tags.Contains("pack")) return "HellForge turns this pack into a folder, so it can't be updated here.";
        if (!mod.Removable) return "HellForge does not allow this mod to be replaced.";
        if (mod.Unsupported != null) return "This HellForge cannot run it: " + mod.Unsupported;
        if (!mod.Archive.EndsWith(".zip", StringComparison.OrdinalIgnoreCase) || !Within(mod.Archive, Path.Combine(installation, "mods")))
            return "Its archive is not a ZIP in this installation's mods folder.";
        return File.Exists(mod.Archive) ? null : "Its ZIP is missing from the mods folder.";
    }

    // A folder mod the player got somewhere: not one that comes with HellForge, and only one mod of its ID.
    public static bool CanWatch(CliMod mod, IReadOnlyList<CliMod> all) => mod.Archive == null && mod.Folder != null &&
        !mod.Tags.Contains("bundled") && !mod.Tags.Contains("local-stats") && all.Count(m => m.Id == mod.Id) == 1;

    static bool Within(string path, string folder) =>
        Path.GetFullPath(path).StartsWith(Path.TrimEndingDirectorySeparator(Path.GetFullPath(folder)) + Path.DirectorySeparatorChar,
            StringComparison.OrdinalIgnoreCase);
}

public sealed class SessionRunningException() : Exception("A HellForge session is running. The mod list refreshes once it has ended.");

public sealed class InventoryReader(IHellForgeCli cli)
{
    // "mods" can take in archives dropped into the folder, so a running session is ruled out first.
    public async Task<Inventory> ReadAsync(string installation, CancellationToken cancel = default)
    {
        if ((await cli.StatusAsync(installation, cancel)).SessionRunning) throw new SessionRunningException();
        var list = await cli.ModsAsync(installation, cancel);
        var mods = new List<InstalledMod>();
        foreach (var mod in list.Mods)
        {
            var reason = Eligibility.ManualReason(mod, installation, list.Mods);
            string? sha = null;
            if (reason == null)
            {
                try { sha = (await Hashes.OfFileAsync(mod.Archive!, cancel)).Sha256; }
                catch (Exception error) when (error is IOException or UnauthorizedAccessException) { reason = "Its ZIP cannot be read: " + error.Message; }
            }
            mods.Add(new(mod, sha, reason) { FolderStamp = Eligibility.CanWatch(mod, list.Mods) ? FolderStamp(mod.Folder!, installation) : null });
        }
        return new(mods, list.Problems, DateTime.UtcNow);
    }

    static readonly string[] Manifests = ["hellforge-mod.json", "bts-mod.json", "manifest.json"];

    // The manifest and the folder's name, which HellForge takes from the download: a pack has no version of its own, and
    // mods write other files into their folders while they run.
    static string? FolderStamp(string folder, string installation)
    {
        try
        {
            if (Manifests.Select(m => Path.Combine(folder, m)).FirstOrDefault(File.Exists) is not { } manifest) return null;
            var name = System.Text.Encoding.UTF8.GetBytes(Path.GetRelativePath(Path.Combine(installation, "mods"), folder) + "\n");
            return "folder-" + Convert.ToHexStringLower(System.Security.Cryptography.SHA256.HashData([.. name, .. File.ReadAllBytes(manifest)]));
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException) { return null; }
    }
}
