namespace HellForgeDownloadManager.Core;

public enum CheckStatus { NeedsLink, ChooseFile, Current, UpdateAvailable, ReviewFiles, Unavailable }

// Candidates: the files the installed ZIP may be, for the player to choose from (ChooseFile).
public sealed record CheckResult(string ModId, CheckStatus Status, string Detail)
{
    public ModMapping? Mapping { get; init; }
    public NexusPage? Page { get; init; }
    public NexusFile? Target { get; init; }
    public string? ReviewKey { get; init; }
    public IReadOnlyList<NexusMatch> Candidates { get; init; } = [];
}

public sealed class UpdateChecker(INexusClient nexus, StateSession state)
{
    // One check of the list: the mods that can be replaced, and the folder mods the player linked. Each Nexus page is read once, and a lost sign-in or a spent rate limit ends the requests.
    public async Task<IReadOnlyList<CheckResult>> CheckAsync(IEnumerable<InstalledMod> mods, IProgress<string>? progress = null,
        CancellationToken cancel = default)
    {
        var pages = new Dictionary<long, NexusPage>();
        var results = new List<CheckResult>();
        NexusException? stopped = null;
        foreach (var mod in mods.Where(m => m.CanReplace || m.CanWatch && state.Current.Mapping(m.Id) != null))
        {
            cancel.ThrowIfCancellationRequested();
            if (stopped != null)
            {
                results.Add(new(mod.Id, CheckStatus.Unavailable, stopped.Message));
                continue;
            }
            progress?.Report(mod.Mod.Name);
            try { results.Add(await CheckOneAsync(mod, pages, cancel)); }
            catch (NexusException error)
            {
                if (error.StopsCheck) stopped = error;
                results.Add(new(mod.Id, CheckStatus.Unavailable, error.Message));
            }
            catch (Exception error) when (error is IOException or UnauthorizedAccessException)
            {
                results.Add(new(mod.Id, CheckStatus.Unavailable, "Its ZIP cannot be read: " + error.Message));
            }
        }
        return results;
    }

    async Task<CheckResult> CheckOneAsync(InstalledMod mod, Dictionary<long, NexusPage> pages, CancellationToken cancel)
    {
        var saved = state.Current.Mapping(mod.Id);
        if (saved?.ArchiveSha256 != mod.Identity)
        {
            var (found, question) = mod.CanWatch ? await IdentifyFolderAsync(mod, saved!, pages, cancel)
                : await IdentifyAsync(mod, saved, pages, cancel);
            if (question != null) return question;
            saved = found!;
            state.Update(s => s.WithMapping(mod.Id, found));
        }
        return Resolve(await PageAsync(saved!.NexusModId, pages, cancel), saved);
    }

    public static CheckResult Resolve(NexusPage page, ModMapping mapping)
    {
        var update = UpdateResolver.Resolve(page, mapping);
        var status = update.Status switch
        {
            UpdateStatus.Current => CheckStatus.Current,
            UpdateStatus.UpdateAvailable => CheckStatus.UpdateAvailable,
            _ => CheckStatus.ReviewFiles
        };
        return new(mapping.ModId, status, update.Detail) { Mapping = mapping, Page = page, Target = update.Target, ReviewKey = update.ReviewKey };
    }

    // A linked folder mod that was changed in HellForge. There are no bytes to look up, so only one file with exactly its
    // version answers for it. Nothing is installed on that answer: it decides which news the player gets.
    async Task<(ModMapping? Found, CheckResult? Question)> IdentifyFolderAsync(InstalledMod mod, ModMapping saved,
        Dictionary<long, NexusPage> pages, CancellationToken cancel)
    {
        var page = await PageAsync(saved.NexusModId, pages, cancel);
        var version = mod.Mod.Version.TrimStart('v', 'V');
        if (version.Length > 0 && page.Files.Where(f => f.Version.TrimStart('v', 'V') == version).ToList() is [var only])
            return (ModMapping.Of(mod.Id, mod.Identity!, mod.Mod.Version, page.ModId, only), null);
        return (null, new(mod.Id, CheckStatus.ChooseFile, "This mod changed. Choose the file you installed.") { Page = page, Candidates = Candidates(page) });
    }

    // The Nexus file with the installed ZIP's exact bytes, or the question the player has to answer.
    async Task<(ModMapping? Found, CheckResult? Question)> IdentifyAsync(InstalledMod mod, ModMapping? saved,
        Dictionary<long, NexusPage> pages, CancellationToken cancel)
    {
        var hashes = await Hashes.OfFileAsync(mod.Mod.Archive!, cancel);
        if (hashes.Sha256 != mod.ArchiveSha256)
            return (null, new(mod.Id, CheckStatus.Unavailable, "Its ZIP changed while it was checked. Refresh the list."));
        var matches = await nexus.FindByMd5Async(hashes.Md5, cancel);
        var known = saved?.NexusModId ?? NexusLinks.ModIdOf(mod.Mod.Url);
        var likely = known == null ? matches : [.. matches.Where(m => m.ModId == known)];
        if (likely is [var only]) return (ModMapping.Of(mod.Id, mod.ArchiveSha256!, mod.Mod.Version, only.ModId, only.File), null);
        if (matches.Count > 0)
            return (null, new(mod.Id, CheckStatus.ChooseFile, "Choose which Nexus file this is.") { Candidates = likely.Count > 0 ? likely : matches });
        if ((known ?? NexusLinks.ModIdFromFileName(mod.Mod.Archive)) is not { } modId)
            return (null, new(mod.Id, CheckStatus.NeedsLink, "Nexus does not know this ZIP. Link its page."));
        NexusPage page;
        try { page = await PageAsync(modId, pages, cancel); }
        catch (NexusException error) when (error.Failure == NexusFailure.NotFound)
        {
            return (null, new(mod.Id, CheckStatus.NeedsLink, "Its Nexus page was not found. Link the right page."));
        }
        return (null, new(mod.Id, CheckStatus.ChooseFile, "Nexus does not know these exact bytes. Choose the file you installed.")
        {
            Page = page, Candidates = Candidates(page)
        });
    }

    public static IReadOnlyList<NexusMatch> Candidates(NexusPage page) =>
        [.. page.Files.OrderByDescending(f => f.UploadedUtc).Select(f => new NexusMatch(page.ModId, page.Name, f))];

    async Task<NexusPage> PageAsync(long modId, Dictionary<long, NexusPage> pages, CancellationToken cancel)
    {
        if (!pages.TryGetValue(modId, out var page)) pages[modId] = page = await nexus.PageAsync(modId, cancel);
        return page;
    }
}
