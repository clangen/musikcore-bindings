using System.ComponentModel;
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
    private TrackResult? shown;
    private NowPlaying? nowPlaying;
    private Choice[] genres = [], artists = [], albums = [];
    private readonly List<ListView> facetSelectionOrder = [];
    private static readonly string[] FacetRankBrushes = ["Accent", "SecondFacet", "ThirdFacet"];
    private Album[] covers = [];
    private Choice? playlist;
    private Page page;
    private bool applying, updatingPlayer;
    private int catalogRevision, requestRevision, artworkRevision;
    private bool indexCatalogDirty, indexRefreshInFlight, sawIndexProgress, scanFinished;
    private readonly Microsoft.UI.Dispatching.DispatcherQueueTimer indexRefreshTimer;
    private readonly Microsoft.UI.Dispatching.DispatcherQueueTimer visualizerStatusTimer;
    private string artworkAlbum = "", artworkArtist = "";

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
        indexRefreshTimer.Tick += (_, _) => RefreshIndexedCatalog();
        visualizerStatusTimer = DispatcherQueue.CreateTimer();
        visualizerStatusTimer.Interval = TimeSpan.FromMilliseconds(400);
        visualizerStatusTimer.Tick += (_, _) => UpdateVisualizerButton();
        positionTimer = DispatcherQueue.CreateTimer();
        positionTimer.Interval = TimeSpan.FromMilliseconds(250);
        positionTimer.Tick += (_, _) => UpdatePlayer(false);
        TrackList.KeyDown += (_, args) =>
        {
            if (args.Key == Windows.System.VirtualKey.Enter)
            {
                args.Handled = true;
                PlaySelected();
            }
        };
        Shell.Loaded += Start;
        Closed += (_, _) =>
        {
            requestRevision++;
            catalogRevision++;
            artworkRevision++;
            playlistNoticeTimer.Stop();
            indexRefreshTimer.Stop();
            visualizerStatusTimer.Stop();
            positionTimer.Stop();
            spectrumTimer?.Stop();
            RetireTrackItems();
            shown?.Dispose();
            shown = null;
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
            Facets.Height = Math.Clamp(height, MinimumCategoryHeight, CategoryLimit(args.NewSize.Height));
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
            core.IndexerUpdated += HandleIndexUpdate;
            if (core.IndexerState() == IndexerState.Indexing)
            {
                HandleIndexUpdate(IndexerEvent.Started, 0);
            }
            Try(() => SetToolActive(EqualizerButton, "Equalizer", core.Equalizer().Enabled));
            await LoadTrackDragIcon();
            UpdatePlayer();
            await RefreshCatalog();
            if (core is { IsRemote: false } runtime && runtime.IndexPaths().Count == 0)
            {
                await OpenIndexerDialog();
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
        indexCatalogDirty = change != IndexerEvent.Started;
        if (scanFinished)
        {
            indexRefreshTimer.Stop();
            DispatcherQueue.TryEnqueue(RefreshIndexedCatalog);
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
                DispatcherQueue.TryEnqueue(RefreshIndexedCatalog);
            }
        }
    }

    private async void RefreshIndexedCatalog()
    {
        if (!indexCatalogDirty || indexRefreshInFlight || core is not { IsRemote: false })
        {
            return;
        }

        indexCatalogDirty = false;
        indexRefreshInFlight = true;
        try
        {
            await Run(() => RefreshCatalog());
        }
        finally
        {
            indexRefreshInFlight = false;
            if (scanFinished && indexCatalogDirty)
            {
                DispatcherQueue.TryEnqueue(RefreshIndexedCatalog);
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

    private async Task RefreshCatalog(bool refreshTracks = true)
    {
        var runtime = core!;
        var revision = ++catalogRevision;
        if (refreshTracks)
        {
            requestRevision++;
        }
        var genreTask = Optional(runtime.Categories(TrackFields.Genre));
        var artistTask = Optional(runtime.Categories(TrackFields.Artist));
        var albumTask = Optional(runtime.Categories(TrackFields.Album));
        var coverTask = Optional(runtime.Albums());
        var listTask = Optional(runtime.Playlists());
        try
        {
            await Task.WhenAll(genreTask, artistTask, albumTask, coverTask, listTask);
        }
        catch when (revision != catalogRevision)
        {
            return;
        }
        if (revision != catalogRevision)
        {
            return;
        }

        genres = await genreTask;
        artists = await artistTask;
        albums = await albumTask;
        covers = await coverTask;
        applying = true;
        try
        {
            if (refreshTracks || string.IsNullOrWhiteSpace(SearchBox.Text))
            {
                SetFacet(Genres, "All genres", genres, Selected(Genres)?.Id);
                SetFacet(Artists, "All artists", artists, Selected(Artists)?.Id);
                SetFacet(Albums, "All albums", albums, Selected(Albums)?.Id);
                UpdateFacetRanks();
            }
            SetPlaylists(await listTask);
        }
        finally
        {
            applying = false;
        }
        artworkAlbum = "";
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

    private sealed class FacetItem(Choice choice) : INotifyPropertyChanged
    {
        private bool playing;
        internal Choice Choice { get; } = choice;
        public string Name => Choice.Name;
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
        list.SelectedItem is FacetItem { Choice.Id: not All } item ? item.Choice : null;

    private string PlayingFacet(ListView list) =>
        (list == Genres ? nowPlaying?.Genre : list == Artists ? nowPlaying?.Artist : nowPlaying?.Album) ?? "";

    private void UpdateFacetRanks()
    {
        facetSelectionOrder.RemoveAll(list => Selected(list) is null);
        foreach (var (list, outline) in new[]
        {
            (Genres, GenreFacetOutline), (Artists, ArtistFacetOutline), (Albums, AlbumFacetOutline)
        })
        {
            int rank = facetSelectionOrder.IndexOf(list);
            if (rank < 0 && Selected(list) is not null)
            {
                rank = facetSelectionOrder.Count;
                facetSelectionOrder.Add(list);
            }

            outline.BorderBrush = rank < 0 ? null : (Microsoft.UI.Xaml.Media.Brush)Shell.Resources[FacetRankBrushes[rank]];
            Microsoft.UI.Xaml.Automation.AutomationProperties.SetItemStatus(list,
                rank < 0 ? "" : $"Filter {rank + 1} in selection order");
        }
    }

    private void SetFacet(ListView list, string label, IEnumerable<Choice> values, long? selected)
    {
        Choice[] choices = [new(All, label), ..values];
        var options = list.ItemsSource as FacetItem[];
        bool replaced = options is null || !options.Select(item => item.Choice).SequenceEqual(choices);
        if (replaced)
        {
            options = choices.Select(choice => new FacetItem(choice)).ToArray();
            var name = PlayingFacet(list);
            foreach (var option in options)
            {
                option.SetPlaying(name);
            }
            list.ItemsSource = options;
        }
        var next = options!.FirstOrDefault(item => item.Choice.Id == selected) ?? options![0];
        if (!ReferenceEquals(list.SelectedItem, next))
        {
            list.SelectedItem = next;
        }
        if (replaced && next.Choice.Id != All)
        {
            list.DispatcherQueue.TryEnqueue(() =>
            {
                if (ReferenceEquals(list.SelectedItem, next))
                {
                    list.ScrollIntoView(next);
                }
            });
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
            row.SetPlaying(now.Id);
        }
        foreach (var list in new[] { Genres, Artists, Albums })
        {
            if (list.ItemsSource is FacetItem[] options)
            {
                var name = PlayingFacet(list);
                foreach (var option in options)
                {
                    option.SetPlaying(name);
                }
            }
        }
    }

    private void SetPlaylists(Choice[] values)
    {
        var selectedId = playlist?.Id;
        if (PlaylistList.ItemsSource is Choice[] current && current.SequenceEqual(values))
        {
            values = current;
        }
        else
        {
            PlaylistList.ItemsSource = values;
        }
        playlist = values.FirstOrDefault(item => item.Id == selectedId);
        PlaylistList.SelectedItem = playlist;
        if (page == Page.Playlist)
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

    private async Task ReloadPlaylists(bool refreshTracks = true)
    {
        var values = await Optional(core!.Playlists());
        applying = true;
        try
        {
            SetPlaylists(values);
        }
        finally
        {
            applying = false;
        }
        if (refreshTracks)
        {
            await RefreshTracks();
        }
    }

    private async Task RefreshTracks()
    {
        var runtime = core!;
        var revision = ++requestRevision;
        var selectedPage = page;
        TrackResult? candidate = null;
        try
        {
            candidate = selectedPage switch
            {
                Page.Queue => runtime.Queue(),
                Page.Playlist when playlist is not null => await runtime.OpenPlaylist(playlist.Id),
                _ => await OpenBrowse(runtime, revision)
            };
            if (revision != requestRevision)
            {
                return;
            }
            if (selectedPage == Page.Queue && shown is not null && candidate.GetIds().SequenceEqual(shown.GetIds()))
            {
                return;
            }
            RetireTrackItems();
            var previous = shown;
            shown = candidate;
            candidate = null;
            previous?.Dispose();
            trackItems = new PagedTracks(runtime, shown, pageReads, runtime.IsRemote);
            TrackList.ItemsSource = trackItems;
        }
        catch (MusikcoreException exception) when (selectedPage == Page.Queue && exception.Status == Status.NotFound)
        {
            if (revision == requestRevision)
            {
                RetireTrackItems();
                shown?.Dispose();
                shown = null;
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
            candidate?.Dispose();
        }
    }

    private async Task<TrackResult> OpenBrowse(Core runtime, int revision)
    {
        var genre = Selected(Genres);
        var artist = Selected(Artists);
        var album = Selected(Albums);
        var order = sortOrder;
        string query = SearchBox.Text.Trim();
        var selections = new[] { (TrackFields.Genre, genre), (TrackFields.Artist, artist), (TrackFields.Album, album) };
        var matches = new HashSet<long>?[selections.Length];
        var search = await runtime.Search(query, order);
        var keepSearch = false;
        try
        {
            for (int i = 0; i < selections.Length && revision == requestRevision; i++)
            {
                var (field, selected) = selections[i];
                if (selected is not null)
                {
                    using var category = await runtime.OpenCategory(field, selected.Id, order);
                    matches[i] = category.GetIds().ToHashSet();
                }
            }

            long[]? ids = null;
            long[] ReadIds() => ids ??= search.GetIds();
            long[] FilterExcept(int omitted) => ReadIds().Where(id =>
                (omitted == 0 || matches[0]?.Contains(id) != false) &&
                (omitted == 1 || matches[1]?.Contains(id) != false) &&
                (omitted == 2 || matches[2]?.Contains(id) != false)).ToArray();

            async Task<Choice[]> FilterNames(int facet, Choice[] choices, Func<Track, string> readName)
            {
                var candidates = FilterExcept(facet);
                if (query.Length == 0 && candidates.Length == ReadIds().Length)
                {
                    return choices;
                }

                using var result = runtime.MakeResult(candidates);
                var names = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
                for (int offset = 0; offset < candidates.Length && revision == requestRevision; offset += 500)
                {
                    foreach (var row in await runtime.Read(result, offset, 500))
                    {
                        names.Add(readName(row));
                    }
                }
                return choices.Where(choice => names.Contains(choice.Name)).ToArray();
            }

            if (revision != requestRevision)
            {
                return runtime.MakeResult([]);
            }
            bool unfiltered = selections.All(selection => selection.Item2 is null);
            if (query.Length == 0 && unfiltered)
            {
                ApplyFacets(genres, artists, albums);
                return descending ? MakeBrowseResult(runtime, ReadIds()) : KeepSearch();
            }

            void ApplyFacets(Choice[] genreChoices, Choice[] artistChoices, Choice[] albumChoices)
            {
                applying = true;
                try
                {
                    // Keep the current choices visible even when a search returns no tracks.
                    SetFacet(Genres, "All genres", KeepSelection(genreChoices, genre), genre?.Id);
                    SetFacet(Artists, "All artists", KeepSelection(artistChoices, artist), artist?.Id);
                    SetFacet(Albums, "All albums", KeepSelection(albumChoices, album), album?.Id);
                    UpdateFacetRanks();
                }
                finally
                {
                    applying = false;
                }
            }

            var facets = await runtime.Facets(query, [genre, artist, album], () => revision == requestRevision);
            if (revision != requestRevision)
            {
                return runtime.MakeResult([]);
            }
            if (facets is not null)
            {
                ApplyFacets(facets[0], facets[1], facets[2]);
                return unfiltered && !descending ? KeepSearch() : MakeBrowseResult(runtime, FilterExcept(-1));
            }

            var availableGenres = genres;
            var genreCandidates = FilterExcept(0);
            if (query.Length != 0 || genreCandidates.Length != ReadIds().Length)
            {
                var candidateIds = genreCandidates.ToHashSet();
                var available = new List<Choice>();
                foreach (var choice in genres)
                {
                    if (revision != requestRevision || candidateIds.Count == 0)
                    {
                        break;
                    }
                    using var category = await runtime.OpenCategory(TrackFields.Genre, choice.Id, order);
                    if (category.GetIds().Any(candidateIds.Contains))
                    {
                        available.Add(choice);
                    }
                }
                availableGenres = available.ToArray();
            }
            var availableArtists = await FilterNames(1, artists, row => row.Artist);
            var availableAlbums = await FilterNames(2, albums, row => row.Album);
            if (revision != requestRevision)
            {
                return runtime.MakeResult([]);
            }

            ApplyFacets(availableGenres, availableArtists, availableAlbums);
            return MakeBrowseResult(runtime, FilterExcept(-1));
        }
        finally
        {
            if (!keepSearch)
            {
                search.Dispose();
            }
        }

        TrackResult KeepSearch()
        {
            keepSearch = true;
            return search;
        }
    }

    private static IEnumerable<Choice> KeepSelection(Choice[] choices, Choice? selected) =>
        selected is not null && !choices.Any(choice => choice.Id == selected.Id) ? [selected, .. choices] : choices;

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

    private async void FacetSelected(object sender, SelectionChangedEventArgs args)
    {
        if (!applying && core is not null && page == Page.Library)
        {
            if (args.AddedItems.FirstOrDefault() is FacetItem { Choice.Id: All })
            {
                await ResetFacetFilters();
                return;
            }

            UpdateFacetRanks();
            await Run(RefreshTracks);
        }
    }

    private async void FacetClicked(object sender, ItemClickEventArgs args)
    {
        if (!applying && core is not null && page == Page.Library &&
            args.ClickedItem is FacetItem { Choice.Id: All })
        {
            await ResetFacetFilters();
        }
    }

    private Task ResetFacetFilters()
    {
        bool hadFilters = facetSelectionOrder.Count != 0 || SearchBox.Text.Length != 0;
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
            UpdateFacetRanks();
        }
        finally
        {
            applying = false;
        }

        return hadFilters ? Run(RefreshTracks) : Task.CompletedTask;
    }

    private async void PlaylistSelected(object sender, SelectionChangedEventArgs args)
    {
        if (!applying && core is not null && PlaylistList.SelectedItem is Choice choice)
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
        page = next;
        UpdateColumnHeaders();
        PageTitle.Text = next switch { Page.Queue => "Play queue", Page.Playlist => playlist?.Name ?? "Playlist", _ => "Library" };
        CategorySplitter.Visibility = Facets.Visibility = SearchChrome.Visibility = next == Page.Library ? Visibility.Visible : Visibility.Collapsed;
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
        if (core is null || !row.IsLoaded || row.Result != shown)
        {
            return;
        }

        Try(() =>
        {
            if (page == Page.Queue)
            {
                core.PlayQueueRow(row.Track.Row, row.Track.Id);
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
            if (core.GetPlaybackSnapshot().State == PlaybackState.Stopped)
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
            var state = core.GetPlaybackSnapshot();
            var now = includeMetadata ? core.GetTrackMetadata() : null;
            SetSpectrumPlaying(state.State == PlaybackState.Playing);
            // playback events are sparse between track transitions; sample only while the progress bar can move.
            if (state.State == PlaybackState.Playing && !positionTimer.IsRunning)
            {
                positionTimer.Start();
            }
            else if (state.State != PlaybackState.Playing && positionTimer.IsRunning)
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
                    : state.Stream == StreamState.Buffering ? "Buffering…" : state.State switch
                {
                    PlaybackState.Paused => "Paused",
                    PlaybackState.Playing => "Playing",
                    _ => "Ready to play"
                };
                PlayGlyph.Glyph = state.State == PlaybackState.Playing ? "\uE769" : "\uE768";
                Progress.IsEnabled = state.Duration > 0;
                Progress.Maximum = Math.Max(1, state.Duration);
                Progress.Value = Math.Clamp(state.Position, 0, Progress.Maximum);
                Volume.Value = state.Volume * 100;
                var muteLabel = state.Muted ? "Unmute" : "Mute";
                MuteIcon.Glyph = state.Muted ? "\uE74F" : "\uE767";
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
                _ = ShowArtwork(now.Album, now.Artist);
            }
        });
    }

    private async Task ShowArtwork(string album, string artist)
    {
        if (core is null || (artworkAlbum == album && artworkArtist == artist))
        {
            return;
        }
        var runtime = core;
        artworkAlbum = album;
        artworkArtist = artist;
        var revision = ++artworkRevision;
        CoverImage.Source = null;
        TransportArtwork.Visibility = Visibility.Collapsed;
        var chosen = covers.FirstOrDefault(item => item.Cover > 0 && item.Name == album && item.Artist == artist);
        var albumMatches = covers.Where(item => item.Cover > 0 && item.Name == album).Take(2).ToArray();
        if (chosen is null && albumMatches.Length == 1)
        {
            chosen = albumMatches[0];
        }
        if (chosen is null)
        {
            return;
        }

        try
        {
            var directory = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),
                "musikcube-winui", "artwork");
            Directory.CreateDirectory(directory);
            var cacheKey = $"{runtime.CatalogKey}:{chosen.Cover}:{chosen.Name}:{chosen.Artist}";
            var hash = Convert.ToHexString(SHA256.HashData(Encoding.UTF8.GetBytes(cacheKey)));
            var path = Path.Combine(directory, hash + ".image");
            byte[] bytes;
            if (File.Exists(path))
            {
                bytes = await File.ReadAllBytesAsync(path);
            }
            else
            {
                bytes = await runtime.Cover(chosen.Cover);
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
