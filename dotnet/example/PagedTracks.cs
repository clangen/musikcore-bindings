using System.Collections;
using System.Collections.Specialized;
using System.ComponentModel;
using System.Diagnostics;
using Musikcore;
using Microsoft.UI.Xaml;
using System.Globalization;
using Microsoft.UI.Xaml.Controls;

namespace Musikcube.WinUI;

public sealed partial class MainWindow
{
    private readonly SemaphoreSlim pageReads = new(2);
    private readonly Dictionary<FrameworkElement, TrackRow> realizedTracks = [];

    private void RetireTrackItems()
    {
        trackItems?.Retire();
        realizedTracks.Clear();
    }

    private sealed class PagedTracks(Core runtime, TrackResult initialResult, SemaphoreSlim readSlots, bool remote)
        : IList, INotifyCollectionChanged
    {
        private static readonly TimeSpan RemoteSettleTime = TimeSpan.FromMilliseconds(350);
        private readonly int pageSize = remote ? 48 : 128;
        private TrackResult result = initialResult;
        private CancellationTokenSource? pageLifetime = new();
        private readonly Dictionary<long, Track> reorderedCache = [];
        private long lastViewportChange;
        private bool retired;
        private const int CachedPages = 7;
        private readonly Dictionary<int, Track[]> pages = [];
        private readonly Dictionary<int, PageRequest> requests = [];
        private readonly LinkedList<int> recent = [];

        private sealed class PageRequest
        {
            internal readonly List<Func<bool>> Viewport = [];
            internal readonly TaskCompletionSource ExplicitDemand = new(TaskCreationOptions.RunContinuationsAsynchronously);
            internal bool Immediate => ExplicitDemand.Task.IsCompleted;
            internal Task<Track[]?>? Task;
            internal bool Needed => Immediate || Viewport.Any(visible => visible());
        }

        internal void ViewportChanged() => lastViewportChange = Stopwatch.GetTimestamp();

        internal void Retire()
        {
            retired = true;
            CancelPageReads();
        }

        private void CancelPageReads()
        {
            using var previous = pageLifetime;
            pageLifetime = null;
            previous?.Cancel();
        }

        public int Count { get; } = initialResult.Count;
        public bool IsReadOnly => true;
        public bool IsFixedSize => true;
        public bool IsSynchronized => false;
        public object SyncRoot => this;

        // The snapshot has fixed positions. Individual row bindings observe their metadata.
        public event NotifyCollectionChangedEventHandler? CollectionChanged
        {
            add { }
            remove { }
        }

        public object? this[int index]
        {
            get
            {
                ArgumentOutOfRangeException.ThrowIfNegative(index);
                ArgumentOutOfRangeException.ThrowIfGreaterThanOrEqual(index, Count);
                var start = index / pageSize * pageSize;
                var row = new TrackRow(index, result, this);
                if (pages.TryGetValue(start, out var cached) && index - start < cached.Length)
                {
                    row.SetTrack(cached[index - start]);
                }
                else if (!retired && reorderedCache.Count != 0 && reorderedCache.TryGetValue(result.GetId(index), out var track))
                {
                    row.SetTrack(track with { Row = index });
                }
                return row;
            }
            set => throw new NotSupportedException();
        }

        internal void AdoptOrder(TrackResult updated, IEnumerable<TrackRow> realized)
        {
            var rows = realized.Distinct().ToArray();
            reorderedCache.Clear();
            foreach (var batch in pages.Values)
            {
                foreach (var track in batch)
                {
                    reorderedCache[track.Id] = track;
                }
            }
            foreach (var row in rows.Where(row => row.IsLoaded))
            {
                reorderedCache[row.Track.Id] = row.Track;
            }
            result = updated;
            CancelPageReads();
            pageLifetime = new CancellationTokenSource();
            pages.Clear();
            recent.Clear();
            requests.Clear();
            foreach (var row in rows)
            {
                RebindRow(row);
            }
        }

        internal void RebindRow(TrackRow row)
        {
            if (row.Result == result)
            {
                return;
            }
            var id = result.GetId(row.Index);
            var start = row.Index / pageSize * pageSize;
            var value = pages.TryGetValue(start, out var page) && row.Index - start < page.Length
                ? page[row.Index - start]
                : reorderedCache.TryGetValue(id, out var track) ? track with { Row = row.Index } : null;
            row.AdoptResult(result, value);
        }

        internal async Task Load(TrackRow row, Func<bool>? visible = null)
        {
            if (retired || row.IsLoaded)
            {
                return;
            }
            var source = result;
            var start = row.Index / pageSize * pageSize;
            if (!pages.TryGetValue(start, out var batch))
            {
                if (!requests.TryGetValue(start, out var request))
                {
                    request = new PageRequest();
                    requests.Add(start, request);
                }
                if (visible is null)
                {
                    request.ExplicitDemand.TrySetResult();
                }
                else
                {
                    request.Viewport.Add(visible);
                }
                batch = await (request.Task ??= LoadPage(source, start, request, pageLifetime!.Token));
            }
            if (!retired && result == source && batch is not null && (visible is null || visible()) && row.Index - start < batch.Length)
            {
                row.SetTrack(batch[row.Index - start]);
            }
        }

        private async Task<Track[]?> LoadPage(TrackResult source, int start, PageRequest request, CancellationToken token)
        {
            bool ownsSlot = false;
            try
            {
                // Yield first so every realized row for the current layout can join the page.
                await Task.Yield();
                while (!token.IsCancellationRequested && request.Needed)
                {
                    var remaining = RemoteSettleTime - Stopwatch.GetElapsedTime(lastViewportChange);
                    if (remote && !request.Immediate && remaining > TimeSpan.Zero)
                    {
                        await Task.WhenAny(Task.Delay(remaining, token), request.ExplicitDemand.Task);
                        continue;
                    }

                    await readSlots.WaitAsync(token);
                    ownsSlot = true;
                    if (!remote || request.Immediate || Stopwatch.GetElapsedTime(lastViewportChange) >= RemoteSettleTime)
                    {
                        break;
                    }
                    readSlots.Release();
                    ownsSlot = false;
                }
                for (int attempt = 0; ownsSlot && !token.IsCancellationRequested && request.Needed; attempt++)
                {
                    try
                    {
                        var batch = await runtime.Read(source, start, Math.Min(pageSize, Count - start), token);
                        if (token.IsCancellationRequested)
                        {
                            return null;
                        }
                        pages[start] = batch;
                        recent.Remove(start);
                        recent.AddLast(start);
                        if (recent.Count > CachedPages)
                        {
                            pages.Remove(recent.First!.Value);
                            recent.RemoveFirst();
                        }
                        return batch;
                    }
                    catch (MusikcoreException error) when (remote && attempt < 2 &&
                        error.Status is Status.Busy or Status.Io or Status.QueueFull)
                    {
                        if (!token.IsCancellationRequested && request.Needed)
                        {
                            await Task.Delay(120 * (attempt + 1), token);
                        }
                    }
                }
                return null;
            }
            catch (OperationCanceledException) when (token.IsCancellationRequested)
            {
                return null;
            }
            finally
            {
                if (ownsSlot)
                {
                    readSlots.Release();
                }
                if (requests.TryGetValue(start, out var current) && current == request)
                {
                    requests.Remove(start);
                }
            }
        }

        public int IndexOf(object? value) => value is TrackRow row && row.Owner == this ? row.Index : -1;
        public bool Contains(object? value) => IndexOf(value) >= 0;
        public IEnumerator GetEnumerator()
        {
            for (var i = 0; i < Count; i++)
            {
                yield return this[i];
            }
        }

        public void CopyTo(Array array, int index)
        {
            foreach (var item in this)
            {
                array.SetValue(item, index++);
            }
        }

        public int Add(object? value) => throw new NotSupportedException();
        public void Clear() => throw new NotSupportedException();
        public void Insert(int index, object? value) => throw new NotSupportedException();
        public void Remove(object? value) => throw new NotSupportedException();
        public void RemoveAt(int index) => throw new NotSupportedException();
    }

