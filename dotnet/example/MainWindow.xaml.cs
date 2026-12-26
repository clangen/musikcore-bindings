using System.ComponentModel;
using System.Collections.ObjectModel;
using System.Globalization;
using System.Security.Cryptography;
using System.Text;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Data;
using Microsoft.UI.Xaml.Input;
using Microsoft.UI.Xaml.Media.Imaging;
using Musikcore;

namespace Musikcube.WinUI;

public sealed partial class MainWindow : Window
{
    private const long All = long.MinValue;
    private static readonly Microsoft.UI.Xaml.Media.SolidColorBrush PlayingRowBrush =
        new(Microsoft.UI.ColorHelper.FromArgb(255, 250, 189, 47));
    private static readonly Microsoft.UI.Xaml.Media.SolidColorBrush PlayingTextBrush =
        new(Microsoft.UI.ColorHelper.FromArgb(255, 40, 40, 40));
    private static readonly Microsoft.UI.Xaml.Media.SolidColorBrush RowTextBrush =
        new(Microsoft.UI.ColorHelper.FromArgb(255, 235, 219, 178));
    private static readonly Microsoft.UI.Xaml.Media.SolidColorBrush RowMutedTextBrush =
        new(Microsoft.UI.ColorHelper.FromArgb(255, 189, 174, 147));
    private PagedTracks? trackItems;
    private readonly Microsoft.UI.Dispatching.DispatcherQueueTimer positionTimer;
    private readonly Microsoft.UI.Dispatching.DispatcherQueueTimer playlistNoticeTimer;
    private Core? core;
    private TrackList? shown;
    private PlayQueue? shownQueue;
    private NowPlaying? nowPlaying;
    private readonly Dictionary<ListView, CategoryPages> categoryPages = [];
    private readonly List<ListView> categorySelectionOrder = [];
    private static readonly string[] CategoryRankBrushes = ["Accent", "SecondCategory", "ThirdCategory"];
    private LibraryEntry? playlist;
    private Page page;
    private bool applying, updatingPlayer;
    private int libraryRevision, requestRevision, artworkRevision;
    private long playlistRequest, displayedPlaylistRequest;
    private bool indexLibraryDirty, indexRefreshInFlight, sawIndexProgress, scanFinished;
    private readonly Microsoft.UI.Dispatching.DispatcherQueueTimer indexRefreshTimer;
    private readonly Microsoft.UI.Dispatching.DispatcherQueueTimer visualizerStatusTimer;
    private (Guid? Library, long Thumbnail) artworkKey;

    private enum Page { Library, Playlist, Queue }

    public MainWindow()
    {
        InitializeComponent();
        InitializeSpectrum();
        if (Microsoft.UI.Windowing.AppWindowTitleBar.IsCustomizationSupported())
        {
            AppWindow.TitleBar.PreferredTheme = Microsoft.UI.Windowing.TitleBarTheme.Dark;
        }
        Shell.SizeChanged += ResizeShell;
        playlistNoticeTimer = DispatcherQueue.CreateTimer();
        playlistNoticeTimer.Interval = TimeSpan.FromSeconds(4);
        playlistNoticeTimer.IsRepeating = false;
        playlistNoticeTimer.Tick += (_, _) => DismissFeedback();
        indexRefreshTimer = DispatcherQueue.CreateTimer();
        indexRefreshTimer.Interval = TimeSpan.FromSeconds(3);
        indexRefreshTimer.Tick += (_, _) => RefreshIndexedLibrary();
        visualizerStatusTimer = DispatcherQueue.CreateTimer();
        visualizerStatusTimer.Interval = TimeSpan.FromMilliseconds(400);
        visualizerStatusTimer.Tick += (_, _) => UpdateVisualizerButton();
        positionTimer = DispatcherQueue.CreateTimer();
        positionTimer.Interval = TimeSpan.FromMilliseconds(250);
        positionTimer.Tick += (_, _) => UpdatePlayer(false);
        SearchBox.PreviewKeyDown += (_, args) =>
        {
            if (args.Key == Windows.System.VirtualKey.Escape)
            {
                args.Handled = true;
                SearchBox.Text = "";
                TrackList.Focus(FocusState.Programmatic);
            }
        };
        TrackList.KeyDown += (_, args) =>
        {
            if (args.Key == Windows.System.VirtualKey.Enter)
            {
                args.Handled = true;
                PlaySelected();
            }
            else if (args.Key == Windows.System.VirtualKey.Delete && page == Page.Queue)
            {
                args.Handled = true;
                RemoveQueueSelection();
            }
        };
        Shell.Loaded += Start;
        AppWindow.Closing += (_, _) => AppWindow.Hide();
        Closed += (_, _) =>
        {
            requestRevision++;
            libraryRevision++;
            artworkRevision++;
            playlistNoticeTimer.Stop();
            indexRefreshTimer.Stop();
            visualizerStatusTimer.Stop();
            positionTimer.Stop();
            spectrumTimer?.Stop();
            RetireTrackItems();
            shown?.Dispose();
            shown = null;
            shownQueue?.Dispose();
            shownQueue = null;
            var runtime = core;
            core = null;
            runtime?.Dispose();
        };
    }

