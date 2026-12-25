using Avalonia;
using Avalonia.Controls;
using Avalonia.Headless;
using Avalonia.Input;
using Avalonia.VisualTree;
using HellForgeDownloadManager.App;
using HellForgeDownloadManager.Core;

namespace HellForgeDownloadManager.Tests;

// The window's flows with fakes for HellForge, Nexus and Windows.
public static class AppTests
{
    sealed class Scene : IDisposable
    {
        public readonly World World = new();
        public readonly FakeHellForge HellForge = new();
        public readonly FakeNexus Nexus = new();
        public readonly FakeCredentials Credentials = new();
        public readonly FakeShell Shell;
        public readonly MainViewModel Model;
        public readonly string OldA, NewA;

        public Scene()
        {
            Shell = new(World);
            (OldA, NewA) = Mod("a", 5);
            World.Folder.LastInstallation = World.Install;
            Model = new(new(HellForge, Nexus, Credentials, World.Folder, Shell, new FakeDisk(), () => [World.Install]));
        }

        // A mod at 1.0 with 1.1 on its page.
        public (string OldSha, string NewSha) Mod(string id, long page)
        {
            var old = World.Installed(id, "1.0");
            var kept = Path.Combine(World.Root, id + "-1.0.zip");
            var update = Path.Combine(World.Root, id + "-1.1.zip");
            File.Copy(old, kept);
            World.Zip(update, id, "1.1", "readme.txt");
            Nexus.Publish(page, (page * 10, kept, "1.0"), (page * 10 + 1, update, "1.1"));
            return (World.Sha(old), World.Sha(update));
        }

        public string Update(string id) => Path.Combine(World.Root, id + "-1.1.zip");
        public ModRow Row(string id) => Model.Rows.Single(r => r.Id == id);
        public string Sha(string id) => Row(id).Mod.ArchiveSha256!;
        public async Task Checked() { await Model.StartAsync(); await Model.Check.RunAsync(); }
        public void Dispose() { Model.Dispose(); World.Dispose(); }
    }

    static async Task<T> Asks<T>(this Scene scene, Func<T, bool>? which = null) where T : Prompt
    {
        for (var i = 0; i < 500; i++)
        {
            if (scene.Model.Prompt is T asked && (which == null || which(asked))) return asked;
            await Task.Delay(10);
        }
        throw new CheckFailed($"no {typeof(T).Name}; there is {scene.Model.Prompt?.GetType().Name ?? "none"}: {scene.Model.Banner}");
    }

    [Test]
    public static async Task AFreeAccountUpdatesAndRestoresAMod()
    {
        using var scene = new Scene();
        await scene.Checked();
        Check.Equal("1 update available", scene.Model.Summary);
        var flow = scene.Model.ActAsync(scene.Row("a"));
        var approval = await scene.Asks<ApprovalPrompt>();
        Check.That(approval.Lines.Single() is { From: "1.0", To: "1.1" } line && line.File.Contains("Main file"), "file, variant and version");
        Check.Equal(0, scene.Shell.Opened.Count, "nothing opens before approval");
        approval.Approve.Execute(null);
        var browser = await scene.Asks<BrowserPrompt>();
        Check.That(scene.Shell.Opened.Single().EndsWith("/mods/5?tab=files&file_id=51"), scene.Shell.Opened[0]);

        scene.Shell.Zip = scene.World.Download("other", "1.0");
        browser.Choose.Execute(null);
        browser = await scene.Asks<BrowserPrompt>(p => p.Problem.Length > 0);
        Check.Equal(0, browser.Suggestions.Count);
        File.Copy(scene.Update("a"), Path.Combine(scene.World.Downloads, "named by the browser.zip"));
        browser.LookForDownloads();
        browser.Suggestions.Single().Use.Execute(null);
        await flow;
        Check.Equal(scene.NewA, scene.Sha("a"), scene.Model.Banner);
        Check.Equal("Current", scene.Row("a").Status);

        flow = scene.Model.RestoreAsync(scene.Row("a"));
        (await scene.Asks<RestorePrompt>()).Choices.Single().Choose.Execute(null);
        await flow;
        Check.Equal(scene.OldA, scene.Sha("a"), scene.Model.Banner);
        Check.Equal("Update available", scene.Row("a").Status);
    }

