using System.ComponentModel;
using System.Runtime.CompilerServices;
using System.Windows.Input;

namespace HellForgeDownloadManager.App;

public abstract class Observable : INotifyPropertyChanged
{
    public event PropertyChangedEventHandler? PropertyChanged;

    protected void Raise(string name) => PropertyChanged?.Invoke(this, new(name));

    protected bool Set<T>(ref T field, T value, [CallerMemberName] string name = "")
    {
        if (EqualityComparer<T>.Default.Equals(field, value)) return false;
        field = value;
        Raise(name);
        return true;
    }
}

public sealed class Command(Func<Task> run, Func<bool>? can = null) : ICommand
{
    public Command(Action run, Func<bool>? can = null) : this(() => { run(); return Task.CompletedTask; }, can) { }

    public event EventHandler? CanExecuteChanged;
    public bool CanExecute(object? parameter = null) => can?.Invoke() ?? true;
    public async void Execute(object? parameter) => await RunAsync();
    public Task RunAsync() => CanExecute() ? run() : Task.CompletedTask;
    public void Refresh() => CanExecuteChanged?.Invoke(this, EventArgs.Empty);
}
