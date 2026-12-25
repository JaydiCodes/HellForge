using System.Globalization;
using System.Net;
using System.Text.Json;
using HellForgeDownloadManager.Core;

namespace HellForgeDownloadManager.Adapters;

// The few methods of Nexus Mods' v1 API the manager needs, under its acceptable use policy: every request names the
// application and its version, and is made for something the player just did.
public sealed class NexusClient : INexusClient, IDisposable
{
    const string Api = "https://api.nexusmods.com/v1/";
    const string Games = "games/" + NexusLinks.Game + "/mods/";
    static readonly TimeSpan ApiTimeout = TimeSpan.FromSeconds(30);

    readonly HttpClient api, files;
    readonly ICredentialStore credentials;
    readonly AppLog? log;
    readonly TimeProvider clock;
    DateTimeOffset blockedUntil;

    // handler: a stand-in for the network, in tests
    public NexusClient(ICredentialStore credentials, string version, AppLog? log = null, HttpMessageHandler? handler = null, TimeProvider? clock = null)
    {
        this.credentials = credentials;
        this.log = log;
        this.clock = clock ?? TimeProvider.System;
        // a redirect would carry the key's header to another address
        api = new(handler ?? new SocketsHttpHandler { AllowAutoRedirect = false }) { BaseAddress = new(Api), Timeout = ApiTimeout };
        files = new(handler ?? new SocketsHttpHandler { ConnectTimeout = ApiTimeout }) { Timeout = Timeout.InfiniteTimeSpan };
        foreach (var client in new[] { api, files })
        {
            client.DefaultRequestHeaders.Add("Application-Name", "JedsDead HellForge Download Manager");
            client.DefaultRequestHeaders.Add("Application-Version", version);
            client.DefaultRequestHeaders.UserAgent.ParseAdd("HellForgeDownloadManager/" + version);
        }
    }

    public async Task<NexusUser> ValidateAsync(CancellationToken cancel = default)
    {
        using var json = await GetAsync("users/validate.json", cancel);
        return Read(() => new NexusUser(Text(json.RootElement, "name"), json.RootElement.GetProperty("is_premium").GetBoolean()));
    }

    public async Task<NexusPage> PageAsync(long modId, CancellationToken cancel = default)
    {
        using var mod = await GetAsync($"{Games}{modId}.json", cancel);
        using var list = await GetAsync($"{Games}{modId}/files.json", cancel);
        return Read(() => new NexusPage(modId, Text(mod.RootElement, "name"), Text(mod.RootElement, "version"),
            [.. list.RootElement.GetProperty("files").EnumerateArray().Select(ReadFile)],
            [.. list.RootElement.GetProperty("file_updates").EnumerateArray()
                .Select(u => new NexusFileUpdate(u.GetProperty("old_file_id").GetInt64(), u.GetProperty("new_file_id").GetInt64()))]));
    }

    public async Task<IReadOnlyList<NexusMatch>> FindByMd5Async(string md5, CancellationToken cancel = default)
    {
        JsonDocument json;
        try { json = await GetAsync($"{Games}md5_search/{md5}.json", cancel); }
        catch (NexusException error) when (error.Failure == NexusFailure.NotFound) { return []; }
        using (json)
            return Read(() => json.RootElement.EnumerateArray().Select(match =>
            {
                var mod = match.GetProperty("mod");
                return new NexusMatch(mod.GetProperty("mod_id").GetInt64(), Text(mod, "name"), ReadFile(match.GetProperty("file_details")));
            }).ToList());
    }

    public async Task DownloadAsync(long modId, long fileId, string target, IProgress<long>? progress, CancellationToken cancel = default)
    {
        // asked for right before use: the link is signed and expires
        Uri link;
        using (var json = await GetAsync($"{Games}{modId}/files/{fileId}/download_link.json", cancel))
            link = Read(() => new Uri(json.RootElement[0].GetProperty("URI").GetString()!));
        if (link.Scheme != Uri.UriSchemeHttps) throw new NexusException(NexusFailure.Unavailable, "Nexus gave a download link that is not secure.");
        try
        {
            using var response = await files.GetAsync(link, HttpCompletionOption.ResponseHeadersRead, cancel);
            if (!response.IsSuccessStatusCode)
                throw new NexusException(NexusFailure.Unavailable, $"The download failed ({(int)response.StatusCode}). Try again.");
            await using var source = await response.Content.ReadAsStreamAsync(cancel);
            await using var file = new FileStream(target, FileMode.CreateNew, FileAccess.Write, FileShare.None, 1 << 17, useAsync: true);
            var got = await Hashes.CopyAsync(source, file, progress, cancel);
            if (response.Content.Headers.ContentLength is { } expected && expected != got.Bytes)
                throw new NexusException(NexusFailure.Unavailable, "The download stopped early. Try again.");
        }
        catch (Exception error) when (error is HttpRequestException or HttpIOException) { throw Unreachable(error); }
    }

