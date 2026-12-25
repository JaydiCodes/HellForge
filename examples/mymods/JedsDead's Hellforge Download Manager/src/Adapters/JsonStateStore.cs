using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using HellForgeDownloadManager.Core;

namespace HellForgeDownloadManager.Adapters;

public sealed class StateException(string message, Exception? inner = null) : Exception(message, inner);

public static class JsonFile
{
    static readonly JsonSerializerOptions Options = new() { WriteIndented = true, PropertyNamingPolicy = JsonNamingPolicy.CamelCase };

    public static T? Read<T>(string file) where T : class => File.Exists(file) ? JsonSerializer.Deserialize<T>(File.ReadAllText(file), Options) : null;

    // Whole or not at all: written beside the file, flushed to the disk, then renamed over it.
    public static void Write<T>(string file, T value)
    {
        Directory.CreateDirectory(Path.GetDirectoryName(file)!);
        var temporary = file + ".new";
        using (var stream = new FileStream(temporary, FileMode.Create, FileAccess.Write, FileShare.None))
        {
            JsonSerializer.Serialize(stream, value, Options);
            stream.Flush(flushToDisk: true);
        }
        File.Move(temporary, file, overwrite: true);
    }
}

// The manager's folder in %LocalAppData%: settings.json, the log, and a folder for each installation.
public sealed class ManagerFolder(string root)
{
    public sealed record Settings(string? Installation);

    public static string Default => Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "JedsDead", "HellForgeDownloadManager");
    public string Root => root;
    string SettingsFile => Path.Combine(root, "settings.json");

    public string? LastInstallation
    {
        get
        {
            // only a remembered choice: without it the player picks the folder again
            try { return JsonFile.Read<Settings>(SettingsFile)?.Installation; }
            catch (Exception error) when (error is JsonException or IOException or UnauthorizedAccessException) { return null; }
        }
        set => JsonFile.Write(SettingsFile, new Settings(value));
    }

    public JsonStateStore Open(string installation) => new(root, installation);
}

// One installation's state. Held open by one manager at a time, so two windows never replace mods at once.
public sealed class JsonStateStore : IStateStore, IDisposable
{
    readonly string folder;
    readonly string installation;
    readonly FileStream hold;

    public JsonStateStore(string root, string installation)
    {
        this.installation = Path.TrimEndingDirectorySeparator(Path.GetFullPath(installation));
        var key = SHA256.HashData(Encoding.UTF8.GetBytes(this.installation.ToUpperInvariant()));
        folder = Path.Combine(root, "installations", Convert.ToHexStringLower(key)[..16]);
        Directory.CreateDirectory(folder);
        try { hold = new FileStream(Path.Combine(folder, "in-use.lock"), FileMode.OpenOrCreate, FileAccess.ReadWrite, FileShare.None); }
        catch (IOException error) { throw new StateException("Another Download Manager window has this installation open.", error); }
        try
        {
            Directory.CreateDirectory(BackupFolder);
            Directory.CreateDirectory(StagingFolder);
            CleanStaging();
        }
        catch { hold.Dispose(); throw; }
    }

    string StateFile => Path.Combine(folder, "state.json");
    public string StagingFolder => Path.Combine(folder, "staging");
    public string BackupFolder => Path.Combine(folder, "backups");

    // A damaged file is not replaced by an empty one: it may name an unfinished update and its backup.
    public InstallState Load()
    {
        InstallState? state;
        try { state = JsonFile.Read<InstallState>(StateFile); }
        catch (JsonException error) { throw new StateException($"The manager's saved state is damaged. Move {StateFile} away to start again; backups are in {BackupFolder}.", error); }
        if (state == null) return new(installation);
        return state.Format == 1 ? state with { Installation = installation }
            : throw new StateException("The saved state is from a newer Download Manager. Update the manager.");
    }

    public void Save(InstallState state) => JsonFile.Write(StateFile, state);

    // Downloads an earlier window left behind, except the one of an unfinished update.
    void CleanStaging()
    {
        var used = Path.GetDirectoryName(Load().Pending?.StagedFile);
        foreach (var left in Directory.GetDirectories(StagingFolder))
            if (!left.Equals(used, StringComparison.OrdinalIgnoreCase)) Folders.TryDelete(left);
    }

    public void Dispose() => hold.Dispose();
}
