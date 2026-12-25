using Avalonia;
using Avalonia.Controls.ApplicationLifetimes;
using Avalonia.Markup.Xaml;
using HellForgeDownloadManager.Adapters;
using HellForgeDownloadManager.Core;

namespace HellForgeDownloadManager.App;

static class Program
{
    [STAThread]
    public static int Main(string[] args)
    {
        if (!OperatingSystem.IsWindows()) return 1;
        return BuildAvaloniaApp().StartWithClassicDesktopLifetime(args);
    }

    public static AppBuilder BuildAvaloniaApp() => AppBuilder.Configure<App>().UsePlatformDetect().WithInterFont();
}

public sealed class App : Application
{
    public override void Initialize() => AvaloniaXamlLoader.Load(this);

    public override void OnFrameworkInitializationCompleted()
    {
        if (ApplicationLifetime is IClassicDesktopStyleApplicationLifetime desktop && OperatingSystem.IsWindows())
        {
            var folder = new ManagerFolder(ManagerFolder.Default);
            var log = new AppLog(Path.Combine(folder.Root, "manager.log"));
            var credentials = new WindowsCredentialStore();
            var version = typeof(App).Assembly.GetName().Version!.ToString(3);
            var nexus = new NexusClient(credentials, version, log);
            var window = new MainWindow();
            var model = new MainViewModel(new(new HellForgeCli(log), nexus, credentials, folder, new WindowShell(window), new DiskSpace(),
                InstallationLocator.Find, log));
            window.DataContext = model;
            desktop.MainWindow = window;
            desktop.Exit += (_, _) => { model.Dispose(); nexus.Dispose(); };
        }
        base.OnFrameworkInitializationCompleted();
    }
}