    private void ResizeShell(object sender, SizeChangedEventArgs args)
    {
        var width = args.NewSize.Width;
        var narrow = width < 820;
        NavigationColumn.Width = new GridLength(sidebarWidth is { } chosen
            ? Math.Clamp(chosen, MinimumSidebarWidth, SidebarLimit(width))
            : narrow ? 154 : 214);
        if (categoryHeight is { } height)
        {
            Categories.Height = Math.Clamp(height, MinimumCategoryHeight, CategoryLimit(args.NewSize.Height));
        }
        StatusColumn.Width = new GridLength(narrow ? 180 : 350);
        VolumeColumn.Width = new GridLength(narrow ? 145 : 200);
        SearchChrome.Width = narrow ? 140 : 226;
        LibraryContent.Margin = new Thickness(narrow ? 8 : 16, 12, narrow ? 8 : 16, 8);
    }

    private void ResizeToWorkspace()
    {
        var display = Microsoft.UI.Windowing.DisplayArea.GetFromWindowId(
            AppWindow.Id, Microsoft.UI.Windowing.DisplayAreaFallback.Nearest);
        var bounds = display.WorkArea;
        var scale = Shell.XamlRoot.RasterizationScale;
        AppWindow.Resize(new Windows.Graphics.SizeInt32(
            Math.Min((int)(1280 * scale), Math.Max(1, bounds.Width - 36)),
            Math.Min((int)(800 * scale), Math.Max(1, bounds.Height - 36))));
    }

    private async void Start(object sender, RoutedEventArgs args)
    {
        Shell.Loaded -= Start;
        ResizeToWorkspace();
        await Run(async () =>
        {
            core = new Core(DispatcherQueue);
            core.PlaybackUpdated += change => UpdatePlayer(change is PlaybackEvent.Track or PlaybackEvent.State or PlaybackEvent.Stream);
            core.QueueUpdated += async () =>
            {
                if (page == Page.Queue)
                {
                    await Run(RefreshTracks);
                }
            };
            core.PlaylistUpdated += async (change, id) =>
            {
                var refresh = change == PlaylistEvent.ContentsChanged && page == Page.Playlist && playlist?.Id == id;
                await Run(() => ReloadPlaylists(refreshTracks: refresh));
            };
            core.IndexerUpdated += HandleIndexUpdate;
            if (core.IndexerState() == IndexerState.Indexing)
            {
                HandleIndexUpdate(IndexerEvent.Started, 0);
            }
            Try(() => SetToolActive(EqualizerButton, "Equalizer", core.Equalizer().Enabled));
            UpdateRemoteMode(await ServerSettings.Load());
            await LoadTrackDragIcon();
            UpdatePlayer();
            await RefreshLibrary();
            if (core is { IsRemote: false } runtime && runtime.IndexPaths().Count == 0)
            {
                await Dialog("Music folders", BuildIndexerPanel(runtime));
            }
        });
    }

    private void HandleIndexUpdate(IndexerEvent change, int count)
    {
        scanFinished = change is IndexerEvent.Finished or IndexerEvent.Cancelled;
        if (change == IndexerEvent.Started)
        {
            sawIndexProgress = false;
        }
        var status = change switch
        {
            IndexerEvent.Started => "Indexing music…",
            IndexerEvent.Progress => $"Indexing · {count:N0} processed",
            IndexerEvent.Cancelled => $"Indexing cancelled · {count:N0} processed",
            _ => $"Indexed · {count:N0} processed"
        };
        ToolTipService.SetToolTip(AppLogo, status);
        Microsoft.UI.Xaml.Automation.AutomationProperties.SetHelpText(AppLogo, status);
        if (scanFinished || !indexRefreshTimer.IsRunning)
        {
            var animation = (Microsoft.UI.Xaml.Media.Animation.Storyboard)Shell.Resources["IndexLogoAnimation"];
            var idle = (Microsoft.UI.Xaml.Media.Animation.Storyboard)Shell.Resources["IndexLogoIdleAnimation"];
            if (scanFinished)
            {
                animation.Stop();
                if (indexRefreshTimer.IsRunning && new Windows.UI.ViewManagement.UISettings().AnimationsEnabled)
                {
                    idle.Begin();
                }
            }
            else if (new Windows.UI.ViewManagement.UISettings().AnimationsEnabled)
            {
                idle.Stop();
                animation.Begin();
            }
        }
        indexLibraryDirty = change != IndexerEvent.Started;
        if (scanFinished)
        {
            indexRefreshTimer.Stop();
            DispatcherQueue.TryEnqueue(RefreshIndexedLibrary);
        }
        else
        {
            if (!indexRefreshTimer.IsRunning)
            {
                indexRefreshTimer.Start();
            }
            if (change == IndexerEvent.Progress && !sawIndexProgress)
            {
                sawIndexProgress = true;
                DispatcherQueue.TryEnqueue(RefreshIndexedLibrary);
            }
        }
    }

