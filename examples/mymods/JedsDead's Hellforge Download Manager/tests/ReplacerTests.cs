using HellForgeDownloadManager.Adapters;
using HellForgeDownloadManager.Core;

namespace HellForgeDownloadManager.Tests;

public static class ReplacerTests
{
    // A mod at 1.0 with 1.1 on Nexus, approved and downloaded.
    sealed class Scene : IDisposable
    {
        public readonly World World = new();
        public readonly FakeHellForge HellForge = new();
        public readonly FakeNexus Nexus = new();
        public readonly FakeDisk Disk = new();
        public JsonStateStore Store;
        public StateSession State;
        public Replacer Replacer;
        public readonly string OldSha, NewSha, NewZip;
        public readonly Approval Approval;

        public Scene()
        {
            var old = World.Installed("mod.a", "1.0");
            NewZip = World.Download("mod.a", "1.1");
            (OldSha, NewSha) = (World.Sha(old), World.Sha(NewZip));
            var kept = Path.Combine(World.Root, "published.zip");
            File.Copy(old, kept);
            var page = Nexus.Publish(5, (1, kept, "1.0"), (2, NewZip, "1.1"));
            Approval = new("mod.a", "Mod A", OldSha, "1.0", 5, page.File(2)!);
            Open();
        }

        [System.Diagnostics.CodeAnalysis.MemberNotNull(nameof(Store), nameof(State), nameof(Replacer))]
        public void Open()
        {
            Store?.Dispose();
            Store = World.Folder.Open(World.Install);
            State = new(Store);
            Replacer = new(HellForge, State, Disk);
        }

        public Task<StagedZip> Stage(string? file = null) => new Stager(Nexus, Store, Disk).FromFileAsync(Approval, file ?? NewZip);
        public async Task<ReplaceResult> Update() => await Replacer.UpdateAsync(Approval, await Stage());
        public string? InstalledSha => Directory.GetFiles(World.Mods, "*.zip") is [var one] ? World.Sha(one) : null;
        public int Staged => Directory.GetDirectories(Store.StagingFolder).Length;
        public void Dispose() { Store.Dispose(); World.Dispose(); }
    }

    [Test]
    public static async Task AnUpdateAndItsRestoreKeepExactBytes()
    {
        using var scene = new Scene();
        var updated = await scene.Update();
        Check.Equal(Outcome.Completed, updated.Outcome, updated.Message);
        Check.Equal(scene.NewSha, scene.InstalledSha);
        Check.Equal(2L, scene.State.Current.Mapping("mod.a")!.FileId);
        Check.That(File.Exists(scene.NewZip) && scene.Staged == 0, "the player's download stays and the staged copy goes");
        var backup = scene.State.Current.Backups.Single();
        Check.Equal(scene.OldSha, World.Sha(backup.File));

        var restored = await scene.Replacer.RestoreAsync(backup, scene.NewSha);
        Check.Equal(Outcome.Completed, restored.Outcome, restored.Message);
        Check.Equal(scene.OldSha, scene.InstalledSha);
        Check.Equal("1.0,1.1", string.Join(",", scene.State.Current.Backups.Select(b => b.Version).Order()));
        Check.That(File.Exists(backup.File), "a restored version keeps its backup");
    }

    [Test]
    public static async Task EveryEarlierVersionIsKept()
    {
        using var scene = new Scene();
        foreach (var version in new[] { "1.1", "1.2", "1.3", "1.4" })
        {
            var zip = version == "1.1" ? scene.NewZip : scene.World.Download("mod.a", version);
            var page = scene.Nexus.Publish(5, (long.Parse(version.Replace(".", "")), zip, version));
            var approval = scene.Approval with { OldSha256 = scene.InstalledSha!, Target = page.Files[0] };
            var staged = await new Stager(scene.Nexus, scene.Store, scene.Disk).FromFileAsync(approval, zip);
            Check.Equal(Outcome.Completed, (await scene.Replacer.UpdateAsync(approval, staged)).Outcome);
        }
        Check.Equal("1.3,1.2,1.1,1.0", string.Join(",", scene.State.Current.Backups.OrderByDescending(b => b.SavedUtc).Select(b => b.Version)));
        Check.Equal(4, Directory.GetFiles(scene.Store.BackupFolder, "*.zip", SearchOption.AllDirectories).Length);
    }

