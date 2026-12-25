namespace HellForgeDownloadManager.App;

// One column of the mod list. Every row and the header use its Width, so they line up whatever a row holds.
public sealed class Column : Observable
{
    double width;
    public Column(string title, double minimum) => (Title, Minimum, width) = (title, minimum, minimum);
    public string Title { get; }
    // What stays readable when the window is too narrow for the content.
    public double Minimum { get; }
    public double Width { get => width; set => Set(ref width, value); }
}

// Shares the list's width between the columns by what they hold.
public sealed class ColumnLayout
{
    public Column Mod { get; } = new("Mod", 140);
    public Column Installed { get; } = new("Installed", 75);
    public Column Available { get; } = new("Available", 75);
    public Column Status { get; } = new("Status", 125);
    public Column Details { get; } = new("Details", 140);
    public IReadOnlyList<Column> All { get; }

    public ColumnLayout() => All = [Mod, Installed, Available, Status, Details];

    // The rows or their texts changed: the view measures them again.
    public event Action? ContentChanged;
    public void Invalidate() => ContentChanged?.Invoke();

    public void Fit(IReadOnlyList<double> content, double available)
    {
        var widths = Share(content, [.. All.Select(c => c.Minimum)], available);
        for (var i = 0; i < All.Count; i++) All[i].Width = widths[i];
    }

    // With room to spare every column grows in proportion. Without it the widest ones give way first, down to their minimum.
    public static double[] Share(IReadOnlyList<double> content, IReadOnlyList<double> minimum, double available)
    {
        var total = content.Sum();
        if (total <= available) return [.. content.Select(c => Math.Floor(c * available / total))];
        double[] At(double limit) => [.. content.Select((c, i) => Math.Max(Math.Min(c, limit), Math.Min(c, minimum[i])))];
        double low = 0, high = content.Max();
        for (var step = 0; step < 40; step++)
        {
            var middle = (low + high) / 2;
            if (At(middle).Sum() <= available) low = middle; else high = middle;
        }
        return [.. At(low).Select(Math.Floor)];
    }
}
