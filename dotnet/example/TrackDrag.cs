using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media;
using Microsoft.UI.Xaml.Media.Imaging;
using Musikcore;
using Windows.ApplicationModel.DataTransfer;

namespace Musikcube.WinUI;

public sealed partial class MainWindow
{
    private sealed record DraggedTrack(UIElement Source, Track Track, Page Page, TrackList Result, string LibraryKey, LibraryEntry? Playlist);
    private BitmapImage? trackDragIcon;
    private DraggedTrack? draggedTrack;
    private Grid? highlightedPlaylist;
    private Brush? playlistBackground;

    private static ListViewItem? DropContainer(object source)
    {
        for (var element = source as DependencyObject; element is not null; element = VisualTreeHelper.GetParent(element))
        {
            if (element is ListViewItem row)
            {
                return row;
            }
        }
        return null;
    }

    private static T? DropRow<T>(object source) where T : class => DropContainer(source)?.Content as T;

    private static ListViewItem? HitDropRow(ListView list, DragEventArgs args)
    {
        var point = args.GetPosition(null);
        return VisualTreeHelper.FindElementsInHostCoordinates(point, list)
            .OfType<ListViewItem>()
            .FirstOrDefault(container => list.IndexFromContainer(container) >= 0);
    }

    private async Task LoadTrackDragIcon()
    {
        try
        {
            var file = await Windows.Storage.StorageFile.GetFileFromPathAsync(
                Path.Combine(AppContext.BaseDirectory, "Assets", "TrackDrag.png"));
            using var stream = await file.OpenAsync(Windows.Storage.FileAccessMode.Read);
            var bitmap = new BitmapImage();
            await bitmap.SetSourceAsync(stream);
            trackDragIcon = bitmap;
        }
        catch (Exception error) when (error is IOException or System.Runtime.InteropServices.COMException)
        {
            System.Diagnostics.Debug.WriteLine(error.Message);
        }
    }

    private void TrackDragStarting(UIElement sender, DragStartingEventArgs args)
    {
        ClearPlaylistHighlight();
        draggedTrack = null;
        if (core is null || shown is null || (sender as ListViewItem)?.Content is not TrackRow { IsLoaded: true } row || row.Result != shown)
        {
            args.Cancel = true;
            return;
        }
        draggedTrack = new(sender, row.Track, page, shown, core.LibraryKey, playlist);
        args.Data.SetText(row.Track.Title);
        if (trackDragIcon is { } icon)
        {
            args.DragUI.SetContentFromBitmapImage(icon, new Windows.Foundation.Point(8, 8));
        }
        var movable = CanMove(draggedTrack);
        args.AllowedOperations = movable ? DataPackageOperation.Copy | DataPackageOperation.Move : DataPackageOperation.Copy;
        args.Data.RequestedOperation = movable ? DataPackageOperation.Move : DataPackageOperation.Copy;
    }

    private void TrackDragCompleted(UIElement sender, DropCompletedEventArgs args)
    {
        if (draggedTrack?.Source == sender)
        {
            draggedTrack = null;
            ClearPlaylistHighlight();
            ClearInsertionMarker();
        }
    }

    private void ClearInsertionMarker() => InsertionMarker.Visibility = Visibility.Collapsed;

    private void TrackDragLeave(object sender, DragEventArgs args) => ClearInsertionMarker();

    private async Task ChoosePlaylist(TrackList result, int row)
    {
        using var track = result.OpenTrack(row);
        var options = new ComboBox { Header = "Playlist", ItemsSource = await core!.Playlists(track), DisplayMemberPath = "Name" };
        if (options.Items.Count == 0)
        {
            await Dialog("Add to playlist", "Create a manual playlist first.");
            return;
        }
        options.SelectedIndex = 0;
        if (await Dialog("Add to playlist", options, "Add") == ContentDialogResult.Primary && options.SelectedItem is LibraryEntry target)
        {
            await AppendToPlaylist(target, track);
        }
    }

