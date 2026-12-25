using System.IO.Compression;
using System.Security.Cryptography;
using HellForgeDownloadManager.Adapters;
using HellForgeDownloadManager.App;
using HellForgeDownloadManager.Core;

namespace HellForgeDownloadManager.Tests;

// A temporary folder with an installation, zips to install and the manager's own folder.
sealed class World : IDisposable
{
    public string Root { get; } = Path.Combine(Path.GetTempPath(), "hfdm-tests", Guid.NewGuid().ToString("N")[..10]);
    public string Install => Path.Combine(Root, "It's a HellForge");
    public string Mods => Path.Combine(Install, "mods");
    public string Downloads => Path.Combine(Root, "Downloads");
    public ManagerFolder Folder => new(Path.Combine(Root, "manager"));

    public World()
    {
        Directory.CreateDirectory(Mods);
        Directory.CreateDirectory(Downloads);
        Directory.CreateDirectory(Path.GetDirectoryName(InstallationLocator.CliPath(Install))!);
        File.WriteAllText(InstallationLocator.CliPath(Install), "");
        File.WriteAllText(Path.Combine(Install, "hellforge-install.json"), "{}");
    }

    public static string Zip(string file, string id, string version, params string[] extra)
    {
        using var zip = ZipFile.Open(file, ZipArchiveMode.Create);
        Write(zip, "mod/hellforge-mod.json", $$"""{"id": "{{id}}", "name": "{{id}} name", "version": "{{version}}"}""");
        foreach (var name in extra) Write(zip, name, """{"id": "other", "version": "1"}""");
        return file;
    }

    static void Write(ZipArchive zip, string name, string text)
    {
        using var writer = new StreamWriter(zip.CreateEntry(name).Open());
        writer.Write(text);
    }

    public string Installed(string id, string version) => Zip(Path.Combine(Mods, $"{id} {version}.zip"), id, version);
    public string Download(string id, string version, params string[] extra) => Zip(Path.Combine(Downloads, $"{id} {version}.zip"), id, version, extra);

    public static string Sha(string file) => Convert.ToHexStringLower(SHA256.HashData(File.ReadAllBytes(file)));
    public static string Md5(string file) => Convert.ToHexStringLower(MD5.HashData(File.ReadAllBytes(file)));
    public void Dispose() { try { Directory.Delete(Root, true); } catch (IOException) { } }
}

enum Fault { None, BeforeDelete, AfterDelete, WrongBytes, Crash }

// HellForge's mods folder as mod-add changes it: the old copy is deleted first, then the new one copied.
sealed class FakeHellForge : IHellForgeCli
{
    public bool SessionRunning;
    public Fault Fault;
    public int Adds;

    public Task<CliStatus> StatusAsync(string installation, CancellationToken cancel = default) =>
        Task.FromResult(new CliStatus(installation, "test", SessionRunning));

    public Task<CliInventory> ModsAsync(string installation, CancellationToken cancel = default)
    {
        var all = Directory.GetFiles(Path.Combine(installation, "mods"), "*.zip").Order()
            .Select(file => (file, mod: ModArchive.Read(file))).ToList();
        var twice = all.GroupBy(m => m.mod.Id).Where(g => g.Count() > 1).Select(g => g.Key).ToHashSet();
        return Task.FromResult(new CliInventory(
            [.. all.Where(m => !twice.Contains(m.mod.Id)).Select(m => Mod(m.mod.Id, m.file, m.mod.Version) with { Icon = Path.Combine(installation, "mods", m.mod.Id + ".png") }),
             .. Directory.GetFiles(Path.Combine(installation, "mods"), "manifest.json", SearchOption.AllDirectories).Select(Pack)],
            [.. twice.Select(id => $"Two mods use the id {id}; neither is loaded.")]));
    }

    // An unpacked cosmetic pack; its folder's last part is its ID.
    static CliMod Pack(string manifest)
    {
        var folder = Path.GetDirectoryName(manifest)!;
        return Mod(Path.GetFileName(folder), null, "") with { Group = "cosmetic", Tags = ["pack"], Folder = folder };
    }

    public static CliMod Mod(string id, string? archive, string version = "1.0") =>
        new(id, id + " name", version, true, null, null, "gameplay", [], archive, true);