    private async void RefreshIndexedLibrary()
    {
        if (!indexLibraryDirty || indexRefreshInFlight || core is not { IsRemote: false })
        {
            return;
        }

        indexLibraryDirty = false;
        indexRefreshInFlight = true;
        try
        {
            await Run(() => RefreshLibrary());
        }
        finally
        {
            indexRefreshInFlight = false;
            if (scanFinished && indexLibraryDirty)
            {
                DispatcherQueue.TryEnqueue(RefreshIndexedLibrary);
            }
        }
    }

    private void SetToolActive(Button button, string name, bool active)
    {
        if (active)
        {
            button.BorderBrush = (Microsoft.UI.Xaml.Media.Brush)Shell.Resources["Accent"];
            button.BorderThickness = new Thickness(1);
        }
        else
        {
            button.ClearValue(Microsoft.UI.Xaml.Controls.Control.BorderBrushProperty);
            button.ClearValue(Microsoft.UI.Xaml.Controls.Control.BorderThicknessProperty);
        }
        Microsoft.UI.Xaml.Automation.AutomationProperties.SetItemStatus(button, active ? "Active" : "");
        ToolTipService.SetToolTip(button, active ? $"{name} active" : name);
    }

    private void UpdateVisualizerButton()
    {
        Try(() =>
        {
            bool active = core?.VisualizerVisible() == true;
            SetToolActive(VisualizerButton, "Visualizers", active);
            if (!active)
            {
                visualizerStatusTimer.Stop();
            }
        });
    }

    private async Task RefreshLibrary(bool refreshTracks = true)
    {
        var runtime = core!;
        var revision = ++libraryRevision;
        if (refreshTracks)
        {
            requestRevision++;
        }
        var request = ++playlistRequest;
        var listTask = Optional(runtime.Playlists());
        try
        {
            await listTask;
        }
        catch when (revision != libraryRevision)
        {
            return;
        }
        if (revision != libraryRevision)
        {
            return;
        }

        ApplyPlaylists(request, await listTask);
        UpdatePlayer();
        if (refreshTracks)
        {
            await RefreshTracks();
        }
    }

    private static async Task<T[]> Optional<T>(Task<T[]> task)
    {
        try
        {
            return await task;
        }
        catch (MusikcoreException exception) when (exception.Status is Status.NotFound or Status.Unsupported)
        {
            return [];
        }
    }

    private sealed class RowSelectionConverter : IValueConverter
    {
        public object Convert(object value, Type targetType, object parameter, string language)
        {
            bool selected = value is true;
            return parameter is "Inset"
                ? new Thickness(selected ? 3 : 0)
                : selected ? Visibility.Visible : Visibility.Collapsed;
        }

        public object ConvertBack(object value, Type targetType, object parameter, string language) =>
            throw new NotSupportedException();
    }

    private static readonly RowSelectionConverter RowSelection = new();

    private void RowSurfaceLoaded(object sender, RoutedEventArgs args)
    {
        if (sender is not Grid cells || DropContainer(cells) is not { } container ||
            cells.Children.FirstOrDefault() is not Grid { Tag: "RowSurface" } surface)
        {
            return;
        }
        foreach (var border in surface.Children.OfType<Border>())
        {
            if (border.Tag is "PlayingFill" or "SelectionFill")
            {
                bool inset = border.Tag is "PlayingFill";
                border.SetBinding(inset ? FrameworkElement.MarginProperty : UIElement.VisibilityProperty,
                    new Binding
                    {
                        Source = container,
                        Path = new PropertyPath(nameof(ListViewItem.IsSelected)),
                        Converter = RowSelection,
                        ConverterParameter = inset ? "Inset" : "Visibility"
                    });
            }
        }
    }

    private sealed class CategoryItem(Choice choice) : INotifyPropertyChanged
    {
        private bool playing;
        internal Choice Choice { get; } = choice;
        public string Name => string.IsNullOrWhiteSpace(Choice.Name) ? "(Unknown)" : Choice.Name;
        public Microsoft.UI.Xaml.Media.Brush? PlayingBrush => playing ? PlayingRowBrush : null;
        public Microsoft.UI.Xaml.Media.Brush Foreground => playing ? PlayingTextBrush : RowTextBrush;
        public string PlaybackStatus => playing ? "Now playing" : "";
        public event PropertyChangedEventHandler? PropertyChanged;
        public override string ToString() => Name;

        internal void SetPlaying(string name)
        {
            bool highlighted = Choice.Id != All && name.Length != 0 &&
                string.Equals(Name, name, StringComparison.OrdinalIgnoreCase);
            if (highlighted != playing)
            {
                playing = highlighted;
                PropertyChanged?.Invoke(this, new PropertyChangedEventArgs(null));
            }
        }
    }

    private static Choice? Selected(ListView list) =>
        list.SelectedItem is CategoryItem { Choice.Id: not All } item ? item.Choice : null;

    private long PlayingId => nowPlaying?.InSelectedLibrary == true ? nowPlaying?.Id ?? 0 : 0;

    private string PlayingCategory(ListView list) =>
        nowPlaying?.InSelectedLibrary != true ? "" :
        (list == Genres ? nowPlaying?.Genre : list == Artists ? nowPlaying?.Artist : nowPlaying?.Album) ?? "";