    private async Task AppendToPlaylist(LibraryEntry target, TrackReference track, bool reportSuccess = true)
    {
        await core!.AppendPlaylist(target.Id, track);
        if (reportSuccess)
        {
            Report($"Added to {target.Name}.", InfoBarSeverity.Success);
        }
        if (page == Page.Playlist && playlist?.Id == target.Id)
        {
            await RefreshTracks();
        }
    }

    private void ClearPlaylistHighlight()
    {
        if (highlightedPlaylist is { } row)
        {
            row.Background = playlistBackground;
            highlightedPlaylist = null;
            playlistBackground = null;
        }
    }

    private bool CanAppendToQueue(DraggedTrack drag) =>
        drag.Page != Page.Queue && drag.Result == shown && drag.LibraryKey == core?.LibraryKey;

    private void QueueDragOver(object sender, DragEventArgs args)
    {
        if (draggedTrack is { } drag && CanAppendToQueue(drag))
        {
            args.AcceptedOperation = DataPackageOperation.Copy;
            args.DragUIOverride.Caption = "Add to play queue";
            args.Handled = true;
        }
    }

    private void QueueDrop(object sender, DragEventArgs args)
    {
        if (draggedTrack is { } drag && CanAppendToQueue(drag))
        {
            draggedTrack = null;
            args.AcceptedOperation = DataPackageOperation.Copy;
            args.Handled = true;
            Try(() => core!.Enqueue(drag.Result, drag.Track.Row, TrackAction.Append));
        }
    }

    private void PlaylistDragOver(object sender, DragEventArgs args)
    {
        if (draggedTrack is { Track.InSelectedLibrary: true, Track.Unavailable: false } drag && drag.LibraryKey == core?.LibraryKey &&
            sender is Grid { DataContext: LibraryEntry { Kind: PlaylistKind.Manual } } row)
        {
            if (highlightedPlaylist != row)
            {
                ClearPlaylistHighlight();
                highlightedPlaylist = row;
                playlistBackground = row.Background;
                row.Background = (Brush)Shell.Resources["PlaylistHover"];
            }
            args.AcceptedOperation = DataPackageOperation.Copy;
            args.DragUIOverride.IsCaptionVisible = false;
            args.DragUIOverride.IsGlyphVisible = false;
            args.DragUIOverride.IsContentVisible = true;
            args.Handled = true;
        }
    }

    private void PlaylistDragLeave(object sender, DragEventArgs args)
    {
        if (ReferenceEquals(highlightedPlaylist, sender))
        {
            ClearPlaylistHighlight();
        }
    }

    private void PlaylistDrop(object sender, DragEventArgs args)
    {
        ClearPlaylistHighlight();
        if (draggedTrack is { Track.InSelectedLibrary: true, Track.Unavailable: false } drag && drag.LibraryKey == core?.LibraryKey &&
            (sender as FrameworkElement)?.DataContext is LibraryEntry { Kind: PlaylistKind.Manual } target)
        {
            if (playlistNoticeTimer.IsRunning)
            {
                DismissFeedback();
            }
            draggedTrack = null;
            args.AcceptedOperation = DataPackageOperation.Copy;
            args.Handled = true;
            DispatcherQueue.TryEnqueue(async () =>
            {
                if (drag.LibraryKey == core?.LibraryKey && drag.Result == shown)
                {
                    await Run(async () =>
                    {
                        using var track = drag.Result.OpenTrack(drag.Track.Row);
                        await AppendToPlaylist(target, track, reportSuccess: false);
                    });
                }
            });
        }
    }

    private bool CanMove(DraggedTrack drag) =>
        drag.LibraryKey == core?.LibraryKey && drag.Page == page && page != Page.Library &&
        drag.Result == shown && (page != Page.Playlist ||
            (drag.Playlist is { Kind: PlaylistKind.Manual } source && source.Id == playlist?.Id));

