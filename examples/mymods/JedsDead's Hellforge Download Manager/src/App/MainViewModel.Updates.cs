using HellForgeDownloadManager.Core;

namespace HellForgeDownloadManager.App;

// The flows that link, update and restore mods.
public sealed partial class MainViewModel
{
    public Task ActAsync(ModRow row) => FlowAsync("", () => row.Check?.Status switch
    {
        null when row.Mod.CanWatch => LinkFlowAsync(row, []),
        CheckStatus.UpdateAvailable => row.Mod.CanWatch ? GetByHandAsync(row, row.Check.Target!) : UpdateManyAsync([row]),
        CheckStatus.ReviewFiles => ReviewAsync(row),
        CheckStatus.NeedsLink or CheckStatus.ChooseFile => LinkFlowAsync(row, row.Check.Candidates),
        _ => Task.CompletedTask
    });

    public Task LinkAsync(ModRow row) => FlowAsync("", () => LinkFlowAsync(row, []));

    async Task LinkFlowAsync(ModRow row, IReadOnlyList<NexusMatch> candidates)
    {
        if (!await SignedInAsync()) return;
        var question = new FilePrompt($"Which file is your {row.Name} {row.Installed}".TrimEnd() + "?",
            "Choose the file you installed. Updates are looked for from that file on.", candidates, "Link this file", id => services.Nexus.PageAsync(id));
        if (row.PageToOpen is { } known) question.Url = NexusLinks.Page(known);
        if ((await AskAsync(question))?.File is not { } chosen) return;
        var mapping = ModMapping.Of(row.Id, row.Mod.Identity!, row.Mod.Mod.Version, chosen.ModId, chosen.File);
        state!.Update(s => s.WithMapping(row.Id, mapping));
        Record(row, UpdateChecker.Resolve(await services.Nexus.PageAsync(chosen.ModId), mapping));
    }

    async Task ReviewAsync(ModRow row)
    {
        var check = row.Check!;
        var others = UpdateChecker.Candidates(check.Page!).Where(m => m.File.Downloadable && m.File.FileId != check.Mapping!.FileId);
        var answer = await AskAsync(new FilePrompt($"Files of {row.Name}", check.Detail + $" You have {check.Mapping!.Variant} {check.Mapping.FileVersion}.",
            others, "Use this file", canStay: true));
        if (answer == null) return;
        if (answer.Stay)
        {
            var reviewed = check.Mapping with { ReviewedKey = check.ReviewKey };
            state!.Update(s => s.WithMapping(row.Id, reviewed));
            Record(row, UpdateChecker.Resolve(check.Page!, reviewed));
        }
        else if (row.Mod.CanWatch) await GetByHandAsync(row, answer.File!.File);
        else await ApproveAsync([ApprovalOf(row, answer.File!.File)]);
    }

    // A folder mod's new version: HellForge installs it, and the player says when that is done.
    async Task GetByHandAsync(ModRow row, NexusFile target)
    {
        var page = row.Check!.Page!;
        if (!await AskAsync(new ByHandPrompt(row.Name, page.ModId, target, services.Shell))) return;
        Show(await new InventoryReader(services.Cli).ReadAsync(Installation));
        if (Rows.FirstOrDefault(r => r.Id == row.Id) is not { Mod.CanWatch: true } now)
        {
            Say($"HellForge does not list {row.Name} as before. Check for updates again, or link the new mod.", problem: true);
            return;
        }
        var mapping = ModMapping.Of(now.Id, now.Mod.Identity!, now.Mod.Mod.Version, page.ModId, target);
        state!.Update(s => s.WithMapping(now.Id, mapping));
        Record(now, UpdateChecker.Resolve(page, mapping));
    }

    static Approval ApprovalOf(ModRow row, NexusFile target) =>
        new(row.Id, row.Name, row.Mod.ArchiveSha256!, row.Installed, row.Check!.Mapping!.NexusModId, target);

    Task UpdateManyAsync(IReadOnlyList<ModRow> rows) => ApproveAsync([.. rows.Select(r => ApprovalOf(r, r.Check!.Target!))]);

