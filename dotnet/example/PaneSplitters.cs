using Microsoft.UI.Input;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Input;
using Microsoft.UI.Xaml.Media;
using Windows.Foundation;

namespace Musikcube.WinUI;

public sealed class SplitterGrip : Grid
{
    public SplitterGrip()
    {
        Loaded += (_, _) => ProtectedCursor = InputSystemCursor.Create(
            Tag is "Sidebar" ? InputSystemCursorShape.SizeWestEast : InputSystemCursorShape.SizeNorthSouth);
    }
}

public sealed partial class MainWindow
{
    private const double MinimumSidebarWidth = 144;
    private const double MinimumCategoryHeight = 72;

    private double? sidebarWidth, categoryHeight;
    private Grid? draggingSplitter;
    private uint splitterPointer;
    private Point splitterOrigin;
    private double splitterSize;

    private static double SidebarLimit(double width) =>
        Math.Max(MinimumSidebarWidth, Math.Min(420, width - 360));

    private static double CategoryLimit(double height) =>
        Math.Max(MinimumCategoryHeight, height - 290);

    private void SplitterPressed(object sender, PointerRoutedEventArgs args)
    {
        var splitter = (Grid)sender;
        var point = args.GetCurrentPoint(Shell);
        if (draggingSplitter is not null || !point.Properties.IsLeftButtonPressed ||
            !splitter.CapturePointer(args.Pointer))
        {
            return;
        }

        draggingSplitter = splitter;
        splitterPointer = args.Pointer.PointerId;
        splitterOrigin = point.Position;
        splitterSize = splitter.Tag is "Sidebar" ? NavigationColumn.ActualWidth : Categories.ActualHeight;
        args.Handled = true;
    }

    private void SplitterMoved(object sender, PointerRoutedEventArgs args)
    {
        if (!ReferenceEquals(sender, draggingSplitter) || args.Pointer.PointerId != splitterPointer)
        {
            return;
        }

        var point = args.GetCurrentPoint(Shell).Position;
        if (draggingSplitter!.Tag is "Sidebar")
        {
            sidebarWidth = Math.Clamp(splitterSize + point.X - splitterOrigin.X,
                MinimumSidebarWidth, SidebarLimit(Shell.ActualWidth));
            NavigationColumn.Width = new GridLength(sidebarWidth.Value);
        }
        else
        {
            categoryHeight = Math.Clamp(splitterSize + point.Y - splitterOrigin.Y,
                MinimumCategoryHeight, CategoryLimit(Shell.ActualHeight));
            Categories.Height = categoryHeight.Value;
        }
        args.Handled = true;
    }

    private void SplitterReleased(object sender, PointerRoutedEventArgs args)
    {
        if (ReferenceEquals(sender, draggingSplitter) && args.Pointer.PointerId == splitterPointer)
        {
            draggingSplitter!.ReleasePointerCapture(args.Pointer);
            args.Handled = true;
        }
    }

    private void SplitterCaptureLost(object sender, PointerRoutedEventArgs args)
    {
        if (ReferenceEquals(sender, draggingSplitter) && args.Pointer.PointerId == splitterPointer)
        {
            draggingSplitter = null;
            SplitterExited(sender, args);
        }
    }

    private void SplitterEntered(object sender, PointerRoutedEventArgs args) =>
        ((Grid)sender).Background = (Brush)Shell.Resources["Line"];

    private void SplitterExited(object sender, PointerRoutedEventArgs args)
    {
        if (!ReferenceEquals(sender, draggingSplitter))
        {
            ((Grid)sender).Background = new SolidColorBrush(Microsoft.UI.ColorHelper.FromArgb(1, 40, 40, 40));
        }
    }
}
