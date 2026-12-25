using Avalonia.Controls;
using Avalonia.Media;
using Avalonia.Media.TextFormatting;
using Avalonia.Threading;

namespace HellForgeDownloadManager.App;

public sealed partial class ModListView : UserControl
{
    // what a row holds beside its columns: tick box 32, icon 44, action 110, More 72, the card's padding and border 26, room for the scroll bar 10
    const double Fixed = 32 + 44 + 110 + 72 + 26 + 10;
    const double CellGap = 14;
    double[]? content;
    ColumnLayout? layout;
    bool waiting;

    public ModListView()
    {
        InitializeComponent();
        SelectByDragging();
        SizeChanged += (_, _) => Fit();
        DataContextChanged += (_, _) =>
        {
            if (layout != null) layout.ContentChanged -= Remeasure;
            layout = (DataContext as MainViewModel)?.Layout;
            if (layout != null) layout.ContentChanged += Remeasure;
            Remeasure();
        };
    }

    // Once for all the rows a flow changes together.
    void Remeasure()
    {
        content = null;
        if (waiting) return;
        waiting = true;
        Dispatcher.UIThread.Post(() => { waiting = false; Fit(); });
    }

    void Fit()
    {
        if (DataContext is not MainViewModel model || Bounds.Width <= Fixed) return;
        content ??= Measure(model);
        model.Layout.Fit(content, Bounds.Width - Fixed);
    }

    double[] Measure(MainViewModel model)
    {
        var (rows, layout) = (model.Rows, model.Layout);
        return
        [
            Widest(layout.Mod, rows.SelectMany(r => new[] { TextWidth(r.Name, 14, FontWeight.SemiBold), TextWidth(r.Subtitle, 12) })),
            Widest(layout.Installed, rows.Select(r => TextWidth(r.Installed, 14))),
            Widest(layout.Available, rows.Select(r => TextWidth(r.Available, 14))),
            Widest(layout.Status, rows.Select(r => TextWidth(r.Status, 14))),
            Widest(layout.Details, rows.Select(r => TextWidth(r.Detail, 12)))
        ];
    }

    double Widest(Column column, IEnumerable<double> texts) => Math.Ceiling(texts.Append(TextWidth(column.Title, 12)).Max()) + CellGap;

    double TextWidth(string text, double size, FontWeight weight = FontWeight.Normal)
    {
        using var line = new TextLayout(text, new Typeface(FontFamily, weight: weight), size, null);
        return line.Width;
    }
}
