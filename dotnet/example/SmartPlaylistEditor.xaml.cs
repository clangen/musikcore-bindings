using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media;
using Musikcore;

namespace Musikcube.WinUI;

public sealed partial class SmartPlaylistEditor : ContentDialog
{
    private readonly Context context;
    private readonly Library library;
    private readonly long? target;
    private SmartPlaylistDefinition? definition;
    private TrackPredicateQuerySchema schema = null!;
    private SmartRule.Group root = null!;
    private readonly List<PlaylistOwner> owners = [];
    private PlaylistOwner owner;
    private TrackSort order;
    private TrackPredicateQuery? draft;
    private CancellationTokenSource? pending;
    private bool ready;
    private bool saving;
    private bool reloadDefinition;

    internal long? SavedId { get; private set; }

    internal SmartPlaylistEditor(Context context, Library library, long? target)
    {
        InitializeComponent();
        this.context = context;
        this.library = library;
        this.target = target;

        Title = target.HasValue ? "Edit smart playlist" : "New smart playlist";
        PrimaryButtonText = target.HasValue ? "Save" : "Create";
        PlaylistName.TextChanged += (_, _) => UpdateSaveButton();
        SourcePicker.SelectionChanged += SourceChanged;
        OrderPicker.SelectionChanged += (_, _) =>
        {
            if (ready && OrderPicker.SelectedIndex >= 0)
            {
                order = schema.Orders[OrderPicker.SelectedIndex];
                ValidateDraft();
            }
        };
        Limited.Click += (_, _) =>
        {
            TrackLimit.IsEnabled = Limited.IsChecked == true;
            ValidateDraft();
        };
        TrackLimit.TextChanged += (_, _) => ValidateDraft();
        Opened += (_, _) =>
        {
            XamlRoot.Changed += RootChanged;
            if (ready)
            {
                PlaylistName.Focus(FocusState.Programmatic);
                PlaylistName.SelectAll();
            }
        };
    }

    internal async Task<ContentDialogResult> ShowEditorAsync()
    {
        // Start loading before the opening animation. Local definitions can
        // populate immediately and slow remote reads remain cancellable.
        ResizeEditor();
        _ = LoadEditor(true);
        return await ShowAsync();
    }

    private void ResizeEditor()
    {
        PanelRoot.Width = Math.Clamp(XamlRoot.Size.Width - 96, 420, 740);
        RuleScroll.Height = Math.Clamp(XamlRoot.Size.Height - 410, 110, 240);
    }

    private void RootChanged(XamlRoot sender, XamlRootChangedEventArgs args) => ResizeEditor();

    private void EditorClosing(ContentDialog sender, ContentDialogClosingEventArgs args)
    {
        if (saving)
        {
            args.Cancel = true;
            return;
        }
        ready = false;
        XamlRoot.Changed -= RootChanged;
        CancelPending();
    }

    // A source change supersedes any outstanding count. A result may have
    // completed on the native side before its UI continuation runs.
    private void CancelPending()
    {
        pending?.Cancel();
        pending?.Dispose();
        pending = null;
    }

    private CancellationToken BeginRequest()
    {
        CancelPending();
        pending = new CancellationTokenSource();
        return pending.Token;
    }

    private async void SourceChanged(object sender, SelectionChangedEventArgs args)
    {
        if (SourcePicker.IsEnabled && SourcePicker.SelectedIndex >= 0 && owner != owners[SourcePicker.SelectedIndex])
        {
            owner = owners[SourcePicker.SelectedIndex];
            await LoadEditor(false);
        }
    }

    private async void ReloadClicked(object sender, RoutedEventArgs args) => await LoadEditor(reloadDefinition);

    private async Task LoadEditor(bool readDefinition)
    {
        var token = BeginRequest();
        ready = false;
        reloadDefinition = readDefinition;
        IsPrimaryButtonEnabled = false;
        Reload.Visibility = Visibility.Collapsed;
        EnableFields(false);
        ShowMessage("Loading rules…");
        try
        {
            if (readDefinition)
            {
                var sources = await context.GetLibrarySourcesAsync(library, token);
                token.ThrowIfCancellationRequested();
                definition = target is long id
                    ? await context.ReadSmartPlaylistDefinitionAsync(id, library, token)
                    : null;
                token.ThrowIfCancellationRequested();
                owner = definition?.Playlist.Owner ?? PlaylistOwner.Global;
                BindSources(sources);
            }

            var loaded = await context.GetTrackPredicateQuerySchemaAsync(owner, library, token);
            token.ThrowIfCancellationRequested();
            if (loaded.Fields.Count == 0 || loaded.Orders.Count == 0)
            {
                throw new InvalidDataException("This library did not provide any playlist rules or sort orders.");
            }

            schema = loaded;
            if (readDefinition)
            {
                var query = definition?.Playlist.Query;
                PlaylistName.Text = definition?.Playlist.Name ?? "";
                root = query is null
                    ? new SmartRule.Group { Children = { SmartRule.Condition.Blank(schema) } }
                    : SmartRule.Load(query.Predicate, schema);
                order = query?.Order ?? schema.Orders[0];
                TrackLimit.IsEnabled = query?.MaxTracks.HasValue == true;
                Limited.IsChecked = TrackLimit.IsEnabled;
                TrackLimit.Text = (query?.MaxTracks ?? 50).ToString();
            }

            OrderPicker.ItemsSource = schema.Orders.Select(OrderLabel).ToArray();
            OrderPicker.SelectedIndex = schema.Orders.ToList().IndexOf(order);
            RenderRules();
            EnableFields(true);
            ready = true;
            ValidateDraft(immediate: true);
            if (readDefinition)
            {
                PlaylistName.Focus(FocusState.Programmatic);
                PlaylistName.SelectAll();
            }
        }
        catch (OperationCanceledException) when (token.IsCancellationRequested) { }
        catch (Exception error)
        {
            if (!token.IsCancellationRequested)
            {
                // An unavailable source should never trap the user on that source.
                SourcePicker.IsEnabled = !readDefinition;
                ShowMessage(error.Message, error: true);
                Reload.Content = "Retry";
                Reload.Visibility = Visibility.Visible;
            }
        }
    }

