using System.ComponentModel;
using System.Runtime.InteropServices;
using System.Runtime.Versioning;
using System.Text;
using HellForgeDownloadManager.Core;

namespace HellForgeDownloadManager.Adapters;

// The Nexus API key as a generic credential in Windows Credential Manager, on this PC only.
[SupportedOSPlatform("windows")]
public sealed partial class WindowsCredentialStore(string target = "JedsDead.HellForgeDownloadManager/nexus-api-key") : ICredentialStore
{
    const uint Generic = 1, LocalMachine = 2;
    const int NotFound = 1168;

    [StructLayout(LayoutKind.Sequential)]
    struct Credential
    {
        public uint Flags, Type;
        public nint TargetName, Comment;
        public long LastWritten;
        public uint BlobSize;
        public nint Blob;
        public uint Persist, AttributeCount;
        public nint Attributes, TargetAlias, UserName;
    }

    public string? Read()
    {
        if (!CredRead(target, Generic, 0, out var found))
            return Marshal.GetLastPInvokeError() == NotFound ? null : throw new Win32Exception();
        try
        {
            var credential = Marshal.PtrToStructure<Credential>(found);
            return credential.BlobSize == 0 ? null : Marshal.PtrToStringUni(credential.Blob, (int)credential.BlobSize / 2);
        }
        finally { CredFree(found); }
    }

    public void Save(string key)
    {
        var bytes = Encoding.Unicode.GetBytes(key);
        var blob = Marshal.AllocHGlobal(bytes.Length);
        var name = Marshal.StringToHGlobalUni(target);
        var user = Marshal.StringToHGlobalUni("Nexus Mods");
        try
        {
            Marshal.Copy(bytes, 0, blob, bytes.Length);
            var credential = new Credential
            {
                Type = Generic, TargetName = name, UserName = user, Blob = blob, BlobSize = (uint)bytes.Length, Persist = LocalMachine
            };
            if (!CredWrite(credential, 0)) throw new Win32Exception();
        }
        finally
        {
            Marshal.Copy(new byte[bytes.Length], 0, blob, bytes.Length);
            Marshal.FreeHGlobal(blob);
            Marshal.FreeHGlobal(name);
            Marshal.FreeHGlobal(user);
        }
    }

    public void Delete()
    {
        if (!CredDelete(target, Generic, 0) && Marshal.GetLastPInvokeError() != NotFound) throw new Win32Exception();
    }

    [LibraryImport("advapi32.dll", EntryPoint = "CredReadW", SetLastError = true, StringMarshalling = StringMarshalling.Utf16)]
    [return: MarshalAs(UnmanagedType.Bool)]
    private static partial bool CredRead(string target, uint type, uint flags, out nint credential);

    [LibraryImport("advapi32.dll", EntryPoint = "CredWriteW", SetLastError = true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    private static partial bool CredWrite(in Credential credential, uint flags);

    [LibraryImport("advapi32.dll", EntryPoint = "CredDeleteW", SetLastError = true, StringMarshalling = StringMarshalling.Utf16)]
    [return: MarshalAs(UnmanagedType.Bool)]
    private static partial bool CredDelete(string target, uint type, uint flags);

    [LibraryImport("advapi32.dll")]
    private static partial void CredFree(nint credential);
}