    private sealed class TrackRow(int index, TrackResult result, PagedTracks owner) : INotifyPropertyChanged
    {
        private Track? track;
        private long playingId;
        private bool failed;
        internal int Index => index;
        internal PagedTracks Owner { get; } = owner;
        internal bool IsLoaded => track is not null;
        internal Track Track => track!;
        internal TrackResult Result { get; private set; } = result;
        private bool Playing => playingId != 0 && track?.Id == playingId;
        public Microsoft.UI.Xaml.Media.Brush? PlayingBrush => Playing ? PlayingRowBrush : null;
        public Microsoft.UI.Xaml.Media.Brush Foreground => Playing ? PlayingTextBrush : RowTextBrush;
        public Microsoft.UI.Xaml.Media.Brush MutedForeground => Playing ? PlayingTextBrush : RowMutedTextBrush;
        public string PlaybackStatus => Playing ? "Now playing" : "";
        public double StripeOpacity => index % 2 == 1 ? 1 : 0;
        public string Number => (index + 1).ToString(CultureInfo.InvariantCulture);
        public Visibility SkeletonVisibility => track is null && !failed ? Visibility.Visible : Visibility.Collapsed;
        public double TitleSkeletonWidth => 48 + index % 7 * 9;
        public double ArtistSkeletonWidth => 26 + (index + 2) % 5 * 8;
        public double AlbumSkeletonWidth => 30 + (index + 4) % 5 * 9;
        public string Title => track?.Title ?? (failed ? "Could not load track" : "");
        public string Artist => track?.Artist ?? "";
        public string Album => track?.Album ?? "";
        public string Time => double.TryParse(track?.Duration, CultureInfo.InvariantCulture, out var seconds)
            ? MainWindow.Time(seconds) : "—";
        public override string ToString() => Title;
        public event PropertyChangedEventHandler? PropertyChanged;

