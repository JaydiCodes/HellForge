using System.Text.RegularExpressions;

namespace HellForgeDownloadManager.Adapters;

// A small text log for problem reports. Every line is redacted before it is written.
public sealed partial class AppLog(string file)
{
    const long MaxBytes = 1 << 20;
    readonly Lock gate = new();

    public void Write(string text)
    {
        var line = $"{DateTime.UtcNow:yyyy-MM-dd HH:mm:ss}Z {Redact(text).ReplaceLineEndings(" ")}{Environment.NewLine}";
        lock (gate)
        {
            try
            {
                Directory.CreateDirectory(Path.GetDirectoryName(file)!);
                if (File.Exists(file) && new FileInfo(file).Length > MaxBytes) File.Move(file, file + ".old", overwrite: true);
                File.AppendAllText(file, line);
            }
            catch (Exception error) when (error is IOException or UnauthorizedAccessException) { }
        }
    }

    // Download links are signed in their query, and a key can be part of a pasted text.
    public static string Redact(string text) => Key().Replace(Query().Replace(text, "$1?[redacted]"), "$1[redacted]");

    [GeneratedRegex(@"(https?://[^\s?""']+)\?[^\s""']+", RegexOptions.IgnoreCase)]
    private static partial Regex Query();

    [GeneratedRegex(@"\b(api[-_ ]?key\W{1,4})[^\s""',;]+", RegexOptions.IgnoreCase)]
    private static partial Regex Key();
}