    public async Task AddAsync(string installation, string zip)
    {
        Adds++;
        if (SessionRunning) throw new HellForgeException("A HellForge session is running: change mods once it has ended.");
        if (Fault == Fault.BeforeDelete) throw new HellForgeException("refused");
        var id = ModArchive.Read(zip).Id;
        foreach (var old in (await ModsAsync(installation)).Mods.Where(m => m.Id == id)) File.Delete(old.Archive!);
        if (Fault == Fault.AfterDelete) throw new HellForgeException("disk full");
        if (Fault == Fault.Crash) throw new InvalidOperationException("the manager was closed");
        var target = Path.Combine(installation, "mods", Path.GetFileName(zip));
        for (var n = 2; File.Exists(target); n++) target = Path.Combine(installation, "mods", $"{Path.GetFileNameWithoutExtension(zip)}-{n}.zip");
        if (Fault == Fault.WrongBytes) World.Zip(target, id, "9.9");
        else File.Copy(zip, target);
    }
}

sealed class FakeNexus : INexusClient
{
    public bool Premium;
    public NexusException? Error;
    public readonly Dictionary<long, NexusPage> Pages = [];
    public readonly Dictionary<string, List<NexusMatch>> ByMd5 = [];
    public readonly Dictionary<long, string> Files = [];
    public int PageReads, Lookups;

    public Task<NexusUser> ValidateAsync(CancellationToken cancel = default) => Error != null ? throw Error : Task.FromResult(new NexusUser("Tester", Premium));

    public Task<NexusPage> PageAsync(long modId, CancellationToken cancel = default)
    {
        PageReads++;
        if (Error != null) throw Error;
        return Task.FromResult(Pages.TryGetValue(modId, out var page) ? page : throw new NexusException(NexusFailure.NotFound, "no page"));
    }

    public Task<IReadOnlyList<NexusMatch>> FindByMd5Async(string md5, CancellationToken cancel = default)
    {
        Lookups++;
        if (Error != null) throw Error;
        return Task.FromResult<IReadOnlyList<NexusMatch>>(ByMd5.GetValueOrDefault(md5) ?? []);
    }

    public Task DownloadAsync(long modId, long fileId, string target, IProgress<long>? progress, CancellationToken cancel = default)
    {
        cancel.ThrowIfCancellationRequested();
        File.Copy(Files[fileId], target);
        return Task.CompletedTask;
    }

    public static NexusFile File_(long id, string version, FileCategory category = FileCategory.Main, int day = 1, string name = "Main file", long? bytes = null) =>
        new(id, name, version, category, $"{name} {version}.zip", bytes, new DateTime(2026, 1, 1, 0, 0, 0, DateTimeKind.Utc).AddDays(day));

    // Publishes real zips as the files of one page, each replacing the one before.
    public NexusPage Publish(long modId, params (long Id, string Zip, string Version)[] versions)
    {
        var files = versions.Select((v, i) => File_(v.Id, v.Version, i == versions.Length - 1 ? FileCategory.Main : FileCategory.Old, i,
            bytes: new FileInfo(v.Zip).Length)).ToList();
        for (var i = 0; i < files.Count; i++)
        {
            Files[files[i].FileId] = versions[i].Zip;
            var md5 = World.Md5(versions[i].Zip);
            if (!ByMd5.TryGetValue(md5, out var list)) ByMd5[md5] = list = [];
            list.Add(new(modId, "Page " + modId, files[i]));
        }
        return Pages[modId] = new(modId, "Page " + modId, versions[^1].Version, files,
            [.. files.Zip(files.Skip(1), (a, b) => new NexusFileUpdate(a.FileId, b.FileId))]);
    }
}

sealed class FakeCredentials(string? key = "key") : ICredentialStore
{
    public string? Key = key;
    public string? Read() => Key;
    public void Save(string key) => Key = key;
    public void Delete() => Key = null;
}

sealed class FakeDisk : IDiskSpace
{
    public long Free = 1L << 40;
    public long FreeBytes(string folder) => Free;
}

sealed class FakeShell(World world) : IShell
{
    public readonly List<string> Opened = [];
    public string? Zip;
    public string DownloadsFolder => world.Downloads;
    public void OpenUrl(string url) => Opened.Add(url);
    public void OpenFolder(string folder) => Opened.Add(folder);
    public Task<string?> PickFolderAsync(string title) => Task.FromResult<string?>(null);
    public Task<string?> PickZipAsync(string title, string startFolder) => Task.FromResult(Zip);
}
