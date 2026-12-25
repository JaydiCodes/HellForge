using HellForgeDownloadManager.Adapters;
using HellForgeDownloadManager.Core;

namespace HellForgeDownloadManager.Tests;

// The update path against a real HellForge.Cli.exe, in a throwaway installation. HFDM_TEST_HELLFORGE names the
// installation its program files are copied from; nothing in that installation is changed.
public static class InstalledHellForgeTests
{
    [Test]
    public static async Task ARealHellForgeUpdatesAndRestores()
    {
        if (Environment.GetEnvironmentVariable("HFDM_TEST_HELLFORGE") is not { Length: > 0 } source)
        {
            Console.WriteLine("      (skipped: HFDM_TEST_HELLFORGE is not set)");
            return;
        }
        using var world = new World();
        CopyProgram(Path.Combine(source, "app", "cli"), Path.GetDirectoryName(InstallationLocator.CliPath(world.Install))!);
        File.Copy(Path.Combine(source, "hellforge-install.json"), Path.Combine(world.Install, "hellforge-install.json"), overwrite: true);
        var (old, update) = (RealZip(Path.Combine(world.Mods, "a 1.0.zip"), "1.0.0"), RealZip(Path.Combine(world.Downloads, "a 1.1.zip"), "1.1.0"));
        RealZip(Path.Combine(world.Mods, "b.zip"), "1.0.0", "test.other");
        File.WriteAllText(Path.Combine(world.Mods, "hellforge-mods.json"), """{"format": 1, "disabled": ["test.mod"], "order": ["test.mod", "test.other"]}""");

        var cli = new HellForgeCli();
        Check.Equal(world.Install, await InstallationLocator.ValidateAsync(world.Install, cli));
        var before = await new InventoryReader(cli).ReadAsync(world.Install);
        Check.That(before.Find("test.mod") is { CanReplace: true, Mod.Enabled: false }, "the mod is listed: " + string.Join("; ", before.Problems));
        var kept = Path.Combine(world.Root, "published.zip");
        File.Copy(old, kept);
        var nexus = new FakeNexus();
        var page = nexus.Publish(5, (1, kept, "1.0.0"), (2, update, "1.1.0"));
        using var store = world.Folder.Open(world.Install);
        var state = new StateSession(store);
        var approval = new Approval("test.mod", "Test", World.Sha(old), "1.0.0", 5, page.File(2)!);
        var replacer = new Replacer(cli, state, new DiskSpace());

        var updated = await replacer.UpdateAsync(approval, await new Stager(nexus, store, new DiskSpace()).FromFileAsync(approval, update));
        Check.Equal(Outcome.Completed, updated.Outcome, updated.Message);
        Same(before, updated.Inventory, World.Sha(update));
        var restored = await replacer.RestoreAsync(state.Current.Backups.Single(), World.Sha(update));
        Check.Equal(Outcome.Completed, restored.Outcome, restored.Message);
        Same(before, restored.Inventory, World.Sha(kept));
    }

    static void Same(Inventory before, Inventory after, string sha)
    {
        Check.Equal(sha, after.Find("test.mod")!.ArchiveSha256);
        Check.Equal(string.Join(",", before.Mods.Select(m => m.Id + m.Mod.Enabled)), string.Join(",", after.Mods.Select(m => m.Id + m.Mod.Enabled)), "order and switches");
    }

    static string RealZip(string file, string version, string id = "test.mod")
    {
        using var zip = System.IO.Compression.ZipFile.Open(file, System.IO.Compression.ZipArchiveMode.Create);
        using (var manifest = new StreamWriter(zip.CreateEntry("mod/hellforge-mod.json").Open()))
            manifest.Write($$$"""{"format": 1, "id": "{{{id}}}", "name": "Test", "version": "{{{version}}}", "description": "A test.", "gameplay": true, "code": {"dll": "test.dll", "sdk": 17}}""");
        using var source = new StreamWriter(zip.CreateEntry("mod/src/test.c").Open());
        source.Write("int test;");
        return file;
    }

    static void CopyProgram(string from, string to)
    {
        foreach (var folder in Directory.GetDirectories(from, "*", SearchOption.AllDirectories)) Directory.CreateDirectory(Path.Combine(to, Path.GetRelativePath(from, folder)));
        foreach (var file in Directory.GetFiles(from, "*", SearchOption.AllDirectories)) File.Copy(file, Path.Combine(to, Path.GetRelativePath(from, file)), overwrite: true);
    }
}