    private void UpdateCategoryRanks()
    {
        categorySelectionOrder.RemoveAll(list => Selected(list) is null);
        foreach (var (list, outline) in new[]
        {
            (Genres, GenreCategoryOutline), (Artists, ArtistCategoryOutline), (Albums, AlbumCategoryOutline)
        })
        {
            int rank = categorySelectionOrder.IndexOf(list);
            if (rank < 0 && Selected(list) is not null)
            {
                rank = categorySelectionOrder.Count;
                categorySelectionOrder.Add(list);
            }

            outline.BorderBrush = rank < 0 ? null : (Microsoft.UI.Xaml.Media.Brush)Shell.Resources[CategoryRankBrushes[rank]];
            Microsoft.UI.Xaml.Automation.AutomationProperties.SetItemStatus(list,
                rank < 0 ? "" : $"Filter {rank + 1} in selection order");
        }
    }

    private sealed class CategoryPages(RelatedCategoriesQuery query, Choice? selection)
    {
        internal readonly ObservableCollection<CategoryItem> Items = [];
        internal readonly CancellationTokenSource Cancellation = new();
        internal readonly RelatedCategoriesQuery Query = query;
        internal readonly Choice? Selection = selection;
        internal int Offset;
        internal long Total = long.MaxValue;
        internal bool Loading;
    }

    private void ResetCategoryPages()
    {
        foreach (var state in categoryPages.Values)
        {
            state.Cancellation.Cancel();
        }
        categoryPages.Clear();
        applying = true;
        try
        {
            foreach (var (list, label) in new[] { (Genres, "All genres"), (Artists, "All artists"), (Albums, "All albums") })
            {
                var all = new CategoryItem(new Choice(All, label));
                list.ItemsSource = new ObservableCollection<CategoryItem> { all };
                list.SelectedItem = all;
            }
            UpdateCategoryRanks();
        }
        finally
        {
            applying = false;
        }
    }

    private void RefreshCategoryPages(Core runtime, string search, Choice?[] selected)
    {
        TrackField[] fields = [TrackFields.Genre, TrackFields.Artist, TrackFields.Album];
        ListView[] lists = [Genres, Artists, Albums];
        string[] labels = ["All genres", "All artists", "All albums"];
        for (int i = 0; i < lists.Length; i++)
        {
            var list = lists[i];
            if (categoryPages.Remove(list, out var old))
            {
                old.Cancellation.Cancel();
            }
            var selections = selected.Select((choice, index) => (choice, index))
                .Where(item => item.index != i && item.choice is not null)
                .Select(item => new CategorySelection(fields[item.index], item.choice!.Id)).ToArray();
            var state = new CategoryPages(new RelatedCategoriesQuery(fields[i])
            {
                Filter = new LibraryFilter { TrackFilter = search, Selections = selections },
                Limit = 100
            }, selected[i]);
            state.Items.Add(new CategoryItem(new Choice(All, labels[i])));
            if (state.Selection is not null)
            {
                var selectedItem = new CategoryItem(state.Selection);
                selectedItem.SetPlaying(PlayingCategory(list));
                state.Items.Add(selectedItem);
            }
            categoryPages[list] = state;
            applying = true;
            try
            {
                list.ItemsSource = state.Items;
                list.SelectedItem = state.Items[state.Selection is null ? 0 : 1];
            }
            finally
            {
                applying = false;
            }
            _ = LoadCategoryPage(runtime, list, state);
        }
        UpdateCategoryRanks();
    }

    private async Task LoadCategoryPage(Core runtime, ListView list, CategoryPages state)
    {
        if (state.Loading || state.Offset >= state.Total || state.Cancellation.IsCancellationRequested)
        {
            return;
        }
        state.Loading = true;
        try
        {
            var result = await runtime.Categories(state.Query with { Offset = state.Offset }, state.Cancellation.Token);
            if (state.Cancellation.IsCancellationRequested || !categoryPages.TryGetValue(list, out var current) || current != state)
            {
                return;
            }
            state.Offset += result.Entries.Count;
            state.Total = result.Entries.Count == 0 ? state.Offset : result.TotalCount;
            foreach (var entry in result.Entries)
            {
                if (state.Selection?.Id == entry.Key)
                {
                    continue;
                }
                var item = new CategoryItem(new Choice(entry.Key, entry.Name));
                item.SetPlaying(PlayingCategory(list));
                state.Items.Add(item);
            }
        }
        catch (OperationCanceledException) when (state.Cancellation.IsCancellationRequested)
        {
        }
        catch (Exception exception)
        {
            if (!state.Cancellation.IsCancellationRequested)
            {
                state.Total = state.Offset;
                Report(exception.Message, InfoBarSeverity.Error);
            }
        }
        finally
        {
            state.Loading = false;
        }
    }

    private void CategoryContainerChanging(ListViewBase sender, ContainerContentChangingEventArgs args)
    {
        if (!args.InRecycleQueue && core is not null && sender is ListView list &&
            categoryPages.TryGetValue(list, out var state) && args.ItemIndex >= state.Items.Count - 12)
        {
            _ = LoadCategoryPage(core, list, state);
        }
    }