    [Test]
    public static async Task TheStoragePageShowsAndDeletesVersions()
    {
        using var scene = new Scene();
        scene.Nexus.Premium = true;
        await scene.Checked();
        var flow = scene.Model.ActAsync(scene.Row("a"));
        (await scene.Asks<ApprovalPrompt>()).Approve.Execute(null);
        await flow;
        await scene.Model.ShowStorage.RunAsync();
        var version = scene.Model.StoragePage!.Mods.Single().Versions.Single();
        Check.Equal("1.0", version.Version);
        flow = version.Delete.RunAsync();
        (await scene.Asks<ApprovalPrompt>()).Dismiss();
        await flow;
        Check.Equal(1, scene.Model.StoragePage!.Mods.Count, "mods after cancelling");
        flow = scene.Model.StoragePage.Mods[0].Versions[0].Delete.RunAsync();
        (await scene.Asks<ApprovalPrompt>()).Approve.Execute(null);
        await flow;
        Check.That(scene.Model.StoragePage!.IsEmpty && !scene.Row("a").CanRestore && scene.Sha("a") == scene.NewA, scene.Model.Banner);
        await scene.Model.ShowMods.RunAsync();
        Check.That(!scene.Model.IsStorageOpen, "back to the mods");
    }

    [Test]
    public static async Task CancellingChangesNothing()
    {
        using var scene = new Scene();
        await scene.Checked();
        var flow = scene.Model.ActAsync(scene.Row("a"));
        (await scene.Asks<ApprovalPrompt>()).Dismiss();
        await flow;
        flow = scene.Model.ActAsync(scene.Row("a"));
        (await scene.Asks<ApprovalPrompt>()).Approve.Execute(null);
        (await scene.Asks<BrowserPrompt>()).Dismiss();
        await flow;
        Check.That(scene.HellForge.Adds == 0 && scene.Sha("a") == scene.OldA, "as before");
    }

    [Test]
    public static async Task APremiumBatchReportsEachMod()
    {
        using var scene = new Scene();
        scene.Mod("b", 6);
        scene.Nexus.Premium = true;
        await scene.Checked();
        scene.Nexus.Files[51] = scene.Nexus.Files[61]; // Nexus sends a wrong file for the first
        var flow = scene.Model.UpdateSelected.RunAsync();
        var approval = await scene.Asks<ApprovalPrompt>();
        Check.Equal(2, approval.Lines.Count);
        approval.Approve.Execute(null);
        await flow;
        Check.Equal("1.0,1.1", string.Join(",", scene.Model.Rows.OrderBy(r => r.Id).Select(r => r.Installed)));
        Check.That(scene.Model.BannerIsProblem && scene.Model.Banner.Contains("a name:") && scene.Model.Banner.Contains("b name was updated"), scene.Model.Banner);
        Check.Equal(0, scene.Shell.Opened.Count, "browser pages");
    }

    [Test]
    public static async Task ALostModIsOfferedBack()
    {
        using var scene = new Scene();
        scene.Nexus.Premium = true;
        await scene.Checked();
        scene.HellForge.Fault = Fault.AfterDelete;
        var flow = scene.Model.ActAsync(scene.Row("a"));
        (await scene.Asks<ApprovalPrompt>()).Approve.Execute(null);
        var recovery = await scene.Asks<RecoveryPrompt>();
        Check.Equal("Restore 1.0", recovery.ActLabel);
        recovery.Dismiss(); // later
        await flow;
        scene.HellForge.Fault = Fault.None;
        flow = scene.Model.Refresh.RunAsync();
        (await scene.Asks<RecoveryPrompt>()).Act.Execute(null);
        await flow;
        Check.Equal(scene.OldA, scene.Sha("a"), scene.Model.Banner);
    }

