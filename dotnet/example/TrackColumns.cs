using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media;
using Musikcore;
using Windows.ApplicationModel.DataTransfer;

namespace Musikcube.WinUI;

public sealed partial class MainWindow
{
    private readonly List<string> columnOrder = ["Title", "Artist", "Album", "Time"];
    private string? draggedColumn;
    private string sortedColumn = "Album";
    private TrackSort sortOrder;
    private bool descending;

    private TrackList MakeBrowseResult(Core runtime, long[] ids)
    {
        if (descending)
        {
            Array.Reverse(ids);
        }
        return runtime.MakeResult(ids);
    }

    private async void SortColumn(object sender, RoutedEventArgs args)
    {
        if (page != Page.Library || core is null || sender is not Button { Tag: string label })
        {
            return;
        }
        descending = sortedColumn == label && !descending;
        sortedColumn = label;
        sortOrder = label switch
        {
            "Title" => TrackSort.Title,
            "Artist" => TrackSort.Artist,
            "Time" => TrackSort.Duration,
            _ => TrackSort.Album
        };
        UpdateColumnHeaders();
        await Run(RefreshTracks);
    }

    private void UpdateColumnHeaders()
    {
        ApplyTrackColumnOrder(HeaderCells);
        foreach (var header in HeaderCells.Children.OfType<Button>())
        {
            var label = (string)header.Tag;
            header.Content = page == Page.Library && label == sortedColumn
                ? label + (descending ? " ↓" : " ↑") : label;
        }
    }

    private void ApplyTrackColumnOrder(Grid cells)
    {
        cells.ColumnDefinitions[5].Width = page == Page.Queue
            ? new GridLength(1, GridUnitType.Star) : new GridLength(0);
        foreach (var child in cells.Children.OfType<FrameworkElement>())
        {
            if (child.Tag is string label && columnOrder.IndexOf(label) is var index && index >= 0)
            {
                Grid.SetColumn(child, index + 1);
            }
        }
        for (int i = 0; i < columnOrder.Count; i++)
        {
            cells.ColumnDefinitions[i + 1].Width = columnOrder[i] switch
            {
                "Title" => new GridLength(2, GridUnitType.Star),
                "Time" => new GridLength(64),
                _ => new GridLength(1.2, GridUnitType.Star)
            };
        }
    }

    private void TrackCellsLoaded(object sender, RoutedEventArgs args)
    {
        ApplyTrackColumnOrder((Grid)sender);
        RowSurfaceLoaded(sender, args);
    }

    private void ColumnDragStarting(UIElement sender, DragStartingEventArgs args)
    {
        draggedColumn = (sender as FrameworkElement)?.Tag as string;
        if (draggedColumn is null)
        {
            args.Cancel = true;
            return;
        }
        args.Data.SetText(draggedColumn);
        args.Data.RequestedOperation = DataPackageOperation.Move;
        args.AllowedOperations = DataPackageOperation.Move;
        args.DragUI.SetContentFromDataPackage();
    }

    private void ColumnDragCompleted(UIElement sender, DropCompletedEventArgs args) => draggedColumn = null;

    private void ColumnDragOver(object sender, DragEventArgs args)
    {
        if (draggedColumn is not null && sender is Button { Tag: string target } && draggedColumn != target)
        {
            args.AcceptedOperation = DataPackageOperation.Move;
            args.Handled = true;
        }
    }

    private void ColumnDrop(object sender, DragEventArgs args)
    {
        if (draggedColumn is not { } column || sender is not Button { Tag: string target } || column == target)
        {
            return;
        }
        draggedColumn = null;
        args.AcceptedOperation = DataPackageOperation.Move;
        args.Handled = true;
        var position = columnOrder.IndexOf(target);
        columnOrder.Remove(column);
        columnOrder.Insert(position, column);
        ApplyTrackColumnOrder(HeaderCells);
        UpdateRealizedRows(TrackList);
    }

    private void UpdateRealizedRows(DependencyObject root)
    {
        if (root is Grid { Tag: "TrackCells" } cells)
        {
            ApplyTrackColumnOrder(cells);
            return;
        }
        for (int i = 0; i < VisualTreeHelper.GetChildrenCount(root); i++)
        {
            UpdateRealizedRows(VisualTreeHelper.GetChild(root, i));
        }
    }
}
