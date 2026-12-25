using System.Runtime.InteropServices;
using HellForgeDownloadManager.Core;

namespace HellForgeDownloadManager.Adapters;

public static partial class InstallationLocator
{
    static readonly string[] Markers = ["hellforge-install.json", "bts-install.json"];

    public static string CliPath(string installation) => Path.Combine(installation, "app", "cli", "HellForge.Cli.exe");

    // The places HellForge-Setup suggests, that hold an installation.
    public static IReadOnlyList<string> Find()
    {
        var home = Environment.GetFolderPath(Environment.SpecialFolder.UserProfile);
        return Find([Environment.GetFolderPath(Environment.SpecialFolder.MyDocuments), Path.Combine(home, "Documents"), home]);
    }

    public static IReadOnlyList<string> Find(IEnumerable<string> parents) =>
        [.. parents.Where(p => p.Length > 0).Select(p => Path.GetFullPath(Path.Combine(p, "HellForge")))
            .Distinct(StringComparer.OrdinalIgnoreCase).Where(p => Problem(p) == null)];

    public static string? Problem(string folder) =>
        !Markers.Any(m => File.Exists(Path.Combine(folder, m))) ? "This folder is not a HellForge installation."
        : !File.Exists(CliPath(folder)) ? "This HellForge installation has no HellForge.Cli.exe. Repair or update HellForge."
        : null;

    // The full path of a folder that is an installation and answers as one.
    public static async Task<string> ValidateAsync(string folder, IHellForgeCli cli, CancellationToken cancel = default)
    {
        var root = Path.TrimEndingDirectorySeparator(Path.GetFullPath(folder));
        if (Problem(root) is { } problem) throw new HellForgeException(problem);
        var said = Path.TrimEndingDirectorySeparator(Path.GetFullPath((await cli.StatusAsync(root, cancel)).Install));
        return said.Equals(root, StringComparison.OrdinalIgnoreCase) ? root
            : throw new HellForgeException("HellForge answered for another installation: " + said);
    }

    static readonly Guid DownloadsId = new("374DE290-123F-4565-9164-39C4925E467B");

    // Windows' Downloads folder, also where the player moved it to.
    public static string DownloadsFolder()
    {
        var fallback = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.UserProfile), "Downloads");
        if (!OperatingSystem.IsWindows() || SHGetKnownFolderPath(DownloadsId, 0, 0, out var text) != 0) return fallback;
        try { return Marshal.PtrToStringUni(text) ?? fallback; }
        finally { Marshal.FreeCoTaskMem(text); }
    }

    [LibraryImport("shell32.dll")]
    private static partial int SHGetKnownFolderPath(in Guid id, uint flags, nint token, out nint path);
}
