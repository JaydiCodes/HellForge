using System.Collections.ObjectModel;
using HellForgeDownloadManager.Adapters;
using HellForgeDownloadManager.Core;

namespace HellForgeDownloadManager.App;

// The window's state and the flows behind its buttons. One flow runs at a time (IsBusy); what it asks is a Prompt.
public sealed partial class MainViewModel : Observable, IDisposable
{
    readonly AppServices services;
    readonly ModIcons icons = new();
    JsonStateStore? store;
    StateSession? state;
    Replacer? replacer;
    Inventory? inventory;
    Dictionary<string, CheckResult> checks = [];
    Prompt? prompt;
    NexusUser? user;
    string banner = "", activity = "", installation = "";
    bool busy, bannerIsProblem;

    public MainViewModel(AppServices services)
    {
        this.services = services;
        Refresh = new(() => FlowAsync("Reading your mods...", RefreshAsync), () => !IsBusy && state != null);
        Check = new(() => FlowAsync("Checking Nexus...", () => CheckAsync(Chosen.Select(r => r.Id).ToHashSet())), () => CanCheckNow);
        UpdateSelected = new(() => FlowAsync("Updating...", () => UpdateManyAsync([.. Chosen.Where(r => r.IsUpdate)])),
            () => !IsBusy && !WaitingForSession && Chosen.Any(r => r.IsUpdate));
        ChangeInstallation = new(() => FlowAsync("", async () => { await ChooseInstallationAsync(); }), () => !IsBusy);
        Account = new(() => FlowAsync("", AccountAsync), () => !IsBusy);
        ShowStorage = new(() => FlowAsync("Measuring storage...", MeasureStorageAsync), () => !IsBusy && state != null);
        ShowMods = new(() => StoragePage = null, () => !IsBusy);
    }

    public ColumnLayout Layout { get; } = new();
    public ObservableCollection<ModRow> Rows { get; } = [];
    public ObservableCollection<string> Problems { get; } = [];
    public Command Refresh { get; }
    public Command Check { get; }
    public Command UpdateSelected { get; }
    public Command ChangeInstallation { get; }
    public Command Account { get; }

    public Prompt? Prompt { get => prompt; private set { if (Set(ref prompt, value)) Raise(nameof(HasPrompt)); } }
    public bool HasPrompt => Prompt != null;
    public string Banner { get => banner; private set { if (Set(ref banner, value)) Raise(nameof(HasBanner)); } }
    public bool HasBanner => Banner.Length > 0;
    public bool BannerIsProblem { get => bannerIsProblem; private set => Set(ref bannerIsProblem, value); }
    public string Activity { get => activity; private set => Set(ref activity, value); }
    public string Installation { get => installation; private set => Set(ref installation, value); }
    public bool HasProblems => Problems.Count > 0;
    // A session keeps the list from being read; the window tries again until it has ended.
    public bool WaitingForSession { get; private set; }
    public string AccountDetail => user != null ? user.Name + (user.IsPremium ? " (Premium)" : "") : services.Credentials.Read() != null ? "Key saved" : "Not connected";

    public bool IsBusy
    {
        get => busy;
        private set { if (Set(ref busy, value)) RefreshCommands(); }
    }

    public string Summary
    {
        get
        {
            if (inventory == null) return "";
            var updates = Rows.Count(r => r.HasNews);
            if (updates > 0) return updates == 1 ? "1 update available" : $"{updates} updates available";
            return Rows.Any(r => r.CanCheck && r.Check == null) || checks.Count == 0 ? $"{Rows.Count} mods installed" : "No updates found";
        }
    }

    // What the buttons act on: the selected rows, or all of them when none is.
    IReadOnlyList<ModRow> Chosen => Rows.Any(r => r.IsSelected) ? [.. Rows.Where(r => r.IsSelected)] : Rows;
    public bool CanCheckNow => !IsBusy && inventory != null && !WaitingForSession;
    public string CheckLabel => Rows.Count(r => r.IsSelected) is > 0 and var n ? "Check " + Mods(n) : "Check all";
    public string UpdateLabel => Rows.Any(r => r.IsSelected) ? "Update " + Mods(Chosen.Count(r => r.IsUpdate)) : "Update all";
    static string Mods(int count) => count == 1 ? "1 mod" : $"{count} mods";