    [Test]
    public static async Task StorageIsMeasuredAndAVersionDeletedOnlyWhenNotNeeded()
    {
        using var scene = new Scene();
        scene.HellForge.Fault = Fault.AfterDelete;
        await scene.Update();
        var backup = scene.State.Current.Backups.Single();
        await Check.Throws<UpdateRefusedException>(() => scene.Replacer.DeleteBackupAsync(backup));
        Check.That(File.Exists(backup.File) && Storage.Read(scene.World.Folder.Root, scene.State, scene.Disk).Versions.Single().InUse, "still needed");
        scene.HellForge.Fault = Fault.None;
        await scene.Replacer.RestoreMissingAsync();

        var outside = scene.World.Download("mod.a", "outside");
        await Check.Throws<UpdateRefusedException>(() => scene.Replacer.DeleteBackupAsync(backup with { File = outside }));
        Check.That(File.Exists(outside), "only the manager's own backups are deleted");
        using (var other = scene.World.Folder.Open(Path.Combine(scene.World.Root, "Other")))
            File.WriteAllBytes(Path.Combine(other.BackupFolder, "x"), new byte[5000]);
        var before = Storage.Read(scene.World.Folder.Root, scene.State, scene.Disk);
        Check.Equal(new FileInfo(backup.File).Length, before.VersionBytes);
        Check.Equal(5000L, before.OtherInstallationBytes);
        await scene.Replacer.DeleteBackupAsync(backup);
        var after = Storage.Read(scene.World.Folder.Root, scene.State, scene.Disk);
        Check.That(after.VersionBytes == 0 && after.Versions.Count == 0 && !File.Exists(backup.File), "deleted");
        Check.Equal(scene.OldSha, scene.InstalledSha, "the installed mod");
    }

    [Test]
    public static async Task ARefusalByHellForgeChangesNothing()
    {
        using var scene = new Scene();
        scene.HellForge.Fault = Fault.BeforeDelete;
        var result = await scene.Update();
        Check.Equal(Outcome.Unchanged, result.Outcome);
        Check.That(result.Message.Contains("refused"), result.Message);
        Check.That(scene.State.Current.Pending == null && scene.InstalledSha == scene.OldSha, "as before");
    }

    [Test]
    public static async Task AModLostHalfwayIsRestoredFromItsBackup()
    {
        using var scene = new Scene();
        scene.HellForge.Fault = Fault.AfterDelete;
        Check.Equal(Outcome.Missing, (await scene.Update()).Outcome);
        Check.That(scene.State.Current.Pending != null, "the attempt is still recorded");
        await Check.Throws<UpdateRefusedException>(async () => await scene.Replacer.UpdateAsync(scene.Approval, await scene.Stage()));

        scene.Open(); // the manager was restarted
        scene.HellForge.Fault = Fault.None;
        Check.Equal(Outcome.Missing, (await scene.Replacer.ResumeAsync())!.Outcome);
        Check.Equal(Outcome.Unchanged, (await scene.Replacer.RestoreMissingAsync()).Outcome);
        Check.Equal(scene.OldSha, scene.InstalledSha);
        Check.That(scene.State.Current.Pending == null, "nothing is pending");
    }

    [Test]
    public static async Task AnUpdateFinishedBeforeItWasRecordedIsRecognized()
    {
        using var scene = new Scene();
        scene.HellForge.Fault = Fault.Crash;
        await Check.Throws<InvalidOperationException>(() => scene.Update());
        File.Copy(scene.NewZip, Path.Combine(scene.World.Mods, "new.zip")); // HellForge went on after the manager was closed
        scene.HellForge.Fault = Fault.None;
        scene.Open();
        Check.Equal(Outcome.Completed, (await scene.Replacer.ResumeAsync())!.Outcome);
        Check.Equal(scene.NewSha, scene.State.Current.Mapping("mod.a")!.ArchiveSha256);
        Check.Equal(null, await scene.Replacer.ResumeAsync());
        Check.Equal(0, scene.Staged, "staged copies");
    }

