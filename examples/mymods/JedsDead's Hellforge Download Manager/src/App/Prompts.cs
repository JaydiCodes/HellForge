using System.Collections.ObjectModel;
using HellForgeDownloadManager.Core;

namespace HellForgeDownloadManager.App;

static class Sizes
{
    public static string Text(long bytes) => bytes < 1 << 20 ? $"{(bytes + 1023) / 1024} KB" : bytes < 1L << 30 ? $"{bytes / 1048576.0:0.0} MB" : $"{bytes / 1073741824.0:0.0} GB";
}

// A question shown over the list. The flow that asked awaits its answer; closing it answers with the default.
public abstract class Prompt(string title) : Observable
{
    public string Title => title;
    public abstract void Dismiss();
}

public abstract class Prompt<T> : Prompt
{
    readonly TaskCompletionSource<T?> answer = new();
    protected Prompt(string title) : base(title) => Cancel = new(Dismiss);
    public Task<T?> Answer => answer.Task;
    public Command Cancel { get; }
    public void Close(T? value) => answer.TrySetResult(value);
    public override void Dismiss() => Close(default);
}

public sealed class SetupPrompt : Prompt<string>
{
    public IReadOnlyList<SetupChoice> Found { get; }
    public string Note { get; }
    public Command Browse { get; }

    public SetupPrompt(IReadOnlyList<string> found, IShell shell) : base("Choose your HellForge installation")
    {
        Found = [.. found.Select(path => new SetupChoice(path, new(() => Close(path))))];
        Note = found.Count > 0 ? "HellForge was found here:" : "HellForge was not found in the usual places. Choose the folder that holds HellForge.exe.";
        Browse = new(async () => { if (await shell.PickFolderAsync("Choose the HellForge folder") is { } folder) Close(folder); });
    }
}

public sealed record SetupChoice(string Path, Command Choose);

public sealed record ApprovalLine(string Name, string From, string To, string File);

public sealed class ApprovalPrompt : Prompt<bool>
{
    public IReadOnlyList<ApprovalLine> Lines { get; }
    public string Note { get; }
    public string ApproveLabel { get; }
    public Command Approve { get; }

    public ApprovalPrompt(string title, IReadOnlyList<ApprovalLine> lines, string note, string approve) : base(title)
    {
        (Lines, Note, ApproveLabel) = (lines, note, approve);
        Approve = new(() => Close(true));
    }
}

public sealed record FileChoice(NexusMatch Match)
{
    public string Name => $"{Match.File.Name}  ·  {Match.File.Version}";
    public string Detail => $"{Match.File.Category}, uploaded {Match.File.UploadedUtc.ToLocalTime():d}" +
        (Match.File.Bytes is { } bytes ? ", " + Sizes.Text(bytes) : "") + $"  ·  {Match.ModName}";
}

// Stay: keep the installed file until the page changes again.
public sealed record FileAnswer(NexusMatch? File, bool Stay = false);

// Picks one file of a Nexus page: which one is installed, or which one to change to. With CanLink the page can be changed.
public sealed class FilePrompt : Prompt<FileAnswer>
{
    FileChoice? selected;
    string url = "", problem = "";
    bool loading;

    public string Note { get; }
    public bool CanLink { get; }
    public bool CanStay { get; }
    public string AcceptLabel { get; }
    public ObservableCollection<FileChoice> Choices { get; } = [];
    public Command Load { get; }
    public Command Accept { get; }
    public Command Stay { get; }

    public FilePrompt(string title, string note, IEnumerable<NexusMatch> choices, string accept,
        Func<long, Task<NexusPage>>? load = null, bool canStay = false) : base(title)
    {
        (Note, AcceptLabel, CanLink, CanStay) = (note, accept, load != null, canStay);
        foreach (var choice in choices) Choices.Add(new(choice));
        Load = new(() => LoadAsync(load!), () => !loading);
        Accept = new(() => Close(new(Selected!.Match)), () => Selected != null);
        Stay = new(() => Close(new(null, Stay: true)));
    }

    public FileChoice? Selected { get => selected; set { if (Set(ref selected, value)) Accept.Refresh(); } }
    public string Url { get => url; set => Set(ref url, value); }
    public string Problem { get => problem; private set => Set(ref problem, value); }

    async Task LoadAsync(Func<long, Task<NexusPage>> load)
    {
        if (NexusLinks.ModIdOf(Url) is not { } modId)
        {
            Problem = "Paste the address of a Helldivers 2 mod page, such as " + NexusLinks.Page(12345) + ".";
            return;
        }
        loading = true;
        Load.Refresh();
        try
        {
            var page = await load(modId);
            Selected = null;
            Choices.Clear();
            foreach (var match in UpdateChecker.Candidates(page)) Choices.Add(new(match));
            Problem = Choices.Count == 0 ? "That page has no files." : "";
        }
        catch (NexusException error) { Problem = error.Message; }
        finally
        {
            loading = false;
            Load.Refresh();
        }
    }
}

public sealed record Suggestion(string Name, Command Use);