    public void SelectionChanged()
    {
        UpdateSelected.Refresh();
        Raise(nameof(CheckLabel));
        Raise(nameof(UpdateLabel));
    }

    void RefreshCommands()
    {
        foreach (var command in new[] { Refresh, Check, UpdateSelected, ChangeInstallation, Account, ShowStorage, ShowMods }) command.Refresh();
        foreach (var row in Rows) row.RefreshCommands();
        SelectionChanged();
        StoragePage?.RefreshCommands();
    }

    void Say(string text, bool problem = false) => (BannerIsProblem, Banner) = (problem, text);

    async Task FlowAsync(string what, Func<Task> flow)
    {
        if (IsBusy) return;
        IsBusy = true;
        Activity = what;
        Say("");
        try { await flow(); }
        catch (OperationCanceledException) { Say("Cancelled. Nothing was changed."); }
        catch (SessionRunningException error) { Defer(error); }
        catch (Exception error)
        {
            services.Log?.Write(error.ToString());
            Say(error.Message, problem: true);
        }
        finally
        {
            Prompt = null;
            Activity = "";
            IsBusy = false;
            Raise(nameof(Summary));
        }
    }

    async Task<T?> AskAsync<T>(Prompt<T> question)
    {
        Prompt = question;
        try { return await question.Answer; }
        finally { Prompt = null; }
    }

    // ---- the installation and its list

    public Task StartAsync() => FlowAsync("Opening HellForge...", async () =>
    {
        var last = services.Folder.LastInstallation;
        if (last != null && InstallationLocator.Problem(last) == null) await OpenAsync(last);
        else await ChooseInstallationAsync();
    });

    async Task ChooseInstallationAsync()
    {
        while (await AskAsync(new SetupPrompt(services.FindInstallations(), services.Shell)) is { } folder)
        {
            try
            {
                await OpenAsync(folder);
                return;
            }
            catch (Exception error) when (error is HellForgeException or StateException) { Say(error.Message, problem: true); }
        }
    }

    async Task OpenAsync(string folder)
    {
        var root = await InstallationLocator.ValidateAsync(folder, services.Cli);
        if (state != null && root.Equals(state.Current.Installation, StringComparison.OrdinalIgnoreCase)) return;
        var opened = services.Folder.Open(root);
        StateSession session;
        try { session = new(opened); }
        catch { opened.Dispose(); throw; }
        store?.Dispose();
        (store, state, replacer) = (opened, session, new(services.Cli, session, services.Disk));
        services.Folder.LastInstallation = root;
        Installation = root;
        checks = [];
        StoragePage = null; // it shows the other installation
        Say("");
        Show(session.Current.LastInventory);
        await RefreshAsync();
    }

    async Task RefreshAsync()
    {
        if (await replacer!.ResumeAsync() is { } resumed) await SettleAsync(resumed);
        Show(await new InventoryReader(services.Cli).ReadAsync(Installation));
    }

    // Called on a timer while WaitingForSession.
    public Task RetryAsync() => WaitingForSession && !IsBusy ? FlowAsync("Reading your mods...", RefreshAsync) : Task.CompletedTask;

    void Defer(SessionRunningException error)
    {
        WaitingForSession = true;
        Say(error.Message);
    }