    [Test]
    public static async Task UnexpectedBytesAreNeverOverwritten()
    {
        using var scene = new Scene();
        scene.HellForge.Fault = Fault.WrongBytes;
        Check.Equal(Outcome.Unexpected, (await scene.Update()).Outcome);
        var adds = scene.HellForge.Adds;
        Check.Equal(Outcome.Unexpected, (await scene.Replacer.RestoreMissingAsync()).Outcome);
        Check.Equal(adds, scene.HellForge.Adds, "mod-add calls");
        await scene.Replacer.AcceptInstalledAsync();
        Check.That(scene.State.Current is { Pending: null, Backups.Count: 1 } && scene.State.Current.Mapping("mod.a") == null, "kept, with its backup");
    }

    [Test]
    public static async Task AModHiddenByASecondCopyIsNotCalledMissing()
    {
        using var scene = new Scene();
        scene.HellForge.Fault = Fault.Crash;
        await Check.Throws<InvalidOperationException>(() => scene.Update());
        World.Zip(Path.Combine(scene.World.Mods, "one.zip"), "mod.a", "1.0");
        World.Zip(Path.Combine(scene.World.Mods, "two.zip"), "mod.a", "1.1");
        Check.Equal(Outcome.Unexpected, (await scene.Replacer.ResumeAsync())!.Outcome);
    }

    [Test]
    public static async Task NothingIsReplacedWhenTheApprovedBytesChanged()
    {
        using var scene = new Scene();
        var staged = await scene.Stage();
        File.Delete(Directory.GetFiles(scene.World.Mods)[0]);
        scene.World.Installed("mod.a", "1.0-local");
        await Check.Throws<UpdateRefusedException>(() => scene.Replacer.UpdateAsync(scene.Approval, staged));
        Check.Equal(0, scene.HellForge.Adds);
        Check.That(scene.State.Current.Pending == null, "nothing is pending");
    }

    [Test]
    public static async Task ASessionOrAFullDiskStopsBeforeAnyChange()
    {
        using var scene = new Scene();
        var staged = await scene.Stage();
        scene.HellForge.SessionRunning = true;
        await Check.Throws<SessionRunningException>(() => scene.Replacer.UpdateAsync(scene.Approval, staged));
        scene.HellForge.SessionRunning = false;
        staged = await scene.Stage();
        scene.Disk.Free = 1000;
        await Check.Throws<UpdateRefusedException>(() => scene.Replacer.UpdateAsync(scene.Approval, staged));
        await Check.Throws<UpdateRefusedException>(() => scene.Stage());
        Check.That(scene.HellForge.Adds == 0 && scene.InstalledSha == scene.OldSha && scene.Staged == 0, "as before");
    }

    [Test]
    public static async Task ADamagedBackupIsNotInstalled()
    {
        using var scene = new Scene();
        await scene.Update();
        var backup = scene.State.Current.Backups.Single();
        File.AppendAllText(backup.File, "x");
        await Check.Throws<UpdateRefusedException>(() => scene.Replacer.RestoreAsync(backup, scene.NewSha));
        Check.Equal(scene.NewSha, scene.InstalledSha);
    }

    [Test]
    public static async Task OnlyTheApprovedFileIsStaged()
    {
        using var scene = new Scene();
        var world = scene.World;
        var unknown = world.Download("mod.a", "1.1-repacked");
        var other = world.Download("mod.b", "1.0");
        var sameMod = world.Download("mod.a", "hard-mode");
        scene.Nexus.Publish(6, (60, other, "1.0"));
        scene.Nexus.Publish(5, (3, sameMod, "2.0"));
        var partial = Path.Combine(world.Downloads, "x.zip.crdownload");
        File.Copy(scene.NewZip, partial);
        foreach (var wrong in new[] { unknown, other, sameMod, partial, Directory.GetFiles(world.Mods)[0], Path.Combine(world.Downloads, "gone.zip") })
            await Check.Throws<UpdateRefusedException>(() => scene.Stage(wrong));
        using (new FileStream(scene.NewZip, FileMode.Open, FileAccess.ReadWrite, FileShare.ReadWrite))
            await Check.Throws<UpdateRefusedException>(() => scene.Stage()); // a browser is still writing it
        Check.Equal(0, scene.Staged, "staged copies");
    }
}
