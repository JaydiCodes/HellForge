using HellForgeDownloadManager.Adapters;
using HellForgeDownloadManager.Core;

namespace HellForgeDownloadManager.App;

// What only a window or Windows itself can do.
public interface IShell
{
    string DownloadsFolder { get; }
    void OpenUrl(string url);
    void OpenFolder(string folder);
    Task<string?> PickFolderAsync(string title);
    Task<string?> PickZipAsync(string title, string startFolder);
}

public sealed record AppServices(IHellForgeCli Cli, INexusClient Nexus, ICredentialStore Credentials, ManagerFolder Folder, IShell Shell,
    IDiskSpace Disk, Func<IReadOnlyList<string>> FindInstallations, AppLog? Log = null);
