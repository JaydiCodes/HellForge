using System.IO.Compression;
using System.Text.Json;

namespace HellForgeDownloadManager.Core;

public sealed record ModZip(string Id, string Name, string Version);

public sealed class ModZipException(string message) : Exception(message);

// Reads which mod a ZIP holds without unpacking it. Stricter than HellForge, which also opens a ZIP inside a ZIP: what
// this refuses goes through HellForge's Add mods, where the player sees what is added.
public static class ModArchive
{
    const int MaxEntries = 50_000;
    const int MaxManifestBytes = 1 << 20;
    // Nexus downloads usually wrap the mod in a folder; HellForge looks this many levels down.
    const int MaxDepth = 4;
    const string UseHellForge = " Add it with HellForge's Add mods instead.";
    static readonly string[] Manifests = ["hellforge-mod.json", "bts-mod.json"];
    static readonly string[] Archives = [".zip", ".rar", ".7z"];

    public static ModZip Read(string file)
    {
        try
        {
            using var zip = ZipFile.OpenRead(file);
            return Parse(ManifestOf(zip));
        }
        catch (InvalidDataException) { throw new ModZipException("This is not a complete ZIP. Download it again."); }
        catch (JsonException) { throw new ModZipException("The ZIP's hellforge-mod.json is not valid JSON."); }
    }

    static ZipArchiveEntry ManifestOf(ZipArchive zip)
    {
        if (zip.Entries.Count > MaxEntries) throw new ModZipException("The ZIP has too many files." + UseHellForge);
        var found = new List<ZipArchiveEntry>();
        foreach (var entry in zip.Entries)
        {
            var parts = Parts(entry.FullName);
            if (parts.Length == 0) continue;
            if (Archives.Contains(Path.GetExtension(parts[^1]).ToLowerInvariant()))
                throw new ModZipException("The ZIP holds another archive." + UseHellForge);
            if (!Manifests.Contains(parts[^1], StringComparer.OrdinalIgnoreCase)) continue;
            if (parts.Length - 1 > MaxDepth) throw new ModZipException("The mod is too many folders down in the ZIP." + UseHellForge);
            found.Add(entry);
        }
        return found.Count switch
        {
            1 => found[0],
            0 => throw new ModZipException("The ZIP has no hellforge-mod.json, so it is not a HellForge gameplay mod."),
            _ => throw new ModZipException("The ZIP holds more than one hellforge-mod.json." + UseHellForge)
        };
    }

    static string[] Parts(string name)
    {
        var path = name.Replace('\\', '/');
        var parts = path.Split('/', StringSplitOptions.RemoveEmptyEntries).Where(p => p != ".").ToArray();
        if (path.StartsWith('/') || parts.Any(p => p == ".." || p.Contains(':')))
            throw new ModZipException("The ZIP has a file path that leaves its folder. Do not install it.");
        return parts;
    }

    static ModZip Parse(ZipArchiveEntry entry)
    {
        // read up to the limit: the size an entry declares can be wrong
        using var stream = entry.Open();
        var bytes = new byte[MaxManifestBytes + 1];
        var length = stream.ReadAtLeast(bytes, bytes.Length, throwOnEndOfStream: false);
        if (length > MaxManifestBytes) throw new ModZipException("The ZIP's hellforge-mod.json is too large.");
        var json = bytes.AsMemory(0, length);
        if (json.Span.StartsWith((ReadOnlySpan<byte>)[0xEF, 0xBB, 0xBF])) json = json[3..];
        using var document = JsonDocument.Parse(json);
        var id = Text(document.RootElement, "id") ?? throw new ModZipException("The ZIP's hellforge-mod.json has no id.");
        return new(id, Text(document.RootElement, "name") ?? id, Text(document.RootElement, "version") ?? "");
    }

    static string? Text(JsonElement root, string key) =>
        root.ValueKind == JsonValueKind.Object && root.TryGetProperty(key, out var value) && value.ValueKind == JsonValueKind.String &&
        value.GetString() is { Length: > 0 } text ? text : null;
}