    [Test]
    public static async Task ASessionDefersTheListAndShowsTheLastOne()
    {
        using var scene = new Scene();
        await scene.Model.StartAsync();
        scene.Model.Dispose();
        scene.HellForge.SessionRunning = true;
        using var again = new MainViewModel(new(scene.HellForge, scene.Nexus, scene.Credentials, scene.World.Folder, scene.Shell, new FakeDisk(), () => []));
        await again.StartAsync();
        Check.That(again.WaitingForSession && again.Rows.Count == 1 && !again.Check.CanExecute(), again.Banner);
        scene.HellForge.SessionRunning = false;
        await again.RetryAsync();
        Check.That(!again.WaitingForSession && again.Check.CanExecute() && again.Banner == "", again.Banner);
    }

    [Test]
    public static async Task ReviewedFilesWaitForTheNextChange()
    {
        using var scene = new Scene();
        scene.Nexus.Pages[5] = scene.Nexus.Pages[5] with { Updates = [] };
        await scene.Checked();
        Check.Equal("Review files", scene.Row("a").Status);
        var flow = scene.Model.ActAsync(scene.Row("a"));
        var files = await scene.Asks<FilePrompt>();
        Check.Equal(51L, files.Choices.Single().Match.File.FileId);
        files.Stay.Execute(null);
        await flow;
        await scene.Model.Check.RunAsync();
        Check.Equal("Current", scene.Row("a").Status);
    }

    [Test]
    public static async Task AnUnknownZipIsLinkedByPageAndFile()
    {
        using var scene = new Scene();
        scene.World.Installed("c", "1.0");
        await scene.Checked();
        Check.Equal("Not linked", scene.Row("c").Status);
        var flow = scene.Model.ActAsync(scene.Row("c"));
        var link = await scene.Asks<FilePrompt>();
        link.Url = "https://example.com/mods/5";
        await link.Load.RunAsync();
        Check.That(link.Problem.Length > 0 && !link.Accept.CanExecute(), "not a Nexus page");
        link.Url = NexusLinks.Page(5);
        await link.Load.RunAsync();
        link.Selected = link.Choices.Single(c => c.Match.File.FileId == 50);
        link.Accept.Execute(null);
        await flow;
        Check.Equal("Update available", scene.Row("c").Status);
    }

    [Test]
    public static async Task ALinkedFolderModTellsOfNewVersionsAndIsInstalledByHand()
    {
        using var scene = new Scene();
        var download = Path.Combine(scene.World.Mods, "Pack 5 1 2026-12-06T09-15Z abc");
        Directory.CreateDirectory(Path.Combine(download, "pack"));
        File.WriteAllText(Path.Combine(download, "pack", "manifest.json"), "one");
        await scene.Checked();
        Check.That(scene.Row("pack") is { Status: "Manual", ActionLabel: "Link page", CanLink: true, CanCheck: false }, scene.Row("pack").Detail);

        var flow = scene.Model.ActAsync(scene.Row("pack"));
        var link = await scene.Asks<FilePrompt>();
        Check.Equal(NexusLinks.Page(5), link.Url, "the page its folder names");
        await link.Load.RunAsync();
        link.Selected = link.Choices.Single(c => c.Match.File.FileId == 50);
        link.Accept.Execute(null);
        await flow;
        Check.That(scene.Row("pack") is { Status: "New version", Installed: "1.0", Available: "1.1", IsUpdate: false }, scene.Row("pack").Status);
        Check.Equal("2 updates available", scene.Model.Summary);
        await scene.Model.Check.RunAsync();
        Check.Equal("New version", scene.Row("pack").Status);

        flow = scene.Model.ActAsync(scene.Row("pack"));
        var get = await scene.Asks<ByHandPrompt>();
        get.OpenPage.Execute(null);
        Check.Equal(NexusLinks.File(5, 51), scene.Shell.Opened.Single());
        File.WriteAllText(Path.Combine(download, "pack", "manifest.json"), "two"); // HellForge's Add mods
        get.Done.Execute(null);
        await flow;
        Check.That(scene.Row("pack") is { Status: "Current", Installed: "1.1" }, scene.Row("pack").Status);
        Check.Equal(0, scene.HellForge.Adds, "the manager installs nothing");

        File.WriteAllText(Path.Combine(download, "pack", "manifest.json"), "three");
        await scene.Model.Check.RunAsync();
        Check.Equal("Choose file", scene.Row("pack").Status, "changed in HellForge without a word");
    }