    private void BindSources(IReadOnlyList<LibrarySource> sources)
    {
        owners.Clear();
        owners.Add(PlaylistOwner.Global);
        var labels = new List<string> { "All sources" };
        foreach (var source in sources)
        {
            owners.Add(new PlaylistOwner(source.Id));
            labels.Add(source.Label);
        }
        if (!owners.Contains(owner))
        {
            owners.Add(owner);
            labels.Add($"Unavailable source ({owner.SourceId})");
        }
        SourcePicker.ItemsSource = labels;
        SourcePicker.SelectedIndex = owners.IndexOf(owner);
    }

    private void EnableFields(bool enabled)
    {
        PlaylistName.IsEnabled = SourcePicker.IsEnabled = RuleHeader.IsHitTestVisible = enabled;
        RuleScroll.IsEnabled = Limited.IsEnabled = OrderPicker.IsEnabled = enabled;
        TrackLimit.IsEnabled = enabled && Limited.IsChecked == true;
        foreach (var control in RuleHeader.Children.OfType<Control>())
        {
            control.IsEnabled = enabled && (root.Children.Count != 0 || control is Button);
        }
    }

    private void ShowMessage(string message, bool error = false)
    {
        Feedback.Text = message;
        if (error)
        {
            Feedback.Foreground = new SolidColorBrush(Microsoft.UI.ColorHelper.FromArgb(255, 255, 155, 110));
        }
        else
        {
            Feedback.ClearValue(TextBlock.ForegroundProperty);
        }
    }

    private void UpdateSaveButton() =>
        IsPrimaryButtonEnabled = ready && !saving && draft is not null && !string.IsNullOrWhiteSpace(PlaylistName.Text);

    private void ValidateDraft(bool immediate = false)
    {
        if (!ready || saving)
        {
            return;
        }

        CancelPending();
        draft = null;
        UpdateSaveButton();
        var predicate = root.BuildRoot(schema, out var problem);
        Highlight(problem?.Rule);
        if (problem is not null)
        {
            ShowMessage(problem.Message);
            return;
        }
        if (!schema.Orders.Contains(order))
        {
            ShowMessage("Choose an available sort order.");
            return;
        }

        int? limit = null;
        if (Limited.IsChecked == true)
        {
            if (!int.TryParse(TrackLimit.Text, out int count) || count <= 0)
            {
                ShowMessage("Enter a positive whole number for the track limit.");
                return;
            }
            limit = count;
        }

        draft = new TrackPredicateQuery(predicate!, order, limit);
        UpdateSaveButton();
        ShowMessage("Counting tracks…");
        _ = CountTracks(draft, BeginRequest(), immediate);
    }

    private async Task CountTracks(TrackPredicateQuery query, CancellationToken token, bool immediate)
    {
        try
        {
            if (!immediate)
            {
                await Task.Delay(300, token);
            }
            using var tracks = await context.OpenTrackPredicateQueryAsync(query, owner, library, token);
            if (!token.IsCancellationRequested)
            {
                ShowMessage(tracks.Count == 1 ? "1 track" : $"{tracks.Count:N0} tracks");
            }
        }
        catch (Exception error)
        {
            if (!token.IsCancellationRequested)
            {
                ShowMessage(error.Message, error: true);
            }
        }
    }

    private async void Save(ContentDialog sender, ContentDialogButtonClickEventArgs args)
    {
        if (!ready || draft is null || saving)
        {
            args.Cancel = true;
            return;
        }

        var deferral = args.GetDeferral();
        saving = true;
        CancelPending();
        PanelRoot.IsHitTestVisible = false;
        EnableFields(false);
        ShowMessage("Saving…");
        try
        {
            var playlist = new SmartPlaylist(PlaylistName.Text.Trim(), draft, owner);
            SavedId = definition is null
                ? await context.CreateSmartPlaylistAsync(playlist, library)
                : await context.UpdateSmartPlaylistAsync(definition with { Playlist = playlist }, library);
        }
        catch (Exception error)
        {
            args.Cancel = true;
            if (error is MusikcoreException { Status: Status.StaleSnapshot })
            {
                ready = false;
                reloadDefinition = true;
                Reload.Content = "Discard and reload";
                Reload.Visibility = Visibility.Visible;
                ShowMessage("This playlist changed elsewhere. Reload to discard your draft.", error: true);
            }
            else if (error is MusikcoreException { Status: Status.OutcomeUnknown })
            {
                ready = false;
                ShowMessage("Save could not be confirmed. Check your playlists before trying again.", error: true);
            }
            else
            {
                ShowMessage(error.Message, error: true);
            }
        }
        finally
        {
            PanelRoot.IsHitTestVisible = true;
            saving = false;
            EnableFields(ready);
            UpdateSaveButton();
            deferral.Complete();
        }
    }
}
