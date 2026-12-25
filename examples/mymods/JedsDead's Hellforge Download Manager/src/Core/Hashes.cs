using System.Security.Cryptography;

namespace HellForgeDownloadManager.Core;

// Md5 is what Nexus looks files up by; Sha256 is what the manager itself trusts.
public sealed record FileHashes(string Sha256, string Md5, long Bytes);

public static class Hashes
{
    public static async Task<FileHashes> OfFileAsync(string file, CancellationToken cancel = default)
    {
        await using var source = OpenRead(file);
        return await CopyAsync(source, Stream.Null, null, cancel);
    }

    // Copies to a new file and flushes it to the disk; returns the hashes of the bytes that were read.
    public static async Task<FileHashes> CopyFileAsync(string from, string to, CancellationToken cancel = default)
    {
        await using var source = OpenRead(from);
        await using var target = new FileStream(to, FileMode.CreateNew, FileAccess.Write, FileShare.None, 1 << 17, useAsync: true);
        var hashes = await CopyAsync(source, target, null, cancel);
        target.Flush(flushToDisk: true);
        return hashes;
    }

    public static async Task<FileHashes> CopyAsync(Stream source, Stream target, IProgress<long>? progress, CancellationToken cancel)
    {
        using var sha = IncrementalHash.CreateHash(HashAlgorithmName.SHA256);
        using var md5 = IncrementalHash.CreateHash(HashAlgorithmName.MD5);
        var buffer = new byte[1 << 17];
        long total = 0;
        int read;
        while ((read = await source.ReadAsync(buffer, cancel).ConfigureAwait(false)) > 0)
        {
            sha.AppendData(buffer, 0, read);
            md5.AppendData(buffer, 0, read);
            await target.WriteAsync(buffer.AsMemory(0, read), cancel).ConfigureAwait(false);
            total += read;
            progress?.Report(total);
        }
        return new(Convert.ToHexStringLower(sha.GetHashAndReset()), Convert.ToHexStringLower(md5.GetHashAndReset()), total);
    }

    // Refuses a file another program is still writing, such as a browser's download.
    static FileStream OpenRead(string file) => new(file, FileMode.Open, FileAccess.Read, FileShare.Read, 1 << 17, useAsync: true);
}
