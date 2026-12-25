using System.ComponentModel;
using System.Diagnostics;
using System.Text.Json;
using HellForgeDownloadManager.Core;

namespace HellForgeDownloadManager.Adapters;

public sealed record CliRun(int ExitCode, string Output, string Error);

// Runs the installed HellForge.Cli.exe (docs/external-launchers.md): JSON on standard output, "HellForge: <why>" on
// standard error and exit code 1 for a failure.
public sealed class HellForgeCli(AppLog? log = null) : IHellForgeCli
{
    static readonly TimeSpan ReadTimeout = TimeSpan.FromMinutes(5);
    // ending this one early is what leaves a mod half replaced, so it only guards against a command that never returns
    static readonly TimeSpan AddTimeout = TimeSpan.FromMinutes(30);

    public async Task<CliStatus> StatusAsync(string installation, CancellationToken cancel = default) =>
        CliJson.Status(await RunAsync(installation, ReadTimeout, cancel, "status"));

    public async Task<CliInventory> ModsAsync(string installation, CancellationToken cancel = default) =>
        CliJson.Mods(await RunAsync(installation, ReadTimeout, cancel, "mods"));

    public async Task AddAsync(string installation, string zip) =>
        CliJson.Object(await RunAsync(installation, AddTimeout, CancellationToken.None, "mod-add", "--file", zip)).Dispose();

    async Task<CliRun> RunAsync(string installation, TimeSpan timeout, CancellationToken cancel, params string[] arguments)
    {
        var program = InstallationLocator.CliPath(installation);
        if (!File.Exists(program)) throw new HellForgeException("HellForge.Cli.exe is missing. Repair or update HellForge.");
        var start = new ProcessStartInfo(program)
        {
            UseShellExecute = false, CreateNoWindow = true, RedirectStandardOutput = true, RedirectStandardError = true,
            WorkingDirectory = Path.GetDirectoryName(program)!
        };
        foreach (var argument in arguments) start.ArgumentList.Add(argument);
        start.ArgumentList.Add("--install");
        start.ArgumentList.Add(Path.TrimEndingDirectorySeparator(installation));

        using var limit = CancellationTokenSource.CreateLinkedTokenSource(cancel);
        limit.CancelAfter(timeout);
        try
        {
            using var process = Process.Start(start) ?? throw new HellForgeException("HellForge.Cli.exe did not start.");
            var output = process.StandardOutput.ReadToEndAsync(CancellationToken.None);
            var error = process.StandardError.ReadToEndAsync(CancellationToken.None);
            try { await process.WaitForExitAsync(limit.Token); }
            catch (OperationCanceledException)
            {
                process.Kill(entireProcessTree: true);
                if (cancel.IsCancellationRequested) throw;
                throw new HellForgeException($"HellForge did not answer \"{arguments[0]}\" in time.");
            }
            var run = new CliRun(process.ExitCode, await output, await error);
            log?.Write($"HellForge {arguments[0]}: exit code {run.ExitCode} {run.Error.Trim()}");
            return run;
        }
        catch (Win32Exception error) { throw new HellForgeException("HellForge.Cli.exe could not start: " + error.Message, error); }
    }
}

public static class CliJson
{
    public static JsonDocument Object(CliRun run)
    {
        if (run.ExitCode != 0)
        {
            var why = run.Error.Trim();
            if (why.StartsWith("HellForge: ", StringComparison.Ordinal)) why = why["HellForge: ".Length..];
            throw new HellForgeException(why.StartsWith("Unknown command", StringComparison.Ordinal) ? "This HellForge is too old for the manager. Update HellForge."
                : why.Length > 0 ? why : $"HellForge failed with exit code {run.ExitCode}.");
        }
        try
        {
            var json = JsonDocument.Parse(run.Output);
            if (json.RootElement.ValueKind == JsonValueKind.Object) return json;
            json.Dispose();
        }
        catch (JsonException) { }
        throw Unreadable();
    }

    public static CliStatus Status(CliRun run) => Read(run, root => new CliStatus(
        root.GetProperty("install").GetString()!, Text(root, "hellforge") ?? "", root.GetProperty("session").GetProperty("running").GetBoolean()));

    public static CliInventory Mods(CliRun run) => Read(run, root => new CliInventory(
        [.. root.GetProperty("mods").EnumerateArray().Select(Mod)], Texts(root, "problems")));

    static CliMod Mod(JsonElement mod) => new(mod.GetProperty("id").GetString()!, Text(mod, "name") ?? mod.GetProperty("id").GetString()!,
        Text(mod, "version") ?? "", mod.GetProperty("enabled").GetBoolean(), Text(mod, "unsupported"), Text(mod, "url"),
        mod.GetProperty("group").GetString()!, Texts(mod, "tags"), Text(mod, "archive"), mod.GetProperty("removable").GetBoolean()) { Icon = Text(mod, "icon"), Folder = Text(mod, "folder") };

    static T Read<T>(CliRun run, Func<JsonElement, T> read)
    {
        using var json = Object(run);
        try { return read(json.RootElement); }
        catch (Exception error) when (error is KeyNotFoundException or InvalidOperationException) { throw Unreadable(error); }
    }

    static HellForgeException Unreadable(Exception? inner = null) => new("HellForge's answer could not be read. Check that HellForge is up to date.", inner);

    static string? Text(JsonElement from, string key) =>
        from.TryGetProperty(key, out var value) && value.ValueKind == JsonValueKind.String ? value.GetString() : null;

    static List<string> Texts(JsonElement from, string key) =>
        [.. from.GetProperty(key).EnumerateArray().Where(t => t.ValueKind == JsonValueKind.String).Select(t => t.GetString()!)];
}