    void Show(Inventory? read)
    {
        if (read != null && read != state!.Current.LastInventory)
        {
            WaitingForSession = false;
            state.Update(s => s with { LastInventory = read });
        }
        inventory = read;
        var selected = Rows.Where(r => r.IsSelected).Select(r => r.Id).ToHashSet();
        Rows.Clear();
        Problems.Clear();
        foreach (var mod in read?.Mods ?? [])
        {
            // a check is about the bytes that were installed then
            var check = checks.GetValueOrDefault(mod.Id);
            if (check?.Mapping is { } mapping && mapping.ArchiveSha256 != mod.Identity) checks.Remove(mod.Id);
            var backups = state!.Current.Backups.Count(b => b.ModId == mod.Id && b.Sha256 != mod.ArchiveSha256);
            Rows.Add(new(this, mod, checks.GetValueOrDefault(mod.Id), backups, state.Current.Mapping(mod.Id)) { IsSelected = selected.Contains(mod.Id) });
        }
        foreach (var problem in read?.Problems ?? []) Problems.Add(problem);
        Layout.Invalidate();
        _ = ShowIconsAsync([.. Rows], Installation);
        Raise(nameof(HasProblems));
        Raise(nameof(Summary));
        RefreshCommands();
    }

    // After the list: many or large pictures do not hold it up.
    async Task ShowIconsAsync(IReadOnlyList<ModRow> rows, string from)
    {
        foreach (var row in rows)
            if (row.Mod.Mod.Icon is { } file) row.Icon = await Task.Run(() => icons.Load(file, from));
    }

    // ---- Nexus

    async Task<bool> SignedInAsync()
    {
        if (user != null) return true;
        if (services.Credentials.Read() == null) return await AskForKeyAsync();
        await ValidateAsync();
        return true;
    }

    async Task ValidateAsync()
    {
        user = await services.Nexus.ValidateAsync();
        Raise(nameof(AccountDetail));
    }

    async Task<bool> AskForKeyAsync()
    {
        while (await AskAsync(new KeyPrompt(services.Shell)) is { } key)
        {
            services.Credentials.Save(key);
            try
            {
                await ValidateAsync();
                Say("");
                return true;
            }
            catch (NexusException error)
            {
                // a key Nexus refused is not kept; one it could not check is
                if (error.Failure != NexusFailure.SignInNeeded) throw;
                services.Credentials.Delete();
                Say(error.Message, problem: true);
            }
        }
        return false;
    }

    async Task AccountAsync()
    {
        if (services.Credentials.Read() == null)
        {
            await AskForKeyAsync();
            return;
        }
        var question = new ApprovalPrompt("Disconnect from Nexus Mods?", [], "This removes your API key from Windows Credential Manager. Your mods and links stay.", "Disconnect");
        if (!await AskAsync(question)) return;
        services.Credentials.Delete();
        user = null;
        Raise(nameof(AccountDetail));
    }

    public Task CheckRowAsync(ModRow row) => FlowAsync("Checking Nexus...", () => CheckAsync(new HashSet<string> { row.Id }));

    // Checks these mods; what is known about the others stays.
    async Task CheckAsync(IReadOnlySet<string> ids)
    {
        if (!Rows.Any(r => ids.Contains(r.Id) && r.CanCheck))
        {
            Say("These mods can't be checked. Link a mod's Nexus page first, where its row offers that.", problem: true);
            return;
        }
        if (!await SignedInAsync()) return;
        Show(await new InventoryReader(services.Cli).ReadAsync(Installation));
        var progress = new Progress<string>(name => { if (IsBusy) Activity = "Checking " + name + "..."; });
        var results = await new UpdateChecker(services.Nexus, state!).CheckAsync(inventory!.Mods.Where(m => ids.Contains(m.Id)), progress);
        foreach (var id in ids) checks.Remove(id);
        foreach (var result in results) checks[result.ModId] = result;
        foreach (var row in Rows.Where(r => ids.Contains(r.Id))) row.Check = checks.GetValueOrDefault(row.Id);
        if (results.FirstOrDefault(r => r.Status == CheckStatus.Unavailable) is { } failed) Say("Some mods could not be checked. " + failed.Detail, problem: true);
    }

    void Record(ModRow row, CheckResult check)
    {
        checks[row.Id] = check;
        row.Check = check;
        Raise(nameof(Summary));
    }

    public void OpenPage(ModRow row)
    {
        if (row.PageToOpen is { } id) services.Shell.OpenUrl(NexusLinks.Page(id));
    }

    public void Dispose() => store?.Dispose();
}
