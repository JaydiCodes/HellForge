namespace HellForgeDownloadManager.Core;

public enum UpdateStatus { Current, UpdateAvailable, ReviewFiles }

// ReviewKey: names the page state a review is about, so a player who stays on their version is not asked again until it changes.
public sealed record UpdateResult(UpdateStatus Status, NexusFile? Target, string Detail, string? ReviewKey = null);

// Finds the update of one chosen file. Only the author's own replacement links lead to an update; anything else that
// changed is for the player to look at, so an optional file never replaces a main one.
public static class UpdateResolver
{
    public static UpdateResult Resolve(NexusPage page, ModMapping mapping)
    {
        var (end, problem) = Follow(page, mapping.FileId);
        if (problem != null) return Review(page, mapping, problem);
        var file = page.File(end);
        if (end != mapping.FileId)
            return file is { Active: true } ? new(UpdateStatus.UpdateAvailable, file, $"{file.Name} {file.Version}")
                : Review(page, mapping, "The author's replacement for this file is no longer offered.");
        if (file == null || !file.Active) return Review(page, mapping, "The author retired this file without naming a replacement.");
        if (Newer(page, file).Any()) return Review(page, mapping, "The page has a newer file that is not linked to yours.");
        if (page.Version.Length > 0 && page.Version != file.Version)
            return Review(page, mapping, $"The page says version {page.Version}; your file says {file.Version}.");
        return new(UpdateStatus.Current, null, "Up to date");
    }

    static (long End, string? Problem) Follow(NexusPage page, long start)
    {
        var seen = new HashSet<long> { start };
        for (var at = start; ;)
        {
            var next = page.Updates.Where(u => u.OldFileId == at).Select(u => u.NewFileId).Distinct().ToList();
            if (next.Count == 0) return (at, null);
            if (next.Count > 1) return (at, "Several files replace yours. Choose the one you use.");
            at = next[0];
            if (!seen.Add(at)) return (at, "The page's file history goes in a circle.");
        }
    }

    static IEnumerable<NexusFile> Newer(NexusPage page, NexusFile file) =>
        page.Files.Where(f => f.Active && f.Category == file.Category && f.FileId != file.FileId && f.UploadedUtc > file.UploadedUtc);

    static UpdateResult Review(NexusPage page, ModMapping mapping, string why)
    {
        var active = page.Files.Where(f => f.Active).Select(f => f.FileId).Order();
        var key = $"{mapping.FileId}|{page.Version}|{string.Join(",", active)}";
        return key == mapping.ReviewedKey ? new(UpdateStatus.Current, null, "You chose to stay on this version", key)
            : new(UpdateStatus.ReviewFiles, null, why, key);
    }
}