    private void HighlightPlaying(NowPlaying now)
    {
        if (nowPlaying == now)
        {
            return;
        }
        nowPlaying = now;
        foreach (var row in realizedTracks.Values)
        {
            row.SetPlaying(PlayingId, shownQueue);
        }
        foreach (var list in new[] { Genres, Artists, Albums })
        {
            if (list.ItemsSource is IEnumerable<CategoryItem> options)
            {
                var name = PlayingCategory(list);
                foreach (var option in options)
                {
                    option.SetPlaying(name);
                }
            }
        }
    }

    private void PlaylistContainerChanging(ListViewBase sender, ContainerContentChangingEventArgs args)
    {
        if (!args.InRecycleQueue && args.Item is LibraryEntry entry)
        {
            var description = entry.Kind == PlaylistKind.Smart ? $"{entry.Name}, smart playlist" : entry.Name;
            Microsoft.UI.Xaml.Automation.AutomationProperties.SetName(args.ItemContainer, description);
        }
    }

    private void PlaylistIconChanged(FrameworkElement sender, DataContextChangedEventArgs args)
    {
        var smart = args.NewValue is LibraryEntry { Kind: PlaylistKind.Smart };
        SetIcon((BitmapIcon)sender, smart ? "lightbulb" : "view-media-playlist");
        ToolTipService.SetToolTip(sender, smart ? "Smart playlist" : "Playlist");
    }

    private static void SetIcon(BitmapIcon icon, string name)
    {
        var path = $"ms-appx:///Assets/Fluent/{name}.ico";
        if (icon.UriSource?.AbsoluteUri != path)
        {
            icon.UriSource = new Uri(path);
        }
    }

    private void SetPlaylists(LibraryEntry[] values, long? openId = null)
    {
        NewSmartPlaylist.IsEnabled = core?.CanEditSmartPlaylists == true;
        var selectedId = openId ?? playlist?.Id;
        if (PlaylistList.ItemsSource is LibraryEntry[] current && current.SequenceEqual(values))
        {
            values = current;
        }
        else
        {
            PlaylistList.ItemsSource = values;
        }
        playlist = values.FirstOrDefault(item => item.Id == selectedId);
        PlaylistList.SelectedItem = playlist;
        if (openId.HasValue && playlist is not null)
        {
            SetPage(Page.Playlist);
            PlaylistList.ScrollIntoView(playlist);
        }
        else if (page == Page.Playlist)
        {
            if (playlist is null)
            {
                SetPage(Page.Library);
            }
            else
            {
                PageTitle.Text = playlist.Name;
            }
        }
    }

    private async Task ReloadPlaylists(bool refreshTracks = true, long? openId = null)
    {
        var key = core!.LibraryKey;
        var revision = libraryRevision;
        var request = ++playlistRequest;
        var values = await core.Playlists();
        if (core?.LibraryKey != key || revision != libraryRevision)
        {
            return;
        }

        var previousPage = page;
        ApplyPlaylists(request, values, openId);
        if (refreshTracks || page != previousPage)
        {
            await RefreshTracks();
        }
    }

    private void ApplyPlaylists(long request, LibraryEntry[] values, long? openId = null)
    {
        // A server notification can finish before the save that requested opening a playlist.
        if (request < displayedPlaylistRequest)
        {
            if (!openId.HasValue || PlaylistList.ItemsSource is not LibraryEntry[] current)
            {
                return;
            }
            values = current;
        }
        else
        {
            displayedPlaylistRequest = request;
        }
        applying = true;
        try
        {
            SetPlaylists(values, openId);
        }
        finally
        {
            applying = false;
        }
    }

    private async Task RefreshTracks()
    {
        var runtime = core!;
        var revision = ++requestRevision;
        var selectedPage = page;
        TrackList? candidate = null;
        PlayQueue? snapshot = null;
        try
        {
            candidate = selectedPage switch
            {
                Page.Queue => (snapshot = runtime.Queue()).OpenTracks(),
                Page.Playlist when playlist is not null => await runtime.OpenPlaylist(playlist.Id),
                _ => await OpenBrowse(runtime, revision)
            };
            if (revision != requestRevision)
            {
                return;
            }
            if (snapshot is not null && shownQueue is not null && snapshot.HasSameEntries(shownQueue))
            {
                shownQueue.Dispose();
                shownQueue = snapshot;
                snapshot = null;
                foreach (var row in realizedTracks.Values)
                {
                    row.SetPlaying(PlayingId, shownQueue);
                }
                return;
            }
            RetireTrackItems();
            var previous = shown;
            shownQueue?.Dispose();
            shownQueue = snapshot;
            snapshot = null;
            shown = candidate;
            candidate = null;
            previous?.Dispose();
            trackItems = new PagedTracks(runtime, shown, pageReads, runtime.IsRemote, page == Page.Queue);
            TrackList.ItemsSource = trackItems;
        }
        catch (MusikcoreException exception) when (selectedPage == Page.Queue && exception.Status == Status.NotFound)
        {
            if (revision == requestRevision)
            {
                RetireTrackItems();
                shown?.Dispose();
                shown = null;
                shownQueue?.Dispose();
                shownQueue = null;
                trackItems = null;
                TrackList.ItemsSource = null;
            }
        }
        catch when (revision != requestRevision)
        {
            // superseded results cannot change the current screen.
        }
        finally
        {
            snapshot?.Dispose();
            candidate?.Dispose();
        }
    }