    [Test]
    public static async Task ACheckOfSomeModsLeavesTheOthersAlone()
    {
        using var scene = new Scene();
        scene.Mod("b", 6);
        scene.Mod("c", 7);
        await scene.Model.StartAsync();
        Check.Equal("Check all", scene.Model.CheckLabel);
        scene.Row("b").IsSelected = true;
        Check.Equal("Check 1 mod", scene.Model.CheckLabel);
        await scene.Model.Check.RunAsync();
        Check.Equal("Not checked,Update available,Not checked", string.Join(",", scene.Model.Rows.Select(r => r.Status)));
        Check.That(scene.Row("b").IsSelected && scene.Model.UpdateLabel == "Update 1 mod", "the selection stays");
        await scene.Row("c").CheckThis.RunAsync();
        Check.Equal("Not checked,Update available,Update available", string.Join(",", scene.Model.Rows.Select(r => r.Status)));

        scene.Nexus.Premium = true;
        var flow = scene.Model.UpdateSelected.RunAsync();
        var approval = await scene.Asks<ApprovalPrompt>();
        Check.Equal("b name", approval.Lines.Single().Name, "only the selected update");
        approval.Dismiss();
        await flow;
        scene.Row("b").IsSelected = false;
        scene.Row("a").IsSelected = true;
        Check.That(!scene.Model.UpdateSelected.CanExecute(), "the selected mod has no known update");
    }

    [Test]
    public static async Task RowsAreSelectedAsInWindows()
    {
        using var scene = new Scene();
        foreach (var id in new[] { "b", "c", "d", "e" }) scene.World.Installed(id, "1.0");
        await OnUiAsync(async () =>
        {
            var window = new MainWindow { DataContext = scene.Model };
            window.Show();
            await Until(() => !scene.Model.IsBusy && scene.Model.Rows.Count == 5);
            window.CaptureRenderedFrame();
            var (none, ctrl, shift) = (RawInputModifiers.None, RawInputModifiers.Control, RawInputModifiers.Shift);
            Point At(string id) => window.GetVisualDescendants().OfType<ListBoxItem>().Single(i => ((ModRow)i.DataContext!).Id == id)
                .TranslatePoint(new Point(300, 25), window)!.Value;
            void Click(Point at, RawInputModifiers keys) { window.MouseDown(at, MouseButton.Left, keys); window.MouseUp(at, MouseButton.Left, keys); }
            void Drag(Point from, Point to, RawInputModifiers keys)
            {
                window.MouseDown(from, MouseButton.Left, keys);
                for (var step = 1; step <= 10; step++) window.MouseMove(from + (to - from) * (step / 10.0), keys | RawInputModifiers.LeftMouseButton);
                window.MouseUp(to, MouseButton.Left, keys);
            }
            void Is(string expected, string what) => Check.Equal(expected, string.Concat(scene.Model.Rows.Where(r => r.IsSelected).Select(r => r.Id)), what);

            Click(At("b"), none);
            Is("b", "click");
            Click(At("d"), ctrl);
            Is("bd", "Ctrl+click adds");
            Click(At("b"), ctrl);
            Is("d", "Ctrl+click removes");
            Click(At("b"), none);
            Click(At("d"), shift);
            Is("bcd", "Shift+click");
            Click(At("a"), shift);
            Is("ab", "Shift+click from the same start");
            Drag(At("b"), At("d"), none);
            Is("bcd", "drag down");
            Draw(window, "selection");
            Drag(At("c"), At("a"), none);
            Is("abc", "drag up");
            Click(At("e"), none);
            Drag(At("a"), At("b"), ctrl);
            Is("abe", "Ctrl+drag keeps the rest");
            var below = At("e") + new Point(0, 100);
            Drag(below, At("d"), none);
            Is("de", "drag from the empty place");
            Click(below, none);
            Is("", "click on the empty place");
            window.KeyPressQwerty(PhysicalKey.A, ctrl);
            Is("abcde", "Ctrl+A");
            await scene.Model.Refresh.RunAsync();
            window.CaptureRenderedFrame();
            Is("abcde", "a refreshed list");
            window.KeyPressQwerty(PhysicalKey.Escape, none);
            Is("", "Esc");
            var box = window.GetVisualDescendants().OfType<CheckBox>().First();
            Click(box.TranslatePoint(new Point(10, box.Bounds.Height / 2), window)!.Value, none);
            Is("a", "the tick box");
            window.Close();
        });
    }