    async Task ApproveAsync(IReadOnlyList<Approval> approvals)
    {
        if (approvals.Count == 0 || !await SignedInAsync()) return;
        var lines = approvals.Select(a => new ApprovalLine(a.ModName, a.OldVersion, a.Target.Version, a.Target.Name + "  ·  " + a.Target.FileName)).ToList();
        var note = (user!.IsPremium ? "The files are downloaded from Nexus and given to HellForge." : "Nexus opens in your browser for each download.") +
            " The versions you have now are backed up first.";
        if (!await AskAsync(new ApprovalPrompt(approvals.Count == 1 ? $"Update {approvals[0].ModName}?" : $"Update {approvals.Count} mods?", lines, note,
            approvals.Count == 1 ? "Update" : "Update all"))) return;

        var stager = new Stager(services.Nexus, store!, services.Disk);
        List<string> done = [], failed = [];
        foreach (var approval in approvals)
        {
            // an update that did not finish keeps every later one from starting
            if (state!.Current.Pending != null) { failed.Add($"{approval.ModName}: not started."); continue; }
            await UpdateOneAsync(stager, approval, done, failed);
        }
        Say(string.Join("\n", failed.Concat(done)), problem: failed.Count > 0);
    }

    async Task UpdateOneAsync(Stager stager, Approval approval, List<string> done, List<string> failed)
    {
        try
        {
            Activity = $"Getting {approval.ModName}...";
            if (await StageAsync(stager, approval) is not { } zip)
            {
                failed.Add($"{approval.ModName}: skipped, nothing was changed.");
                return;
            }
            Activity = $"Updating {approval.ModName}...";
            var result = await SettleAsync(await ReplacingAsync(replacer!.UpdateAsync(approval, zip)));
            (result.Outcome == Outcome.Completed ? done : failed).Add(result.Message);
        }
        catch (Exception error) when (error is UpdateRefusedException or NexusException or HellForgeException)
        {
            services.Log?.Write($"{approval.ModId}: {error}");
            failed.Add($"{approval.ModName}: {error.Message}");
        }
        catch (OperationCanceledException) { failed.Add($"{approval.ModName}: download cancelled, nothing was changed."); }
    }

    // The approved ZIP, or null when the player leaves the browser step.
    async Task<StagedZip?> StageAsync(Stager stager, Approval approval)
    {
        if (user!.IsPremium)
        {
            var download = new DownloadPrompt(approval);
            Prompt = download;
            try { return await stager.DownloadAsync(approval, download, download.Token); }
            finally { Prompt = null; }
        }
        services.Shell.OpenUrl(NexusLinks.File(approval.NexusModId, approval.Target.FileId));
        string? problem = null;
        while (await AskAsync(new BrowserPrompt(approval, services.Shell, problem)) is { } file)
        {
            // a wrong or unfinished ZIP is a reason to choose again, not the end of the update
            try { return await stager.FromFileAsync(approval, file); }
            catch (UpdateRefusedException error) { problem = error.Message; }
        }
        return null;
    }

    // Shows what a replacement left behind, and asks what to do when the mod is missing or not what was expected.
    async Task<ReplaceResult> SettleAsync(ReplaceResult result)
    {
        while (result.Outcome is Outcome.Missing or Outcome.Unexpected && state!.Current.Pending is { } pending)
        {
            Show(result.Inventory);
            if (!await AskAsync(new RecoveryPrompt(result, pending)))
            {
                Say(result.Message + " Refresh the list to resolve it.", problem: true);
                return result;
            }
            if (result.Outcome == Outcome.Unexpected)
            {
                await replacer!.AcceptInstalledAsync();
                break;
            }
            var restored = await ReplacingAsync(replacer!.RestoreMissingAsync());
            if (restored.Outcome == Outcome.Missing) throw new UpdateRefusedException(restored.Message);
            result = restored;
        }
        if (result.Outcome is Outcome.Completed or Outcome.Unchanged) Say(result.Message, problem: result.Outcome == Outcome.Unchanged);
        if (result.Outcome == Outcome.Completed) Recheck(result.ModId);
        Show(result.Inventory);
        return result;
    }

    // HellForge may be between deleting and copying: the window does not close.
    public bool IsReplacing { get; private set; }

    async Task<ReplaceResult> ReplacingAsync(Task<ReplaceResult> replacement)
    {
        IsReplacing = true;
        try { return await replacement; }
        finally { IsReplacing = false; }
    }

    // The page that was read for the last check also says where the version that is installed now stands.
    void Recheck(string id)
    {
        if (checks.Remove(id, out var check) && check.Page is { } page && state!.Current.Mapping(id) is { } mapping)
            checks[id] = UpdateChecker.Resolve(page, mapping);
    }

    public Task RestoreAsync(ModRow row) => FlowAsync("Restoring...", async () =>
    {
        var backups = state!.Current.Backups.Where(b => b.ModId == row.Id && b.Sha256 != row.Mod.ArchiveSha256);
        if (await AskAsync(new RestorePrompt(row.Name, backups)) is not { } backup) return;
        await SettleAsync(await ReplacingAsync(replacer!.RestoreAsync(backup, row.Mod.ArchiveSha256!)));
    });
}
