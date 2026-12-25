using System.Net;
using HellForgeDownloadManager.Adapters;
using HellForgeDownloadManager.Core;

namespace HellForgeDownloadManager.Tests;

public static class AdapterTests
{
    static string Fixture(string name) => File.ReadAllText(Path.Combine(AppContext.BaseDirectory, "fixtures", name));

    // Answers by the end of the address and keeps the requests.
    sealed class FakeHttp(Func<HttpRequestMessage, HttpResponseMessage> answer) : HttpMessageHandler
    {
        public readonly List<HttpRequestMessage> Requests = [];
        protected override Task<HttpResponseMessage> SendAsync(HttpRequestMessage request, CancellationToken cancel)
        {
            Requests.Add(request);
            return Task.FromResult(answer(request));
        }
    }

    static HttpResponseMessage Json(string text) => new(HttpStatusCode.OK) { Content = new StringContent(text) };
    static HttpResponseMessage Status(HttpStatusCode code) => new(code) { Content = new StringContent("{}") };
    static NexusClient Client(HttpMessageHandler http, string? key = "secret-key") => new(new FakeCredentials(key), "0.1.0", handler: http);

    [Test]
    public static void TheCliFixturesAreRead()
    {
        var status = CliJson.Status(new(0, Fixture("cli-status.json"), ""));
        Check.That(!status.SessionRunning && status.Install.EndsWith("It's HellForge"), status.ToString());
        var list = CliJson.Mods(new(0, Fixture("cli-mods.json"), ""));
        Check.Equal(3, list.Mods.Count);
        Check.That(list.Mods.Single(m => m.Id == "example.gravity") is { Enabled: false, Removable: true, Archive: not null }, "the disabled mod");
        Check.That(list.Mods.All(m => m.Icon!.EndsWith("icon.png")), "icons");
        Check.Equal(1, list.Problems.Count, "warnings");
    }

    [Test]
    public static async Task ACliFailureSaysWhy()
    {
        Task Mods(CliRun run) => Task.Run(() => CliJson.Mods(run));
        Check.Equal("the mod is open", (await Check.Throws<HellForgeException>(() => Mods(new(1, "", "HellForge: the mod is open\r\n")))).Message);
        Check.That((await Check.Throws<HellForgeException>(() => Mods(new(1, "", "HellForge: Unknown command: mods")))).Message.Contains("too old"), "an old HellForge");
        foreach (var output in new[] { "", "{", "[]", "{}", """{"mods": [{"id": "a"}], "problems": []}""", """{"mods": 1, "problems": []}""" })
            await Check.Throws<HellForgeException>(() => Mods(new(0, output, "")));
        await Check.Throws<HellForgeException>(() => new HellForgeCli().StatusAsync(Path.GetTempPath()));
    }

    [Test]
    public static async Task NexusAnswersAreRead()
    {
        var http = new FakeHttp(r => Json(Fixture(r.RequestUri!.AbsolutePath switch
        {
            var p when p.EndsWith("/files.json") => "nexus-files.json",
            var p when p.Contains("/md5_search/") => "nexus-md5.json",
            _ => "nexus-mod.json"
        })));
        using var client = Client(http);
        var page = await client.PageAsync(500);
        Check.Equal("1.1.0", page.Version);
        Check.Equal("100>101", string.Join(",", page.Updates.Select(u => $"{u.OldFileId}>{u.NewFileId}")));
        Check.That(page.File(102) is { Version: "v2-beta", Category: FileCategory.Optional, Bytes: 900 }, "the optional file");
        Check.Equal(100L, (await client.FindByMd5Async("abc")).Single().File.FileId);
        foreach (var request in http.Requests)
        {
            Check.Equal("api.nexusmods.com", request.RequestUri!.Host);
            Check.Equal("secret-key", request.Headers.GetValues("apikey").Single());
            Check.Equal("0.1.0", request.Headers.GetValues("Application-Version").Single());
            Check.That(request.Headers.Contains("Application-Name"), "the application is named");
        }
    }

    [Test]
    public static async Task NexusFailuresAreToldApart()
    {
        (HttpStatusCode, NexusFailure)[] cases = [(HttpStatusCode.Unauthorized, NexusFailure.SignInNeeded), (HttpStatusCode.TooManyRequests, NexusFailure.RateLimited),
            (HttpStatusCode.NotFound, NexusFailure.NotFound), (HttpStatusCode.Forbidden, NexusFailure.Forbidden), (HttpStatusCode.BadGateway, NexusFailure.Unavailable),
            (HttpStatusCode.Redirect, NexusFailure.Unavailable)];
        foreach (var (code, failure) in cases)
        {
            using var client = Client(new FakeHttp(_ => Status(code)));
            Check.Equal(failure, (await Check.Throws<NexusException>(() => client.PageAsync(1))).Failure, code.ToString());
        }
        using var offline = Client(new FakeHttp(_ => throw new HttpRequestException("no network")));
        Check.Equal(NexusFailure.Unavailable, (await Check.Throws<NexusException>(() => offline.PageAsync(1))).Failure);
        using var garbled = Client(new FakeHttp(_ => Json("""{"files": 1}""")));
        Check.Equal(NexusFailure.Unavailable, (await Check.Throws<NexusException>(() => garbled.PageAsync(1))).Failure);
        using var unknown = Client(new FakeHttp(_ => Status(HttpStatusCode.NotFound)));
        Check.Equal(0, (await unknown.FindByMd5Async("abc")).Count, "a file Nexus does not know");
        var none = new FakeHttp(_ => Json("{}"));
        using var signedOut = Client(none, key: null);
        Check.Equal(NexusFailure.SignInNeeded, (await Check.Throws<NexusException>(() => signedOut.PageAsync(1))).Failure);
        Check.Equal(0, none.Requests.Count, "requests without a key");
    }

