using HellForgeDownloadManager.Adapters;
using HellForgeDownloadManager.Core;

namespace HellForgeDownloadManager.Tests;

public static class CheckerTests
{
    static async Task<IReadOnlyList<CheckResult>> CheckAll(World world, FakeNexus nexus, StateSession state) =>
        await new UpdateChecker(nexus, state).CheckAsync((await new InventoryReader(new FakeHellForge()).ReadAsync(world.Install)).Mods);

    [Test]
    public static async Task AKnownZipIsMatchedOnceAndItsPageReadOnce()
    {
        using var world = new World();
        using var store = world.Folder.Open(world.Install);
        var (nexus, state) = (new FakeNexus(), new StateSession(store));
        nexus.Publish(5, (1, world.Installed("a", "1.0"), "1.0"), (2, world.Download("a", "1.1"), "1.1"));
        var b = world.Installed("b", "3");
        nexus.ByMd5[World.Md5(b)] = [new(5, "Page 5", nexus.Pages[5].File(2)!)];
        var results = await CheckAll(world, nexus, state);
        Check.Equal("UpdateAvailable,Current", string.Join(",", results.Select(r => r.Status)));
        Check.Equal(1, nexus.PageReads, "page reads");
        await CheckAll(world, nexus, state);
        Check.Equal(2, nexus.Lookups, "a confirmed mapping is not looked up again");
        // a ZIP replaced by hand is another file, whatever the old mapping said
        File.Delete(b);
        world.Installed("b", "4");
        Check.Equal(CheckStatus.ChooseFile, (await CheckAll(world, nexus, state))[1].Status);
    }

    [Test]
    public static async Task WhatNexusCannotTellApartIsAsked()
    {
        using var world = new World();
        using var store = world.Folder.Open(world.Install);
        var (nexus, state) = (new FakeNexus(), new StateSession(store));
        var twin = world.Installed("a.twin", "1.0");
        nexus.Publish(5, (1, twin, "1.0"));
        nexus.Publish(6, (9, twin, "1.0"));
        world.Installed("b.unknown", "1.0");
        World.Zip(Path.Combine(world.Mods, "c 1 77 1 2026-12-06T09-15Z abc.zip"), "c.named", "1");
        nexus.Pages[77] = new(77, "C", "1", [FakeNexus.File_(70, "1")], []);
        var results = await CheckAll(world, nexus, state);
        Check.Equal("ChooseFile,NeedsLink,ChooseFile", string.Join(",", results.OrderBy(r => r.ModId).Select(r => r.Status)));
        Check.Equal(2, results.Single(r => r.ModId == "a.twin").Candidates.Count);
        Check.Equal(70L, results.Single(r => r.ModId == "c.named").Candidates.Single().File.FileId);
        Check.Equal(0, state.Current.Mappings.Count, "nothing was linked by guessing");
    }

    [Test]
    public static async Task ALostSignInStopsTheCheckAndIsNotCurrent()
    {
        using var world = new World();
        using var store = world.Folder.Open(world.Install);
        world.Installed("a", "1");
        world.Installed("b", "1");
        foreach (var failure in new[] { NexusFailure.SignInNeeded, NexusFailure.RateLimited })
        {
            var nexus = new FakeNexus { Error = new(failure, "no") };
            var results = await CheckAll(world, nexus, new(store));
            Check.That(results.Count == 2 && results.All(r => r.Status == CheckStatus.Unavailable), "both are unavailable");
            Check.Equal(1, nexus.Lookups, "requests after " + failure);
        }
    }
}
