namespace HellForgeDownloadManager.Core;

// The state in memory, never ahead of what is on the disk.
public sealed class StateSession(IStateStore store)
{
    readonly Lock gate = new();
    public IStateStore Store => store;
    public InstallState Current { get; private set; } = store.Load();

    public void Update(Func<InstallState, InstallState> change)
    {
        lock (gate)
        {
            var next = change(Current);
            store.Save(next);
            Current = next;
        }
    }
}