    async Task<JsonDocument> GetAsync(string path, CancellationToken cancel)
    {
        var key = credentials.Read() ?? throw new NexusException(NexusFailure.SignInNeeded, "Add your Nexus API key to check for updates.");
        if (clock.GetUtcNow() < blockedUntil) throw Limited();
        using var request = new HttpRequestMessage(HttpMethod.Get, path);
        request.Headers.TryAddWithoutValidation("apikey", key);
        try
        {
            using var response = await api.SendAsync(request, cancel);
            log?.Write($"Nexus {path}: {(int)response.StatusCode}");
            ReadLimits(response);
            ThrowIfFailed(response);
            return JsonDocument.Parse(await response.Content.ReadAsStringAsync(cancel));
        }
        catch (HttpRequestException error) { throw Unreachable(error); }
        catch (JsonException error) { throw Unreadable(error); }
        catch (OperationCanceledException error) when (!cancel.IsCancellationRequested) { throw Unreachable(error); }
    }

    // Requests stop at the limit: Nexus blocks applications that go on after it. A spent day still allows the hour's.
    void ReadLimits(HttpResponseMessage response)
    {
        var spent = Header(response, "x-rl-hourly-remaining") == "0" && Header(response, "x-rl-daily-remaining") == "0";
        if (!spent && response.StatusCode != HttpStatusCode.TooManyRequests) return;
        var now = clock.GetUtcNow();
        blockedUntil = spent && DateTimeOffset.TryParse(Header(response, "x-rl-hourly-reset"), CultureInfo.InvariantCulture,
            DateTimeStyles.AssumeUniversal, out var reset) && reset > now ? reset
            : now + (response.Headers.RetryAfter?.Delta ?? TimeSpan.FromMinutes(1));
    }

    static string? Header(HttpResponseMessage response, string name) => response.Headers.TryGetValues(name, out var values) ? values.FirstOrDefault() : null;

    void ThrowIfFailed(HttpResponseMessage response)
    {
        if (response.IsSuccessStatusCode) return;
        throw response.StatusCode switch
        {
            HttpStatusCode.Unauthorized => new NexusException(NexusFailure.SignInNeeded, "Nexus did not accept your API key. Add it again."),
            HttpStatusCode.TooManyRequests => Limited(),
            HttpStatusCode.NotFound => new NexusException(NexusFailure.NotFound, "Nexus has no such mod or file."),
            HttpStatusCode.Forbidden => new NexusException(NexusFailure.Forbidden, "Nexus does not allow this for your account or this mod."),
            var status => new NexusException(NexusFailure.Unavailable, $"Nexus is not answering properly ({(int)status}). Try again later.")
        };
    }

    NexusException Limited() => new(NexusFailure.RateLimited, $"Nexus's request limit is reached. Try again after {blockedUntil.ToLocalTime():t}.");
    static NexusException Unreachable(Exception inner) => new(NexusFailure.Unavailable, "Nexus could not be reached. Check your connection.", inner);
    static NexusException Unreadable(Exception inner) => new(NexusFailure.Unavailable, "Nexus's answer could not be read. Try again later.", inner);

    static T Read<T>(Func<T> read)
    {
        try { return read(); }
        catch (Exception error) when (error is KeyNotFoundException or InvalidOperationException or FormatException or IndexOutOfRangeException or ArgumentNullException)
        {
            throw Unreadable(error);
        }
    }

    static NexusFile ReadFile(JsonElement file) => new(file.GetProperty("file_id").GetInt64(), Text(file, "name"), Text(file, "version"),
        (FileCategory)file.GetProperty("category_id").GetInt32(), Text(file, "file_name"),
        file.TryGetProperty("size_in_bytes", out var size) && size.ValueKind == JsonValueKind.Number ? size.GetInt64() : null,
        DateTimeOffset.FromUnixTimeSeconds(file.GetProperty("uploaded_timestamp").GetInt64()).UtcDateTime);

    static string Text(JsonElement from, string key) =>
        from.TryGetProperty(key, out var value) && value.ValueKind == JsonValueKind.String ? value.GetString()! : "";

    public void Dispose()
    {
        api.Dispose();
        files.Dispose();
    }
}