        internal void SetPlaying(long id)
        {
            bool wasPlaying = Playing;
            playingId = id;
            if (wasPlaying != Playing)
            {
                PropertyChanged?.Invoke(this, new PropertyChangedEventArgs(null));
            }
        }

        internal void SetFailed()
        {
            failed = true;
            PropertyChanged?.Invoke(this, new PropertyChangedEventArgs(null));
        }

        internal void AdoptResult(TrackResult source, Track? value)
        {
            Result = source;
            if (track == value && !failed)
            {
                return;
            }
            track = value;
            failed = false;
            PropertyChanged?.Invoke(this, new PropertyChangedEventArgs(null));
        }

        internal void SetTrack(Track value)
        {
            if (track is not null)
            {
                return;
            }
            track = value;
            PropertyChanged?.Invoke(this, new PropertyChangedEventArgs(null));
        }
    }

    private async void TrackContainerChanged(ListViewBase sender, ContainerContentChangingEventArgs args)
    {
        var container = args.ItemContainer;
        if (args.InRecycleQueue)
        {
            if (realizedTracks.Remove(container))
            {
                trackItems?.ViewportChanged();
            }
            return;
        }
        if (args.Item is TrackRow row && trackItems is { } items && row.Owner == items)
        {
            if (!container.CanDrag)
            {
                container.CanDrag = true;
                container.DragStarting += TrackDragStarting;
                container.DropCompleted += TrackDragCompleted;
            }
            items.RebindRow(row);
            realizedTracks[container] = row;
            row.SetPlaying(nowPlaying?.Id ?? 0);
            items.ViewportChanged();
            bool Visible() => row.Result == shown && realizedTracks.TryGetValue(container, out var current) &&
                ReferenceEquals(current, row);
            if (container.ContentTemplateRoot is Microsoft.UI.Xaml.Controls.Grid cells)
            {
                ApplyTrackColumnOrder(cells);
            }
            try
            {
                await items.Load(row, Visible);
            }
            catch (Exception error)
            {
                if (Visible())
                {
                    row.SetFailed();
                    if (Feedback.Visibility != Visibility.Visible || FeedbackMessage.Text != error.Message)
                    {
                        Report(error.Message, InfoBarSeverity.Error);
                    }
                }
            }
        }
    }
}