    private async Task<TrackList> OpenBrowse(Core runtime, int revision)
    {
        var selected = new[] { Selected(Genres), Selected(Artists), Selected(Albums) };
        TrackField[] fields = [TrackFields.Genre, TrackFields.Artist, TrackFields.Album];
        var selections = selected.Select((choice, index) => (choice, index))
            .Where(item => item.choice is not null)
            .Select(item => new CategorySelection(fields[item.index], item.choice!.Id)).ToArray();
        string text = SearchBox.Text.Trim();
        var result = await runtime.Search(text, sortOrder, selections);
        if (revision != requestRevision)
        {
            result.Dispose();
            return runtime.MakeResult([]);
        }
        RefreshCategoryPages(runtime, text, selected);
        if (!descending)
        {
            return result;
        }
        try
        {
            return MakeBrowseResult(runtime, result.GetIds());
        }
        finally
        {
            result.Dispose();
        }
    }
    private void SearchLoaded(object sender, RoutedEventArgs args)
    {
        var tree = SearchBox;
        var root = Microsoft.UI.Xaml.Media.VisualTreeHelper.GetChildrenCount(tree) != 0
            ? Microsoft.UI.Xaml.Media.VisualTreeHelper.GetChild(tree, 0) as FrameworkElement : null;
        if (root?.FindName("DeleteButton") is Button nativeClear)
        {
            nativeClear.Width = nativeClear.MinWidth = 0;
            nativeClear.Opacity = 0;
            nativeClear.IsHitTestVisible = false;
        }
    }

    private void ClearSearch(object sender, RoutedEventArgs args)
    {
        SearchBox.Text = "";
        SearchBox.Focus(FocusState.Programmatic);
    }

    private async void SearchChanged(object sender, TextChangedEventArgs args)
    {
        if (sender is not TextBox search || ClearSearchButton is null)
        {
            return;
        }
        bool hasText = search.Text.Length != 0;
        ClearSearchButton.Visibility = hasText ? Visibility.Visible : Visibility.Collapsed;
        SearchChrome.BorderBrush = (Microsoft.UI.Xaml.Media.Brush)Shell.Resources[string.IsNullOrWhiteSpace(search.Text) ? "Line" : "Accent"];
        if (applying || core is null || page != Page.Library)
        {
            return;
        }
        var revision = ++requestRevision;
        await Task.Delay(180);
        if (revision == requestRevision && core is not null)
        {
            await Run(RefreshTracks);
        }
    }

    private async void CategorySelected(object sender, SelectionChangedEventArgs args)
    {
        if (!applying && core is not null && page == Page.Library)
        {
            if (args.AddedItems.FirstOrDefault() is CategoryItem { Choice.Id: All })
            {
                await ResetCategoryFilters();
                return;
            }

            UpdateCategoryRanks();
            await Run(RefreshTracks);
        }
    }

    private async void CategoryClicked(object sender, ItemClickEventArgs args)
    {
        if (!applying && core is not null && page == Page.Library &&
            args.ClickedItem is CategoryItem { Choice.Id: All })
        {
            await ResetCategoryFilters();
        }
    }

    private Task ResetCategoryFilters()
    {
        bool hadFilters = categorySelectionOrder.Count != 0 || SearchBox.Text.Length != 0;
        applying = true;
        try
        {
            SearchBox.Text = "";
            foreach (var list in new[] { Genres, Artists, Albums })
            {
                if (list.Items.Count > 0)
                {
                    var all = list.Items[0];
                    list.SelectedItem = all;
                    list.ScrollIntoView(all, ScrollIntoViewAlignment.Leading);
                }
            }
            UpdateCategoryRanks();
        }
        finally
        {
            applying = false;
        }

        return hadFilters ? Run(RefreshTracks) : Task.CompletedTask;
    }

    private async void PlaylistSelected(object sender, SelectionChangedEventArgs args)
    {
        if (!applying && core is not null && PlaylistList.SelectedItem is LibraryEntry choice)
        {
            playlist = choice;
            SetPage(Page.Playlist);
            await Run(RefreshTracks);
        }
    }

    private void SetPage(Page next)
    {
        requestRevision++;
        ClearInsertionMarker();
        RetireTrackItems();
        trackItems = null;
        TrackList.ItemsSource = null;
        shown?.Dispose();
        shown = null;
        shownQueue?.Dispose();
        shownQueue = null;
        page = next;
        TrackList.SelectionMode = page == Page.Queue ? ListViewSelectionMode.Extended : ListViewSelectionMode.Single;
        UpdateColumnHeaders();
        PageTitle.Text = next switch { Page.Queue => "Play queue", Page.Playlist => playlist?.Name ?? "Playlist", _ => "Library" };
        CategorySplitter.Visibility = Categories.Visibility = SearchChrome.Visibility = next == Page.Library ? Visibility.Visible : Visibility.Collapsed;
        if (next != Page.Playlist)
        {
            playlist = null;
            PlaylistList.SelectedItem = null;
        }
    }