    [Test]
    public static async Task ADragPastTheEdgeScrollsOn()
    {
        using var scene = new Scene();
        for (var n = 10; n < 40; n++) scene.World.Installed("m" + n, "1.0");
        await OnUiAsync(async () =>
        {
            var window = new MainWindow { DataContext = scene.Model, Height = 480 };
            window.Show();
            await Until(() => !scene.Model.IsBusy && scene.Model.Rows.Count == 31);
            window.CaptureRenderedFrame();
            var from = window.GetVisualDescendants().OfType<ListBoxItem>().First().TranslatePoint(new Point(300, 25), window)!.Value;
            window.MouseDown(from, MouseButton.Left);
            window.MouseMove(new Point(300, 300), RawInputModifiers.LeftMouseButton);
            window.MouseMove(new Point(300, 478), RawInputModifiers.LeftMouseButton);
            await Until(() => scene.Model.Rows.All(r => r.IsSelected));
            window.MouseUp(new Point(300, 478), MouseButton.Left);
            window.Close();
        });
    }

    [Test]
    public static async Task ARefusedKeyIsNotKept()
    {
        using var scene = new Scene();
        scene.Credentials.Key = null;
        await scene.Model.StartAsync();
        scene.Nexus.Error = new(NexusFailure.SignInNeeded, "refused");
        var flow = scene.Model.Check.RunAsync();
        var ask = await scene.Asks<KeyPrompt>();
        ask.Key = " wrong ";
        ask.Save.Execute(null);
        ask = await scene.Asks<KeyPrompt>(p => p != ask);
        Check.Equal(null, scene.Credentials.Key);
        scene.Nexus.Error = null;
        ask.Key = " right ";
        ask.Save.Execute(null);
        await flow;
        Check.Equal("right", scene.Credentials.Key);
        Check.Equal("1 update available", scene.Model.Summary);
    }

    public static class Headless
    {
        public static AppBuilder BuildAvaloniaApp() => AppBuilder.Configure<App.App>().UseSkia().WithInterFont()
            .UseHeadless(new() { UseHeadlessDrawing = false });
    }

    // Draws the window and every question, so a broken binding or template fails here. HFDM_TEST_PICTURES keeps the pictures.
    [Test]
    public static async Task TheWindowDraws()
    {
        using var scene = new Scene();
        scene.Mod("b", 6);
        scene.World.Installed("a-mod-with-a-very-long-identifier-and-a-name-to-match-it", "2.0.0-beta.17+build.2026");
        File.WriteAllBytes(Path.Combine(scene.World.Mods, "a.png"), Convert.FromBase64String("iVBORw0KGgoAAAANSUhEUgAAAAgAAAAICAIAAABLbSncAAAAEUlEQVR4nGP4f1wHK2IYWhIA2lh8gfueVGMAAAAASUVORK5CYII="));
        File.WriteAllText(Path.Combine(scene.World.Mods, "b.png"), "not a picture");
        await OnUiAsync(() => DrawAllAsync(scene));
    }

    static async Task OnUiAsync(Func<Task> work)
    {
        using var session = HeadlessUnitTestSession.StartNew(typeof(Headless));
        Exception? failed = null;
        await session.Dispatch(async () =>
        {
            // thrown inside the session, an error would leave it waiting instead of failing the test
            try { await work(); }
            catch (Exception error) { failed = error; }
            return true;
        }, CancellationToken.None);
        if (failed != null) throw new CheckFailed(failed.ToString());
    }

