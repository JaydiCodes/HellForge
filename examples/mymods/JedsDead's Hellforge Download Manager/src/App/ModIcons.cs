using System.Collections.Concurrent;
using Avalonia.Media.Imaging;

namespace HellForgeDownloadManager.App;

// The icons HellForge unpacked with the mods, read once for each version of a file.
public sealed class ModIcons
{
    const long MaxBytes = 16 << 20;
    // twice the size it is shown at, for screens with a higher scale
    const int Pixels = 64;
    readonly ConcurrentDictionary<(string File, DateTime Written), Bitmap?> read = new();

    // Null without a usable icon: a mod's picture is never worth an error.
    public Bitmap? Load(string? file, string installation)
    {
        if (file == null) return null;
        try
        {
            var info = new FileInfo(Path.GetFullPath(file));
            var mods = Path.GetFullPath(Path.Combine(installation, "mods")) + Path.DirectorySeparatorChar;
            if (!info.FullName.StartsWith(mods, StringComparison.OrdinalIgnoreCase) || !info.Exists || info.Length > MaxBytes) return null;
            return read.GetOrAdd((info.FullName, info.LastWriteTimeUtc), _ =>
            {
                // from memory: an open file would keep HellForge from replacing the mod
                using var bytes = new MemoryStream(File.ReadAllBytes(info.FullName));
                return Bitmap.DecodeToWidth(bytes, Pixels);
            });
        }
        catch (Exception) { return null; }
    }
}