    private async void ShowLibrary(object sender, RoutedEventArgs args)
    {
        if (core is not null)
        {
            SetPage(Page.Library);
            await Run(RefreshTracks);
        }
    }

    private void ClearQueue(object sender, RoutedEventArgs args) => Try(() => core?.ClearQueue());

    private int[] SelectedQueueRows() => TrackList.SelectedRanges
        .SelectMany(range => Enumerable.Range(range.FirstIndex, (int)range.Length)).ToArray();

    private void RemoveQueueSelection()
    {
        if (shownQueue is { } snapshot && SelectedQueueRows() is { Length: > 0 } positions)
        {
            Try(() => core?.RemoveQueueRows(snapshot, positions));
        }
    }

    private async void ShowQueue(object sender, RoutedEventArgs args)
    {
        if (core is not null)
        {
            SetPage(Page.Queue);
            await Run(RefreshTracks);
        }
    }

    private void TrackDoubleTapped(object sender, DoubleTappedRoutedEventArgs args)
    {
        if (DropRow<TrackRow>(args.OriginalSource) is { } row)
        {
            args.Handled = true;
            PlayRow(row);
        }
    }

    private void PlaySelected()
    {
        if (TrackList.SelectedItem is TrackRow row)
        {
            PlayRow(row);
        }
    }

    private void PlayRow(TrackRow row)
    {
        if (core is null || !row.IsLoaded || row.Track.Unavailable || row.Result != shown)
        {
            return;
        }

        Try(() =>
        {
            if (page == Page.Queue)
            {
                if (shownQueue is not null)
                {
                    core.PlayQueueEntry(shownQueue, row.Track.Row);
                }
            }
            else
            {
                core.Play(row.Result, row.Track.Row, row.Track.Id);
            }
        });
    }

    private async void PlayPause(object sender, RoutedEventArgs args)
    {
        if (core is null)
        {
            return;
        }
        await Run(async () =>
        {
            if (core.GetPlaybackState().TransportState == PlaybackTransportState.Stopped)
            {
                var visible = trackItems;
                if (visible is { Count: > 0 } &&
                    (TrackList.SelectedItem as TrackRow ?? visible[0] as TrackRow) is { } row)
                {
                    await visible.Load(row);
                    PlayRow(row);
                }
            }
            else
            {
                core.Control(PlaybackCommand.TogglePause);
            }
        });
    }
    private void Previous(object sender, RoutedEventArgs args) => Control(PlaybackCommand.Previous);
    private void Next(object sender, RoutedEventArgs args) => Control(PlaybackCommand.Next);
    private void Mute(object sender, RoutedEventArgs args)
    {
        Control(PlaybackCommand.ToggleMute);
        UpdatePlayer(false);
    }
    private void ToggleRepeat(object sender, RoutedEventArgs args) => Control(PlaybackCommand.ToggleRepeat);
    private void ToggleShuffle(object sender, RoutedEventArgs args) => Control(PlaybackCommand.ToggleShuffle);
    private void Control(PlaybackCommand command) => Try(() => core?.Control(command));

    private void SeekChanged(object sender, Microsoft.UI.Xaml.Controls.Primitives.RangeBaseValueChangedEventArgs args)
    {
        if (!updatingPlayer && Progress.IsEnabled)
        {
            Try(() => core?.Seek(TimeSpan.FromSeconds(args.NewValue)));
        }
    }

    private void VolumeChanged(object sender, Microsoft.UI.Xaml.Controls.Primitives.RangeBaseValueChangedEventArgs args)
    {
        if (!updatingPlayer)
        {
            Try(() => core?.SetVolume(args.NewValue / 100));
        }
    }

