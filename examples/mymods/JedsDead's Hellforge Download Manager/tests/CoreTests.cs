using HellForgeDownloadManager.Core;

namespace HellForgeDownloadManager.Tests;

public static class CoreTests
{
    static readonly NexusFile Old = FakeNexus.File_(1, "1.0", FileCategory.Old, 1), New = FakeNexus.File_(2, "1.1", FileCategory.Main, 2);

    static UpdateResult Resolve(string pageVersion, NexusFile[] files, (long, long)[] links, long installed = 1, string? reviewed = null) =>
        UpdateResolver.Resolve(new(5, "Page", pageVersion, files, [.. links.Select(l => new NexusFileUpdate(l.Item1, l.Item2))]),
            new("id", "sha", "1.0", "helldivers2", 5, installed, "Main file", "1.0") { ReviewedKey = reviewed });

    [Test]
    public static void AnUpdateFollowsTheAuthorsLinksToTheirEnd()
    {
        var last = FakeNexus.File_(3, "nightly-β", FileCategory.Main, 3);
        var result = Resolve("nightly-β", [Old, New with { Category = FileCategory.Old }, last], [(1, 2), (2, 3)]);
        Check.Equal(UpdateStatus.UpdateAvailable, result.Status);
        Check.Equal(3L, result.Target!.FileId);
    }

    [Test]
    public static void TheSameVersionTextInAnotherFileIsAnUpdate() =>
        Check.Equal(UpdateStatus.UpdateAvailable, Resolve("1.0", [Old, New with { Version = "1.0" }], [(1, 2)]).Status);

    [Test]
    public static void ANewOptionalFileIsNoUpdateOfAMainFile()
    {
        var main = Old with { Category = FileCategory.Main };
        Check.Equal(UpdateStatus.Current, Resolve("1.0", [main, FakeNexus.File_(9, "2.0", FileCategory.Optional, 9)], []).Status);
    }

    [Test]
    public static void WhatTheAuthorDidNotLinkIsReviewed()
    {
        var main = Old with { Category = FileCategory.Main };
        (string, UpdateResult)[] cases =
        [
            ("a branch", Resolve("1.1", [Old, New, FakeNexus.File_(3, "1.2")], [(1, 2), (1, 3)])),
            ("a circle", Resolve("1.0", [Old, New], [(1, 2), (2, 1)])),
            ("an unlinked newer main file", Resolve("1.0", [main, New], [])),
            ("only the page's version", Resolve("1.1", [main], [])),
            ("a retired file", Resolve("1.0", [Old], [])),
            ("a removed file", Resolve("1.0", [New], [])),
            ("a removed replacement", Resolve("1.0", [Old, New with { Category = FileCategory.Deleted }], [(1, 2)]))
        ];
        foreach (var (what, result) in cases)
        {
            Check.Equal(UpdateStatus.ReviewFiles, result.Status, what);
            Check.That(result.Target == null, what + " names no file");
        }
    }

    [Test]
    public static void StayingOnAVersionHoldsUntilThePageChanges()
    {
        var main = Old with { Category = FileCategory.Main };
        var key = Resolve("1.1", [main], []).ReviewKey;
        Check.Equal(UpdateStatus.Current, Resolve("1.1", [main], [], reviewed: key).Status);
        Check.Equal(UpdateStatus.ReviewFiles, Resolve("1.2", [main], [], reviewed: key).Status);
        Check.Equal(UpdateStatus.ReviewFiles, Resolve("1.1", [main, New], [], reviewed: key).Status);
    }

    [Test]
    public static void OnlyHelldivers2PagesOfNexusAreLinks()
    {
        foreach (var good in new[] { "https://www.nexusmods.com/helldivers2/mods/20083", "https://nexusmods.com/games/helldivers2/mods/20083?tab=files", " https://www.nexusmods.com/helldivers2/mods/20083/ " })
            Check.Equal(20083L, NexusLinks.ModIdOf(good), good);
        foreach (var bad in new[] { null, "", "20083", "https://www.nexusmods.com/skyrim/mods/20083", "https://www.nexusmods.com.evil.example/helldivers2/mods/1",
            "https://evil.example/www.nexusmods.com/helldivers2/mods/1", "https://a@www.nexusmods.com/helldivers2/mods/1", "file:///helldivers2/mods/1", "https://www.nexusmods.com/helldivers2/mods/0" })
            Check.Equal(null, NexusLinks.ModIdOf(bad), bad ?? "null");
    }

    [Test]
    public static void ADownloadsNameSuggestsItsPage()
    {
        Check.Equal(19430L, NexusLinks.ModIdFromFileName(@"C:\x\Low Gravity 1.0.0 19430 1.0.0 2026-12-06T09-15Z M4l7ErXo2.zip"));
        Check.Equal(18609L, NexusLinks.ModIdFromFileName("Lost Contact 0.4.1 18609 0.4.1 2026-11-08T06-45Z QXOHm3pzp (1).zip"));
        Check.Equal(16292L, NexusLinks.ModIdFromFolder(@"C:\x\mods\Bingus Shared Loader 16292 20 2026-10-18T20-19Z 4vESLD0Ad\inner"));
        Check.Equal(null, NexusLinks.ModIdFromFolder(@"C:\x\mods\HD2Runtime-0.50.1"));
        Check.Equal(null, NexusLinks.ModIdFromFileName("Vanilla Plus Megapack.zip"));
    }

    [Test]
    public static async Task AZipIsReadOnlyWhenItHoldsOneMod()
    {
        using var world = new World();
        Check.Equal(new ModZip("a.b", "a.b name", "1.0"), ModArchive.Read(world.Download("a.b", "1.0")));
        (string Name, string Extra)[] bad = [("two", "other/hellforge-mod.json"), ("legacy", "x/bts-mod.json"), ("nested", "mod/inner.zip"), ("escape", "../evil.txt"),
            ("rooted", "/evil.txt"), ("drive", "C:/evil.txt")];
        foreach (var (name, extra) in bad) await Check.Throws<ModZipException>(() => Task.Run(() => ModArchive.Read(world.Download(name, "1", extra))));
        var broken = Path.Combine(world.Downloads, "broken.zip");
        File.WriteAllText(broken, "not a zip");
        await Check.Throws<ModZipException>(() => Task.Run(() => ModArchive.Read(broken)));
    }

    [Test]
    public static void ModsThatNeedHellForgeSayWhy()
    {
        using var world = new World();
        var good = FakeHellForge.Mod("a", world.Installed("a", "1.0"));
        string? Reason(CliMod mod, params CliMod[] others) => Eligibility.ManualReason(mod, world.Install, [mod, .. others]);
        Check.Equal(null, Reason(good));
        CliMod[] manual = [good with { Archive = null }, good with { Tags = ["bundled"] }, good with { Tags = ["pack"] }, good with { Removable = false },
            good with { Unsupported = "too new" }, good with { Archive = world.Download("a", "2.0") }, good with { Archive = Path.Combine(world.Mods, "gone.zip") }];
        foreach (var mod in manual) Check.That(Reason(mod) is { Length: > 0 }, mod.ToString());
        Check.That(Reason(good, good) != null, "two mods with one id");
        Check.Equal(null, Reason(good with { Group = "cosmetic", Tags = ["source"] }), "a cosmetic mod that is still a ZIP");
    }
}