    private (int Position, double LineY)? ReorderTarget(DraggedTrack drag, object sender, DragEventArgs args)
    {
        if (!CanMove(drag))
        {
            return null;
        }
        var container = DropContainer(sender) ?? HitDropRow(TrackList, args);
        if (container?.Content is not TrackRow { IsLoaded: true } target || target.Result != drag.Result)
        {
            return null;
        }

        var after = args.GetPosition(container).Y >= container.ActualHeight / 2;
        var from = drag.Track.Row;
        var insertion = target.Track.Row + (after ? 1 : 0);
        var to = insertion > from ? insertion - 1 : insertion;
        if (from == to)
        {
            return null;
        }
        var lineY = container.TransformToVisual(TrackList)
            .TransformPoint(new Windows.Foundation.Point(0, after ? container.ActualHeight : 0)).Y;
        return (to, lineY);
    }

    private void TrackDragOver(object sender, DragEventArgs args)
    {
        if (draggedTrack is { } drag && ReorderTarget(drag, sender, args) is { } target)
        {
            InsertionOffset.Y = Math.Clamp(target.LineY - 1, 0, Math.Max(0, TrackList.ActualHeight - 2));
            InsertionMarker.Visibility = Visibility.Visible;
            args.AcceptedOperation = DataPackageOperation.Move;
            args.DragUIOverride.IsCaptionVisible = false;
            args.DragUIOverride.IsGlyphVisible = false;
            args.DragUIOverride.IsContentVisible = true;
            args.Handled = true;
        }
        else
        {
            ClearInsertionMarker();
        }
    }

    private async void TrackDrop(object sender, DragEventArgs args)
    {
        ClearInsertionMarker();
        if (draggedTrack is not { } drag || ReorderTarget(drag, sender, args) is not { } target)
        {
            return;
        }
        draggedTrack = null;
        args.AcceptedOperation = DataPackageOperation.Move;
        args.Handled = true;
        var from = drag.Track.Row;
        var to = target.Position;
        await Run(async () =>
        {
            if (drag.Page == Page.Queue)
            {
                if (shownQueue is null)
                {
                    return;
                }
                core!.MoveQueueTrack(shownQueue, from, to);
                if (trackItems is { } items && shown == drag.Result)
                {
                    var snapshot = core.Queue();
                    var candidate = snapshot.OpenTracks();
                    if (candidate.Count == drag.Result.Count)
                    {
                        // Rebind existing positions before the queued native notification can refresh them.
                        items.AdoptOrder(candidate, realizedTracks.Values);
                        shownQueue.Dispose();
                        shownQueue = snapshot;
                        shown = candidate;
                        drag.Result.Dispose();
                        foreach (var row in realizedTracks.Values)
                        {
                            row.SetPlaying(PlayingId, shownQueue);
                        }
                        foreach (var row in realizedTracks.Values.Where(row => !row.IsLoaded).ToArray())
                        {
                            await items.Load(row, () => shown == row.Result && realizedTracks.ContainsValue(row));
                        }
                    }
                    else
                    {
                        snapshot.Dispose();
                        candidate.Dispose();
                    }
                }
            }
            else if (drag.Playlist is { } targetPlaylist)
            {
                var ids = drag.Result.GetIds();
                using var current = await core!.OpenPlaylist(targetPlaylist.Id);
                if (!current.GetIds().SequenceEqual(ids))
                {
                    throw new InvalidOperationException("The playlist changed. Try the move again.");
                }
                var reordered = ids.ToList();
                reordered.RemoveAt(from);
                reordered.Insert(to, drag.Track.Id);
                await core.ReplacePlaylistTracks(targetPlaylist.Id, reordered.ToArray());
                if (page == Page.Playlist && playlist?.Id == targetPlaylist.Id)
                {
                    await RefreshTracks();
                }
            }
        });
    }
}