// The browser step of an account without direct downloads.
public sealed class BrowserPrompt : Prompt<string>
{
    readonly IShell shell;
    readonly NexusFile target;
    IReadOnlyList<Suggestion> suggestions = [];

    public string Note { get; }
    public Command OpenPage { get; }
    public Command Choose { get; }

    public BrowserPrompt(Approval approval, IShell shell, string? problem) : base($"Download {approval.ModName} {approval.Target.Version}")
    {
        (this.shell, target, Problem) = (shell, approval.Target, problem ?? "");
        Note = $"Download \"{target.Name}\" {target.Version} on the Nexus page, then choose the ZIP here. Your download stays where it is.";
        OpenPage = new(() => shell.OpenUrl(NexusLinks.File(approval.NexusModId, target.FileId)));
        Choose = new(async () => { if (await shell.PickZipAsync("Choose the downloaded ZIP", shell.DownloadsFolder) is { } file) Close(file); });
        LookForDownloads();
    }

    public string Problem { get; }
    public IReadOnlyList<Suggestion> Suggestions { get => suggestions; private set => Set(ref suggestions, value); }

    // The window calls this every few seconds, only while this question is open.
    public void LookForDownloads()
    {
        var found = Stager.Suggest(shell.DownloadsFolder, target);
        if (found.Select(f => Path.GetFileName(f)).SequenceEqual(Suggestions.Select(s => s.Name))) return;
        Suggestions = [.. found.Select(file => new Suggestion(Path.GetFileName(file), new(() => Close(file))))];
    }
}

public sealed class ByHandPrompt : Prompt<bool>
{
    public string Note { get; }
    public Command OpenPage { get; }
    public Command Done { get; }

    public ByHandPrompt(string name, long modId, NexusFile target, IShell shell) : base($"Get {name} {target.Version}")
    {
        Note = $"1. Download \"{target.Name}\" {target.Version} from its Nexus page.\n2. In HellForge, open Mods, select Add mods and choose the download.\n" +
            "3. Come back and select I've installed it.\n\nHellForge keeps this mod as a folder, so there is no backup of your version here.";
        OpenPage = new(() => shell.OpenUrl(NexusLinks.File(modId, target.FileId)));
        Done = new(() => Close(true));
    }
}

public sealed class DownloadPrompt : Prompt<bool>, IProgress<long>
{
    readonly CancellationTokenSource cancel = new();
    readonly SynchronizationContext? context = SynchronizationContext.Current;
    readonly long? total;
    long shown;
    double percent;
    string text = "Starting...";

    public DownloadPrompt(Approval approval) : base($"Downloading {approval.ModName} {approval.Target.Version}") => total = approval.Target.Bytes;

    public CancellationToken Token => cancel.Token;
    public bool Unknown => total is null or 0;
    public double Percent { get => percent; private set => Set(ref percent, value); }
    public string Text { get => text; private set => Set(ref text, value); }
    public override void Dismiss() => cancel.Cancel();

    public void Report(long bytes)
    {
        // a few updates a megabyte are plenty for a progress bar
        if (bytes - shown < 1 << 18 && bytes != total) return;
        shown = bytes;
        if (context == null) Show(bytes); else context.Post(_ => Show(bytes), null);
    }

    void Show(long bytes)
    {
        Text = Sizes.Text(bytes) + (Unknown ? "" : " of " + Sizes.Text(total!.Value));
        if (!Unknown) Percent = Math.Min(100, 100.0 * bytes / total!.Value);
    }
}

public sealed class KeyPrompt : Prompt<string>
{
    const string KeysPage = "https://www.nexusmods.com/settings/api-keys";
    string key = "";

    public Command OpenPage { get; }
    public Command Save { get; }

    public KeyPrompt(IShell shell) : base("Connect to Nexus Mods")
    {
        OpenPage = new(() => shell.OpenUrl(KeysPage));
        Save = new(() => Close(Key.Trim()), () => !string.IsNullOrWhiteSpace(Key));
    }

    public string Key { get => key; set { if (Set(ref key, value)) Save.Refresh(); } }
}

public sealed class RecoveryPrompt : Prompt<bool>
{
    public string Note { get; }
    public string ActLabel { get; }
    public Command Act { get; }

    public RecoveryPrompt(ReplaceResult result, PendingOperation pending) : base("An update did not finish")
    {
        Note = result.Message + "\n\nBackup: " + pending.BackupFile;
        ActLabel = result.Outcome == Outcome.Missing ? $"Restore {pending.OldVersion}" : "Keep what is installed";
        Act = new(() => Close(true));
    }
}

public sealed class RestorePrompt : Prompt<Backup>
{
    public IReadOnlyList<RestoreChoice> Choices { get; }

    public RestorePrompt(string name, IEnumerable<Backup> backups) : base($"Restore an earlier {name}") =>
        Choices = [.. backups.OrderByDescending(b => b.SavedUtc)
            .Select(b => new RestoreChoice($"Version {b.Version}", $"Replaced {b.SavedUtc.ToLocalTime():g}", new(() => Close(b))))];
}

public sealed record RestoreChoice(string Name, string Detail, Command Choose);
