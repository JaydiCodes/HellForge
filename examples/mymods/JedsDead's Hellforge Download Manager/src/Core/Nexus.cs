using System.Text.RegularExpressions;

namespace HellForgeDownloadManager.Core;

public enum FileCategory { Main = 1, Patch = 2, Optional = 3, Old = 4, Miscellaneous = 5, Deleted = 6, Archived = 7 }

public sealed record NexusFile(long FileId, string Name, string Version, FileCategory Category, string FileName, long? Bytes,
    DateTime UploadedUtc)
{
    public bool Active => Category is FileCategory.Main or FileCategory.Patch or FileCategory.Optional or FileCategory.Miscellaneous;
    // An archived or deleted file has no download.
    public bool Downloadable => Active || Category == FileCategory.Old;
}

// The author's "this file is a newer version of": the only link that makes one file an update of another.
public sealed record NexusFileUpdate(long OldFileId, long NewFileId);

public sealed record NexusPage(long ModId, string Name, string Version, IReadOnlyList<NexusFile> Files, IReadOnlyList<NexusFileUpdate> Updates)
{
    public NexusFile? File(long id) => Files.FirstOrDefault(f => f.FileId == id);
}

public sealed record NexusMatch(long ModId, string ModName, NexusFile File);

public sealed record NexusUser(string Name, bool IsPremium);

public enum NexusFailure { SignInNeeded, RateLimited, NotFound, Forbidden, Unavailable }

public sealed class NexusException(NexusFailure failure, string message, Exception? inner = null) : Exception(message, inner)
{
    public NexusFailure Failure => failure;
    // Every later request of the same check would fail the same way.
    public bool StopsCheck => failure is NexusFailure.SignInNeeded or NexusFailure.RateLimited;
}

public interface INexusClient
{
    Task<NexusUser> ValidateAsync(CancellationToken cancel = default);
    Task<NexusPage> PageAsync(long modId, CancellationToken cancel = default);
    // Every Helldivers 2 file with these bytes; empty when Nexus knows none.
    Task<IReadOnlyList<NexusMatch>> FindByMd5Async(string md5, CancellationToken cancel = default);
    // Premium accounts only: other accounts start a download on the site.
    Task DownloadAsync(long modId, long fileId, string target, IProgress<long>? progress, CancellationToken cancel = default);
}

public interface ICredentialStore
{
    string? Read();
    void Save(string key);
    void Delete();
}

public static partial class NexusLinks
{
    public const string Game = "helldivers2";

    // The mod ID of a Helldivers 2 page on nexusmods.com, or null for any other address.
    public static long? ModIdOf(string? url)
    {
        if (!Uri.TryCreate(url?.Trim(), UriKind.Absolute, out var uri) || uri.Scheme != Uri.UriSchemeHttps && uri.Scheme != Uri.UriSchemeHttp) return null;
        if (uri.UserInfo.Length > 0 || !uri.IsDefaultPort) return null;
        if (uri.Host is not ("www.nexusmods.com" or "nexusmods.com")) return null;
        var match = PagePath().Match(uri.AbsolutePath);
        return match.Success && long.TryParse(match.Groups[1].Value, out var id) && id > 0 ? id : null;
    }

    // Nexus names a download "<name> <mod ID> <version> <upload time> <token>.zip". A suggestion only: anyone can rename a file.
    public static long? ModIdFromFileName(string? file)
    {
        var match = DownloadName().Match(Path.GetFileName(file ?? ""));
        return match.Success && long.TryParse(match.Groups[1].Value, out var id) && id > 0 ? id : null;
    }

    // The same for a mod HellForge unpacked: the folder it made for the download is one of the path's.
    public static long? ModIdFromFolder(string? folder) =>
        folder?.Split('\\', '/').Select(name => ModIdFromFileName(name + ".zip")).LastOrDefault(id => id != null);

    public static string Page(long modId) => $"https://www.nexusmods.com/{Game}/mods/{modId}";
    public static string Files(long modId) => Page(modId) + "?tab=files";
    public static string File(long modId, long fileId) => $"{Files(modId)}&file_id={fileId}";

    [GeneratedRegex(@"^/(?:games/)?helldivers2/mods/(\d{1,12})/?$", RegexOptions.IgnoreCase)]
    private static partial Regex PagePath();

    [GeneratedRegex(@" (\d{1,12}) \S+ \d{4}-\d\d-\d\dT\d\d-\d\dZ [A-Za-z0-9]+(?: ?\(\d+\))?\.zip$")]
    private static partial Regex DownloadName();
}