    [Test]
    public static async Task ASpentRateLimitSendsNothingMore()
    {
        var http = new FakeHttp(_ =>
        {
            var last = Json("[]");
            last.Headers.Add("x-rl-hourly-remaining", "0");
            last.Headers.Add("x-rl-daily-remaining", "0");
            last.Headers.Add("x-rl-hourly-reset", DateTimeOffset.UtcNow.AddMinutes(30).ToString("O"));
            return last;
        });
        using var client = Client(http);
        await client.FindByMd5Async("a");
        Check.Equal(NexusFailure.RateLimited, (await Check.Throws<NexusException>(() => client.FindByMd5Async("b"))).Failure);
        Check.Equal(1, http.Requests.Count);
    }

    [Test]
    public static async Task ADownloadKeepsTheKeyFromTheFileServer()
    {
        using var world = new World();
        var link = "https://files.example/x.zip?token=signed";
        var http = new FakeHttp(r => r.RequestUri!.Host == "files.example" ? new(HttpStatusCode.OK) { Content = new ByteArrayContent([1, 2, 3]) }
            : Json($$"""[{"URI": "{{link}}", "name": "CDN"}]"""));
        using var client = Client(http);
        var target = Path.Combine(world.Root, "x");
        await client.DownloadAsync(5, 2, target, null);
        Check.Equal(3L, new FileInfo(target).Length);
        Check.That(!http.Requests[1].Headers.Contains("apikey"), "the key goes only to the API");
        link = "http://files.example/x.zip";
        await Check.Throws<NexusException>(() => client.DownloadAsync(5, 2, target + "2", null));
    }

    [Test]
    public static void TheLogHoldsNoKeysOrSignedLinks()
    {
        var text = AppLog.Redact("GET https://files.example/x.zip?md5=abc&expires=1 apikey: s3cr3t== done");
        Check.That(!text.Contains("abc") && !text.Contains("s3cr3t") && text.Contains("https://files.example/x.zip") && text.EndsWith("done"), text);
    }

    [Test]
    public static async Task TheStateSurvivesARestartAndIsNeverReplacedByAnEmptyOne()
    {
        using var world = new World();
        string folder;
        using (var store = world.Folder.Open(world.Install))
        {
            folder = Path.GetDirectoryName(store.BackupFolder)!;
            var inventory = await new InventoryReader(new FakeHellForge()).ReadAsync(world.Install);
            store.Save(store.Load().WithMapping("a", new("a", "sha", "1", "helldivers2", 5, 6, "Main", "1")) with { LastInventory = inventory });
            await Check.Throws<StateException>(() => Task.Run(() => world.Folder.Open(world.Install)));
            using var other = world.Folder.Open(Path.Combine(world.Root, "Other HellForge"));
            Check.Equal(0, other.Load().Mappings.Count, "another installation's links");
        }
        using (var store = world.Folder.Open(world.Install + "\\")) Check.Equal(6L, store.Load().Mapping("a")!.FileId);
        File.WriteAllText(Path.Combine(folder, "state.json"), "{ damaged");
        await Check.Throws<StateException>(() => Task.Run(() => world.Folder.Open(world.Install)));
        Check.Equal("{ damaged", File.ReadAllText(Path.Combine(folder, "state.json")));
        world.Folder.LastInstallation = world.Install;
        Check.Equal(world.Install, world.Folder.LastInstallation);
    }

    [Test]
    public static async Task AnInstallationIsFoundAndChecked()
    {
        using var world = new World();
        Directory.Move(world.Install, Path.Combine(world.Root, "HellForge"));
        var found = InstallationLocator.Find([world.Root, world.Root, "", world.Downloads]);
        Check.Equal(Path.Combine(world.Root, "HellForge"), found.Single());
        Check.Equal(found[0], await InstallationLocator.ValidateAsync(found[0] + "\\", new FakeHellForge()));
        await Check.Throws<HellForgeException>(() => InstallationLocator.ValidateAsync(world.Downloads, new FakeHellForge()));
    }

    [Test]
    public static void TheKeyIsKeptInCredentialManager()
    {
        if (!OperatingSystem.IsWindows()) return;
        var store = new WindowsCredentialStore("JedsDead.HellForgeDownloadManager.Tests/" + Guid.NewGuid());
        Check.Equal(null, store.Read());
        try
        {
            store.Save("test-key==");
            Check.Equal("test-key==", store.Read());
        }
        finally { store.Delete(); }
        Check.Equal(null, store.Read());
    }
}
