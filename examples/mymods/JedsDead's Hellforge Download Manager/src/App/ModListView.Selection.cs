using Avalonia;
using Avalonia.Controls;
using Avalonia.Input;
using Avalonia.Interactivity;
using Avalonia.Threading;
using Avalonia.VisualTree;

namespace HellForgeDownloadManager.App;

// Selecting rows by dragging, and with Ctrl+A and Esc anywhere in the window. Clicks, Ctrl, Shift and the arrow keys are the ListBox's own.
public sealed partial class ModListView
{
    const double DragDistance = 4;
    const double ScrollStep = 12;
    readonly DispatcherTimer scrolling = new() { Interval = TimeSpan.FromMilliseconds(30) };
    HashSet<ModRow> kept = [];
    TopLevel? window;
    IPointer? pointer;
    // where the button went down, measured in the list, so it moves along when the list scrolls
    double start;
    double pressedAt;
    Point last;
    bool dragging, onEmptyPlace;

    IEnumerable<ModRow> Rows => (DataContext as MainViewModel)?.Rows ?? [];

    void SelectByDragging()
    {
        Scroller.AddHandler(PointerPressedEvent, Pressed, RoutingStrategies.Tunnel);
        Scroller.AddHandler(PointerMovedEvent, Moved, RoutingStrategies.Bubble, handledEventsToo: true);
        Scroller.AddHandler(PointerReleasedEvent, (_, _) => Finish(released: true), RoutingStrategies.Bubble, handledEventsToo: true);
        Scroller.PointerCaptureLost += (_, _) => Finish(released: false);
        scrolling.Tick += (_, _) => ScrollAndSelect();
    }

    protected override void OnAttachedToVisualTree(VisualTreeAttachmentEventArgs e)
    {
        base.OnAttachedToVisualTree(e);
        window = TopLevel.GetTopLevel(this);
        if (window != null) window.KeyDown += Pressed;
    }

    protected override void OnDetachedFromVisualTree(VisualTreeAttachmentEventArgs e)
    {
        if (window != null) window.KeyDown -= Pressed;
        Finish(released: false);
        base.OnDetachedFromVisualTree(e);
    }

    void Pressed(object? sender, KeyEventArgs e)
    {
        // a question over the list has its own text boxes and keys
        if (e.Handled || !IsEffectivelyVisible || !IsEffectivelyEnabled) return;
        if (e.Key == Key.Escape) SelectOnly(_ => false);
        else if (e is { Key: Key.A, KeyModifiers: KeyModifiers.Control }) SelectOnly(_ => true);
        else return;
        e.Handled = true;
    }

    // Before the ListBox sees it: what was selected until now is what Ctrl keeps.
    void Pressed(object? sender, PointerPressedEventArgs e)
    {
        var source = e.Source as Visual;
        if (!e.GetCurrentPoint(Scroller).Properties.IsLeftButtonPressed || e.KeyModifiers.HasFlag(KeyModifiers.Shift) || IsControl(source)) return;
        var ctrl = e.KeyModifiers.HasFlag(KeyModifiers.Control);
        kept = ctrl ? [.. Rows.Where(r => r.IsSelected)] : [];
        onEmptyPlace = !ctrl && source?.FindAncestorOfType<ListBoxItem>(includeSelf: true) == null;
        pointer = e.Pointer;
        start = e.GetPosition(List).Y;
        last = e.GetPosition(Scroller);
        pressedAt = last.Y;
    }

    static bool IsControl(Visual? source) => source != null &&
        source.GetSelfAndVisualAncestors().TakeWhile(v => v is not ListBoxItem).Any(v => v is Button or Avalonia.Controls.Primitives.ScrollBar);

    void Moved(object? sender, PointerEventArgs e)
    {
        if (pointer != e.Pointer) return;
        last = e.GetPosition(Scroller);
        if (!dragging)
        {
            if (Math.Abs(last.Y - pressedAt) < DragDistance) return;
            dragging = true;
            e.Pointer.Capture(Scroller);
            scrolling.Start();
        }
        SelectDragged();
    }

    void SelectDragged()
    {
        if (Scroller.TranslatePoint(last, List) is not { } now) return;
        var (top, bottom) = (Math.Min(start, now.Y), Math.Max(start, now.Y));
        var inside = List.GetRealizedContainers().Where(c => c.Bounds.Bottom > top && c.Bounds.Top < bottom).Select(c => c.DataContext).ToHashSet();
        SelectOnly(row => inside.Contains(row) || kept.Contains(row));
    }

    void SelectOnly(Func<ModRow, bool> wanted)
    {
        foreach (var row in Rows.ToList()) row.IsSelected = wanted(row);
    }

    // Held above or below the list, the drag goes on through the rows that were out of sight.
    void ScrollAndSelect()
    {
        var step = last.Y < 0 ? -ScrollStep : last.Y > Scroller.Bounds.Height ? ScrollStep : 0;
        if (step == 0) return;
        var end = Math.Max(0, Scroller.Extent.Height - Scroller.Viewport.Height);
        Scroller.Offset = Scroller.Offset.WithY(Math.Clamp(Scroller.Offset.Y + step, 0, end));
        SelectDragged();
    }

    void Finish(bool released)
    {
        if (pointer == null) return;
        if (released && !dragging && onEmptyPlace) SelectOnly(_ => false);
        var held = dragging ? pointer : null;
        pointer = null;
        dragging = false;
        scrolling.Stop();
        held?.Capture(null);
    }
}