    private void UpdatePlayer(bool includeMetadata = true)
    {
        if (core is null)
        {
            return;
        }
        Try(() =>
        {
            var state = core.GetPlaybackState();
            var now = includeMetadata ? core.GetTrackMetadata() : null;
            SetSpectrumPlaying(state.TransportState == PlaybackTransportState.Playing);
            // playback events are sparse between track transitions; sample only while the progress bar can move.
            if (state.TransportState == PlaybackTransportState.Playing && !positionTimer.IsRunning)
            {
                positionTimer.Start();
            }
            else if (state.TransportState != PlaybackTransportState.Playing && positionTimer.IsRunning)
            {
                positionTimer.Stop();
            }
            updatingPlayer = true;
            try
            {
                if (now is not null)
                {
                    HighlightPlaying(now);
                    PlayerTitle.Text = now.Title.Length == 0 ? "" : " " + now.Title;
                    PlayerBy.Text = now.Artist.Length == 0 ? "" : " by ";
                    PlayerArtist.Text = now.Artist;
                    PlayerFrom.Text = now.Album.Length == 0 ? "" : " from ";
                    PlayerAlbum.Text = now.Album;
                }
                PlayerStatus.Text = state.Stream == StreamState.OpenFailed ? "Playback failed"
                    : state.Stream == StreamState.Buffering ? "Buffering…" : state.TransportState switch
                    {
                        PlaybackTransportState.Paused => "Paused",
                        PlaybackTransportState.Playing => "Playing",
                        _ => "Ready to play"
                    };
                SetIcon(PlayGlyph, state.TransportState == PlaybackTransportState.Playing ? "media-playback-pause" : "media-playback-start");
                SetIcon(RepeatIcon, state.Repeat == RepeatMode.Track ? "media-playlist-repeat-song" : "media-playlist-repeat");
                Progress.IsEnabled = state.Duration > 0;
                Progress.Maximum = Math.Max(1, state.Duration);
                Progress.Value = Math.Clamp(state.Position, 0, Progress.Maximum);
                Volume.Value = state.Volume * 100;
                var muteLabel = state.Muted ? "Unmute" : "Mute";
                SetIcon(MuteIcon, state.Muted ? "audio-volume-muted" : "audio-volume-high");
                Microsoft.UI.Xaml.Automation.AutomationProperties.SetName(MuteButton, muteLabel);
                ToolTipService.SetToolTip(MuteButton, muteLabel);
                Elapsed.Text = Time(state.Position);
                Total.Text = Time(state.Duration);
            }
            finally
            {
                updatingPlayer = false;
            }
            if (now is not null)
            {
                _ = ShowArtwork(now);
            }
        });
    }

    private async Task ShowArtwork(NowPlaying playing)
    {
        var key = (playing.LibraryUuid, playing.ThumbnailId);
        if (core is null || artworkKey == key)
        {
            return;
        }
        var runtime = core;
        artworkKey = key;
        var revision = ++artworkRevision;
        CoverImage.Source = null;
        TransportArtwork.Visibility = Visibility.Collapsed;
        if (playing.LibraryUuid is null || playing.ThumbnailId <= 0)
        {
            return;
        }

        try
        {
            var directory = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),
                "musikcube-winui", "artwork");
            Directory.CreateDirectory(directory);
            var cacheKey = $"{playing.LibraryUuid}:{playing.ThumbnailId}";
            var hash = Convert.ToHexString(SHA256.HashData(Encoding.UTF8.GetBytes(cacheKey)));
            var path = Path.Combine(directory, hash + ".image");
            byte[] bytes;
            if (File.Exists(path))
            {
                bytes = await File.ReadAllBytesAsync(path);
            }
            else
            {
                bytes = await runtime.Cover(playing);
                await File.WriteAllBytesAsync(path, bytes);
            }

            using var stream = new Windows.Storage.Streams.InMemoryRandomAccessStream();
            using var writer = new Windows.Storage.Streams.DataWriter(stream);
            writer.WriteBytes(bytes);
            await writer.StoreAsync();
            stream.Seek(0);
            var image = new BitmapImage { DecodePixelWidth = 144 };
            await image.SetSourceAsync(stream);
            if (revision == artworkRevision)
            {
                CoverImage.Source = image;
                TransportArtwork.Visibility = Visibility.Visible;
            }
        }
        catch (Exception)
        {
            // Artwork is optional. Keep the transport compact when it is unavailable.
        }
    }

    private void DismissFeedback()
    {
        playlistNoticeTimer.Stop();
        Feedback.Visibility = Visibility.Collapsed;
    }

    private void CloseFeedback(object sender, RoutedEventArgs args) => DismissFeedback();

    private void Report(string message, InfoBarSeverity severity = InfoBarSeverity.Warning)
    {
        playlistNoticeTimer.Stop();
        var color = severity switch
        {
            InfoBarSeverity.Error => Microsoft.UI.ColorHelper.FromArgb(255, 104, 47, 36),
            InfoBarSeverity.Warning => Microsoft.UI.ColorHelper.FromArgb(255, 86, 67, 38),
            InfoBarSeverity.Success => Microsoft.UI.ColorHelper.FromArgb(255, 62, 66, 36),
            _ => Microsoft.UI.ColorHelper.FromArgb(255, 60, 56, 54)
        };
        Feedback.Background = new Microsoft.UI.Xaml.Media.SolidColorBrush(color);
        FeedbackMessage.Text = message;
        Feedback.Visibility = Visibility.Visible;
        Microsoft.UI.Xaml.Automation.Peers.FrameworkElementAutomationPeer.FromElement(FeedbackMessage)?
            .RaiseAutomationEvent(Microsoft.UI.Xaml.Automation.Peers.AutomationEvents.LiveRegionChanged);
    }

    private async Task Run(Func<Task> action)
    {
        try
        {
            await action();
        }
        catch (Exception exception)
        {
            Report(exception.Message, InfoBarSeverity.Error);
        }
    }

    private void Try(Action action)
    {
        try
        {
            action();
        }
        catch (Exception exception)
        {
            Report(exception.Message, InfoBarSeverity.Error);
        }
    }

    private static string Time(double seconds) =>
        TimeSpan.FromSeconds(Math.Max(0, seconds)).ToString(seconds >= 3600 ? "h\\:mm\\:ss" : "m\\:ss", CultureInfo.InvariantCulture);

}