    static async Task DrawAllAsync(Scene scene)
    {
        var window = new MainWindow { DataContext = scene.Model };
        window.Show();
        await Until(() => !scene.Model.IsBusy && scene.Model.Rows.Count == 3);
        await scene.Model.Check.RunAsync();
        await Until(() => scene.Row("a").Icon != null);
        Check.Equal(null, scene.Row("b").Icon, "an icon that is not a picture");
        var outside = Path.Combine(scene.World.Root, "outside.png");
        File.Copy(Path.Combine(scene.World.Mods, "a.png"), outside);
        Check.Equal(null, new ModIcons().Load(outside, scene.World.Install), "a picture outside the mods folder");
        foreach (var (name, width) in new[] { ("list-narrow", window.MinWidth), ("list-full", 1920.0), ("list", 1080.0) })
        {
            window.Width = width;
            var list = window.GetVisualDescendants().OfType<ModListView>().Single();
            await Until(() => Math.Abs(list.Bounds.Width - (width - 200)) < 1);
            var spare = list.Bounds.Width - 294 - scene.Model.Layout.All.Sum(c => c.Width);
            Check.That(spare is >= 0 and < 6, $"the columns fill the window at {width}; {spare} is left");
            Draw(window, name);
            Aligned(window);
        }
        var flow = scene.Model.UpdateSelected.RunAsync();
        var approval = await scene.Asks<ApprovalPrompt>();
        Draw(window, "approval");
        approval.Approve.Execute(null);
        await scene.Asks<BrowserPrompt>();
        Draw(window, "browser");
        scene.Model.Prompt!.Dismiss();
        await scene.Asks<BrowserPrompt>(p => p.Title.Contains("b name"));
        scene.Model.Prompt!.Dismiss();
        await flow;
        flow = scene.Model.LinkAsync(scene.Row("a"));
        await (await scene.Asks<FilePrompt>()).Load.RunAsync();
        Draw(window, "files");
        scene.Model.Prompt!.Dismiss();
        await flow;
        flow = scene.Model.Account.RunAsync();
        (await scene.Asks<ApprovalPrompt>()).Approve.Execute(null);
        await flow;
        flow = scene.Model.Account.RunAsync();
        await scene.Asks<KeyPrompt>();
        Draw(window, "key");
        scene.Model.Prompt!.Dismiss();
        await flow;
        flow = scene.Model.ChangeInstallation.RunAsync();
        await scene.Asks<SetupPrompt>();
        Draw(window, "setup");
        scene.Model.Prompt!.Dismiss();
        await flow;
        scene.Nexus.Premium = true;
        flow = scene.Model.Check.RunAsync();
        var key = await scene.Asks<KeyPrompt>();
        key.Key = "key";
        key.Save.Execute(null);
        await flow;
        flow = scene.Model.UpdateSelected.RunAsync();
        (await scene.Asks<ApprovalPrompt>()).Approve.Execute(null);
        await flow;
        await scene.Model.ShowStorage.RunAsync();
        Draw(window, "storage");
        Press(window, "Mods");
        await Until(() => !scene.Model.IsStorageOpen);
        Press(window, "Storage");
        await Until(() => scene.Model.IsStorageOpen && !scene.Model.IsBusy);
        Press(window, "Change folder");
        var setup = await scene.Asks<SetupPrompt>();
        Check.That(scene.Model.IsStorageOpen, "the page stays until another folder is chosen");
        setup.Dismiss();
        await Until(() => !scene.Model.IsBusy);
        window.Close();
    }

    static void Press(MainWindow window, string item)
    {
        window.CaptureRenderedFrame();
        var button = window.GetVisualDescendants().OfType<Button>().Single(b => b.Classes.Contains("nav") && b.Content as string == item);
        var at = button.TranslatePoint(new Point(20, 10), window)!.Value;
        window.MouseDown(at, MouseButton.Left);
        window.MouseUp(at, MouseButton.Left);
    }

