using System.Diagnostics;
using Avalonia.Controls;
using Avalonia.Controls.Templates;
using Avalonia.Markup.Xaml;
using Avalonia.Platform.Storage;
using Avalonia.Threading;
using HellForgeDownloadManager.Adapters;

namespace HellForgeDownloadManager.App;

public sealed partial class MainWindow : Window
{
    readonly DispatcherTimer timer = new() { Interval = TimeSpan.FromSeconds(3) };

    public MainWindow()
    {
        InitializeComponent();
        PromptHost.DataTemplates.AddRange(new PromptTemplates());
        timer.Tick += async (_, _) => await TickAsync();
    }

    MainViewModel? Model => DataContext as MainViewModel;

    protected override async void OnOpened(EventArgs e)
    {
        base.OnOpened(e);
        timer.Start();
        if (Model is { } model) await model.StartAsync();
    }

    protected override void OnClosing(WindowClosingEventArgs e)
    {
        // a replacement in progress is not left halfway; a question or a download can be dropped
        if (Model is { IsReplacing: true }) e.Cancel = true;
        base.OnClosing(e);
        if (!e.Cancel) timer.Stop();
    }

    async Task TickAsync()
    {
        if (Model?.Prompt is BrowserPrompt browser) browser.LookForDownloads();
        else if (Model is { } model) await model.RetryAsync();
    }
}

public sealed partial class PromptTemplates : DataTemplates
{
    public PromptTemplates() => AvaloniaXamlLoader.Load(this);
}

public sealed class WindowShell(Window window) : IShell
{
    public string DownloadsFolder { get; } = InstallationLocator.DownloadsFolder();

    public void OpenUrl(string url) => Process.Start(new ProcessStartInfo(url) { UseShellExecute = true })?.Dispose();

    public void OpenFolder(string folder) => Process.Start(new ProcessStartInfo(folder) { UseShellExecute = true })?.Dispose();

    public async Task<string?> PickFolderAsync(string title) =>
        (await window.StorageProvider.OpenFolderPickerAsync(new() { Title = title })).FirstOrDefault()?.TryGetLocalPath();

    public async Task<string?> PickZipAsync(string title, string startFolder) =>
        (await window.StorageProvider.OpenFilePickerAsync(new()
        {
            Title = title,
            SuggestedStartLocation = await window.StorageProvider.TryGetFolderFromPathAsync(startFolder),
            FileTypeFilter = [new FilePickerFileType("ZIP files") { Patterns = ["*.zip"] }]
        })).FirstOrDefault()?.TryGetLocalPath();
}