    // Each kind of cell starts at one place in every row, whatever the row holds.
    static void Aligned(MainWindow window)
    {
        window.CaptureRenderedFrame();
        var rows = window.GetVisualDescendants().OfType<StackPanel>().Where(p => p.Classes.Contains("cell"))
            .GroupBy(p => ((ModRow)p.DataContext!).Id)
            .Select(g => string.Join(",", g.Select(p => (int)p.TranslatePoint(default, window)!.Value.X))).ToList();
        foreach (var button in window.GetVisualDescendants().OfType<Button>().Where(b => b.IsEffectivelyVisible))
        {
            var left = button.TranslatePoint(default, window)!.Value.X;
            Check.That(left >= 0 && left + button.Bounds.Width <= window.Bounds.Width, $"\"{button.Content}\" is outside the window at width {window.Bounds.Width}");
        }
        Check.Equal(3, rows.Count, "rows");
        Check.Equal(1, rows.Distinct().Count(), "different cell positions: " + string.Join(" / ", rows));
    }

    [Test]
    public static void ColumnsShareTheWidthByTheirContent()
    {
        double[] minimum = [100, 50, 100];
        Check.Equal("200,100,300", string.Join(",", ColumnLayout.Share([100, 50, 150], minimum, 600)), "room to spare");
        Check.Equal("200,50,200", string.Join(",", ColumnLayout.Share([400, 50, 900], minimum, 450.01)), "the widest give way first");
        Check.Equal("100,50,100", string.Join(",", ColumnLayout.Share([400, 90, 900], minimum, 250.01)), "no less than the minimum");
    }

    // The menu itself, not only its command: a menu that is not open does not hear that a command changed.
    [Test]
    public static async Task TheNexusPageOpensFromTheMenuAlsoBeforeACheck()
    {
        using var scene = new Scene();
        await scene.Checked();
        scene.World.Installed("unlinked", "1.0");
        World.Zip(Path.Combine(scene.World.Mods, "n 1 77 1 2026-12-06T09-15Z abc.zip"), "named", "1");
        scene.Model.Dispose();
        using var again = new MainViewModel(new(scene.HellForge, scene.Nexus, scene.Credentials, scene.World.Folder, scene.Shell, new FakeDisk(), () => []));
        var seen = new List<string>();
        await OnUiAsync(async () =>
        {
            var window = new MainWindow { DataContext = again };
            window.Show();
            await Until(() => !again.IsBusy && again.Rows.Count == 3);
            seen.Add("before " + Menu(window));
            await again.Check.RunAsync();
            seen.Add("after " + Menu(window));
            window.Close();
        });
        Check.Equal("before a:True,named:True,unlinked:False; after a:True,named:True,unlinked:False", string.Join("; ", seen));
        again.Rows.Single(r => r.Id == "a").OpenPage.Execute(null);
        again.Rows.Single(r => r.Id == "named").OpenPage.Execute(null);
        Check.Equal(NexusLinks.Page(5) + " " + NexusLinks.Page(77), string.Join(" ", scene.Shell.Opened));
    }

    // Opens each row's menu; whether "Open Nexus page" can be selected in it.
    static string Menu(MainWindow window)
    {
        window.CaptureRenderedFrame();
        var found = new List<string>();
        foreach (var button in window.GetVisualDescendants().OfType<Button>().Where(b => b.Flyout is MenuFlyout && b.IsEffectivelyVisible).ToList())
        {
            var menu = (MenuFlyout)button.Flyout!;
            menu.ShowAt(button);
            window.CaptureRenderedFrame();
            var item = menu.Items.OfType<MenuItem>().Single(i => i.Header is "Open Nexus page");
            found.Add($"{((ModRow)button.DataContext!).Id}:{item.IsEffectivelyEnabled}");
            menu.Hide();
        }
        return string.Join(",", found.Order());
    }

    static async Task Until(Func<bool> done)
    {
        for (var i = 0; i < 500 && !done(); i++) await Task.Delay(10);
        Check.That(done(), "the window is ready");
    }

    static void Draw(MainWindow window, string name)
    {
        var frame = window.CaptureRenderedFrame();
        Check.That(frame != null, "a picture of " + name);
        if (Environment.GetEnvironmentVariable("HFDM_TEST_PICTURES") is { Length: > 0 } folder) frame!.Save(Path.Combine(folder, name + ".png"));
    }
}
