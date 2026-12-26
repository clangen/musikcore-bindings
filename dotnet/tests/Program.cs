using System.Diagnostics;
using System.Net;
using System.Net.Sockets;
using Musikcore;
using Musikcube.WinUI;

try
{
    if (args.Length != 2)
    {
        throw new ArgumentException("Pass the SDK runtime directory and a new isolated test directory.");
    }

    var profile = Path.GetFullPath(args[1]);
    var runtime = Path.GetFullPath(args[0]);
    string[] profileVariables = ["APPDATA", "XDG_CONFIG_HOME", "HOME", "USERPROFILE"];
    if (profileVariables.Any(name => Environment.GetEnvironmentVariable(name) != profile))
    {
        // Native libraries read the environment inherited at process startup.
        var executable = Environment.ProcessPath ?? throw new InvalidOperationException("Missing test executable.");
        var start = new ProcessStartInfo(executable) { UseShellExecute = false };
        if (Path.GetFileNameWithoutExtension(executable).Equals("dotnet", StringComparison.OrdinalIgnoreCase))
        {
            start.ArgumentList.Add(typeof(Program).Assembly.Location);
        }
        start.ArgumentList.Add(runtime);
        start.ArgumentList.Add(profile);
        foreach (var name in profileVariables)
        {
            start.Environment[name] = profile;
        }
        using var child = Process.Start(start) ?? throw new InvalidOperationException("Could not start isolated test.");
        child.WaitForExit();
        return child.ExitCode;
    }

    Run(runtime, profile);
    return 0;
}
catch (Exception error)
{
    Console.Error.WriteLine(error);
    return 1;
}

static void Run(string runtime, string profile)
{
    const string nullDriver = "Null Output";
    Require(!Directory.Exists(profile), "Use a new directory for an isolated native profile.");
    Directory.CreateDirectory(profile);
    var config = Path.Combine(profile, "musikcube");
    Directory.CreateDirectory(config);
    // A mounted audio CD is outside the isolated test library.
    File.WriteAllText(Path.Combine(config, "plugins.json"), "{\"cddadecoder.dll\":false}");
    // Select the driver before the transport starts so playback needs no audio device.
    File.WriteAllText(Path.Combine(config, "playback.json"), $$"""{"OutputPlugin":"{{nullDriver}}"}""");
    RequireThrows<DllNotFoundException>(() => NativeRuntime.LoadFromDirectory(Path.Combine(profile, "missing-runtime")));
    NativeRuntime.LoadFromDirectory(runtime);
    if (OperatingSystem.IsWindows())
    {
        NativeRuntime.ConfigureWindowsPluginSearch();
    }
    Require(NativeRuntime.AbiVersion == new Version(0, 3), "Expected SDK ABI 0.3.");
    CheckSubscriptions();

    using var wake = new AutoResetEvent(false);
    using (var musikcore = new Context(new ContextOptions { Services = Services.None }, () => wake.Set()))
    {
        Require(Path.TrimEndingDirectorySeparator(Path.GetFullPath(musikcore.GetPath(PathKind.Data))) ==
            Path.Combine(profile, "musikcube"), "Native settings must resolve inside the test profile.");
        RequireStatus(Status.NotFound, () => musikcore.QueryTracksAsync().GetAwaiter().GetResult());
        RequireStatus(Status.Unsupported, () => musikcore.GetMusicFolders());
        RequireStatus(Status.Unsupported, () => musikcore.OpenPlayback());
        var first = Path.Combine(profile, "música-a");
        var second = Path.Combine(profile, "música-b");
        using (var left = Library.OpenLocal(first, LibraryAccess.ReadWrite))
        using (var view = Library.OpenLocal(first, LibraryAccess.ReadWrite))
        using (var right = Library.OpenLocal(second, LibraryAccess.ReadWrite))
        {
            using (var a = new Context(new ContextOptions { Services = Services.None }, () => wake.Set()))
            {
                a.SetLibrary(right);
                Require(view.SameLibrary(left) && !view.SameLibrary(right), "Library identities must follow the database.");
                Require(view.GetStatus().Uuid is Guid uuid && uuid == left.GetStatus().Uuid && uuid != right.GetStatus().Uuid,
                    "Expected distinct database UUIDs and a shared UUID for aliases.");
                Require(view.GetStatus().Capabilities == (LibraryCapabilities.Read | LibraryCapabilities.Write |
                    LibraryCapabilities.PlaylistEvents | LibraryCapabilities.TrackPredicates | LibraryCapabilities.SmartPlaylists), "Incorrect writable library capabilities.");
                int changes = 0;
                using var listener = a.RegisterPlaylistListener((_, _) => changes++, view);
                _ = Pump(a, a.CreatePlaylistAsync("Shared", library: left), wake);
                Require(changes == 1, "A listener on a background library must receive its changes.");
                Require(Pump(a, a.GetPlaylistsAsync(), wake).Count == 0, "An explicit write changed the selected library.");
            }
            musikcore.SetLibrary(left);
            Require(Pump(musikcore, musikcore.GetPlaylistsAsync(view), wake).Single().Name == "Shared",
                "Another view must see edits after the writing context closes.");
            musikcore.SetLibrary(null);
        }

        // A rejected cross-thread dispose leaves the context usable on its owner.
        bool rejected = false;
        var worker = new Thread(() =>
        {
            try
            {
                musikcore.Dispose();
            }
            catch (InvalidOperationException)
            {
                rejected = true;
            }
        });
        worker.Start();
        worker.Join();
        Require(rejected, "Cross-thread disposal must fail.");
        musikcore.Dispatch();
    }

    var folder = Path.Combine(profile, "música");
    Directory.CreateDirectory(folder);
    WriteWave(Path.Combine(folder, "Björk.wav"));
    TrackPage page;
    TrackList retained;
    var diagnostics = new List<LogEntry>();
    using (var musikcore = new Context(new ContextOptions
    {
        Services = Services.Indexer | Services.Playback,
        StartLocal = true,
        PluginDirectory = Path.Combine(runtime, "plugins"),
        MaxMetadataFields = 4,
        EnableLogging = true,
        LogObserver = diagnostics.Add
    }, () => wake.Set()))
    {
        RequireStatus(Status.Busy, () => new Context().Dispose(), "The default engine is already active");
        Require(musikcore.EnabledServices == Services.All, "Playback and indexing must enable their dependencies.");
        musikcore.Log(LogLevel.Info, "dotnet integration", "Unicode diagnostic ✓");
        var logDeadline = Stopwatch.StartNew();
        while (!diagnostics.Any(log => log.Tag == "dotnet integration" && log.Message == "Unicode diagnostic ✓"))
        {
            musikcore.Dispatch();
            Require(logDeadline.Elapsed < TimeSpan.FromSeconds(5), "Native diagnostic was not dispatched in time.");
            wake.WaitOne(10);
        }
        var plugins = musikcore.GetPlugins();
        Require(plugins.Any(plugin => plugin.Name == "Null Output"),
            "Installed plugin metadata should be available.");
        var schemas = 0;
        foreach (var plugin in plugins.Where(plugin => plugin.Id.Length > 0))
        {
            try
            {
                var pluginSettings = musikcore.GetPluginSettings(plugin.Id);
                Require(pluginSettings.All(setting => setting.Key.Length > 0), "Copied schema keys must be present.");
                schemas++;
            }
            catch (MusikcoreException error) when (error.Status == Status.Unsupported)
            {
            }
        }

        Require(schemas > 0, "The installed runtime must provide at least one plugin settings schema.");
        var marker = new SettingValue.Text("Écouter");
        var settings = new Dictionary<string, SettingValue>
        {
            ["DotnetSmoke"] = marker,
            ["DotnetFlag"] = new SettingValue.Boolean(true),
            ["DotnetInteger"] = new SettingValue.Integer(-42),
            ["DotnetNumber"] = new SettingValue.Number(3.5)
        };
        musikcore.SetCustomSettings(SettingScope.Session, settings);
        Require(settings.All(pair => musikcore.GetCustomSetting(SettingScope.Session, pair.Key, pair.Value) == pair.Value),
            "Every setting type must round-trip through the native tagged union.");
        RequireStatus(Status.InvalidArgument, () => musikcore.SetCustomSettings(SettingScope.Session,
            new Dictionary<string, SettingValue>
            {
                ["DotnetInteger"] = new SettingValue.Integer(10),
                ["DotnetNumber"] = new SettingValue.Number(double.NaN)
            }));
        Require(musikcore.GetCustomSetting(SettingScope.Session, "DotnetInteger", new SettingValue.Integer(0)) ==
            settings["DotnetInteger"], "An invalid setting batch must leave earlier values intact.");
        Require(musikcore.GetSettingKeys(SettingScope.Session).Contains("DotnetSmoke"),
            "Setting keys must be copied from the store.");
        var booleanKey = SettingKey.Boolean("TestBoolean");
        var integerKey = SettingKey.Integer("TestInteger");
        using (var layout = musikcore.OpenSettings("test.layout"))
        {
            layout.SetCustomSettings([new("columns", new SettingValue.Integer(3))]);
            layout.SaveSettings();
        }
        using (var layout = musikcore.OpenSettings("test.layout"))
        {
            Require(layout.GetCustomSetting("columns", new SettingValue.Integer(0)) == new SettingValue.Integer(3),
                "Named settings must survive closing and reopening the store.");
        }
        musikcore.SetSetting(SettingScope.Settings, booleanKey, false);
        Require(!musikcore.GetSetting(SettingScope.Settings, booleanKey, true),
            "The setting key must select the native Boolean type.");
        musikcore.SetSetting(SettingScope.Settings, integerKey, 12345);
        Require(musikcore.GetSetting(SettingScope.Settings, integerKey, 0) == 12345,
            "The setting key must select the native integer type.");
        musikcore.SaveSettings(SettingScope.Session);
        Require(musikcore.Translate("dotnet_missing_translation") == "dotnet_missing_translation",
            "Missing translations should fall back to their key.");
        Require(musikcore.GetLastFmAccount() is null, "The isolated profile must start without a linked account.");
        RequireStatus(Status.InvalidArgument, () =>
            musikcore.QueryTracksAsync(fields: [TrackFields.Title, TrackFields.Artist, TrackFields.Album, TrackFields.Genre, TrackFields.Duration]).GetAwaiter().GetResult());
        using var playback = musikcore.OpenPlayback();
        musikcore.ConfigurePlaybackDestination(PlaybackDestination.Local);
        Require(playback.GetStatus() == new PlaybackStatus(PlaybackDestination.Local, PlaybackAvailability.Ready, Status.Success),
            "Existing playback handles must follow the selected destination.");
        Require(playback.GetState().TransportState == PlaybackTransportState.Stopped, "Playback should start stopped.");
        Require(musikcore.GetOutputConfiguration().SelectedDriver == nullDriver,
            "The isolated profile must select Null Output before playback starts.");
        musikcore.SelectOutputDriver(nullDriver);
        var output = musikcore.GetOutputConfiguration();
        Require(output.Drivers.Contains(nullDriver) && output.SelectedDriver == nullDriver,
            "Output settings must preserve the selected driver and copy the driver list.");
        musikcore.SetPreamp(1.5);
        musikcore.SetReplayGain(ReplayGain.Track);
        Require(musikcore.GetGainSettings() == new GainSettings(1.5, ReplayGain.Track),
            "Gain settings must round-trip with the configured mode.");
        var equalizer = musikcore.GetEqualizer();
        using (var tab = new Context(new ContextOptions { Services = Services.None }))
        {
            RequireStatus(Status.Unsupported, () => tab.GetPlugins());
            RequireStatus(Status.Unsupported, () => tab.ReloadOutput());
            RequireStatus(Status.Unsupported, () => tab.EnableSpectrum());
            RequireStatus(Status.Unsupported, () => tab.RegisterEqualizerListener(() => { }));
            RequireStatus(Status.Unsupported, () => tab.SetEqualizerEnabled(!equalizer.Enabled));
            Require(musikcore.GetEqualizer().Enabled == equalizer.Enabled,
                "A request-only context changed the engine's equalizer.");

            var disposingSettings = new DisposingSettings(tab) { ["enabled"] = new SettingValue.Boolean(true) };
            RequireThrows<ObjectDisposedException>(() => tab.SetPluginSettings("test", disposingSettings));
        }

        var gains = new double[Context.EqualizerBandCount];
        gains[0] = 2;
        musikcore.SetEqualizerGains(gains);
        musikcore.SetEqualizerEnabled(true);
        Require(musikcore.GetEqualizer() is { Enabled: true } adjusted &&
            adjusted.Bands[0].Gain == 2 && adjusted.Bands.Count == Context.EqualizerBandCount,
            "The equalizer must round-trip its fixed-size native state.");
        musikcore.SetEqualizerGains(equalizer.Bands.Select(band => band.Gain).ToArray());
        musikcore.SetEqualizerEnabled(equalizer.Enabled);
        playback.SetVolume(0.35);
        RequireThrows<ArgumentOutOfRangeException>(() => playback.SetVolume(double.NaN));
        RequireThrows<ArgumentOutOfRangeException>(() => playback.Seek(TimeSpan.FromSeconds(-1)));
        RequireThrows<ArgumentOutOfRangeException>(() => playback.Control((PlaybackCommand)0));
        Require(Math.Abs(playback.GetState().Volume - 0.35) < 0.02, "Volume must round-trip on playback.");
        musikcore.EnableSpectrum();
        Require(!musikcore.TryReadSpectrum(new float[Context.SpectrumBinCount], out _),
            "A stopped player has no spectrum frame.");

        var before = musikcore.GetMusicFolders();
        musikcore.AddMusicFolder(folder);
        Require(!before.Contains(folder), "An earlier folder snapshot must stay unchanged.");
        Require(musikcore.GetMusicFolders().Contains(folder), "The Unicode folder must round-trip.");
        musikcore.ScheduleScan();

        // Wait for the indexed WAV through the same public query path used by consumers.
        var deadline = Stopwatch.StartNew();
        do
        {
            page = Pump(musikcore, musikcore.QueryTracksAsync(fields: [TrackFields.Filename, TrackField.Custom("test_missing_tag")], limit: 1), wake);
            Require(deadline.Elapsed < TimeSpan.FromSeconds(15), "The WAV was not indexed in time.");
            if (page.Rows.Count == 0)
            {
                wake.WaitOne(20);
            }
        } while (page.Rows.Count == 0);
        Require(page.TotalCount == 1, "A track page must contain the complete result count.");
        var pastEnd = Pump(musikcore, musikcore.QueryTracksAsync(offset: 10, limit: 1), wake);
        Require(pastEnd.Rows.Count == 0 && pastEnd.TotalCount == 1,
            "An empty page beyond the result must retain its total.");

        retained = Pump(musikcore, musikcore.SearchTracksAsync(sort: TrackSort.Title), wake);
        Require(retained.Count == 1 && retained.GetId(0) == page.Rows[0].Id,
            "A retained search must use the selected library.");
        CheckObserverFailures(musikcore);
        using (var track = retained.OpenTrack(0))
        using (var origin = track.OpenLibrary())
        {
            Require(Pump(musikcore, musikcore.ReadTrackAsync(track, [TrackFields.Filename]), wake).Rows[0].Id == track.Id,
                "Track references must resolve their originating library.");
            using var originSearch = Pump(musikcore, musikcore.SearchTracksAsync(library: origin), wake);
            Require(originSearch.GetId(0) == track.Id, "An explicit library must be usable without changing selection.");
        }
        using (var duplicates = musikcore.CreateTrackList([retained.GetId(0), retained.GetId(0)]))
        {
            var tail = musikcore.ReadTracksAsync(duplicates, [TrackFields.Filename], offset: 1, limit: 1);
            duplicates.Dispose();
            var duplicatePage = Pump(musikcore, tail, wake);
            Require(duplicatePage.Rows.Single().Id == retained.GetId(0) && duplicatePage.TotalCount == 2,
                "An accepted range read must retain the original result until completion.");
        }

        CheckSmartPlaylists(musikcore, wake);
        var notices = new List<PlaylistEvent>();
        using var playlistSubscription = musikcore.RegisterPlaylistListener((change, _) => notices.Add(change));
        var otherNotices = new List<PlaylistEvent>();
        using var otherSubscription = musikcore.RegisterPlaylistListener((change, _) => otherNotices.Add(change));
        var playlist = Pump(musikcore, musikcore.CreatePlaylistAsync("Écouter", [retained.GetId(0)]), wake);
        _ = Pump(musikcore, musikcore.RenamePlaylistAsync(playlist, "Écouter en boucle"), wake);
        _ = Pump(musikcore, musikcore.AppendPlaylistAsync(playlist, retained), wake);
        using (var saved = Pump(musikcore, musikcore.OpenPlaylistAsync(playlist), wake))
        {
            Require(saved.GetIds().SequenceEqual([retained.GetId(0), retained.GetId(0)]),
                "Playlist edits must preserve duplicates and retain the same track IDs.");
        }

        var anotherPlaylist = Pump(musikcore, musikcore.CreatePlaylistAsync("Second playlist"), wake);
        var playlists = Pump(musikcore, musikcore.GetPlaylistsAsync(), wake);
        Require(playlists.Any(entry => entry.Id == anotherPlaylist && entry.Name == "Second playlist" &&
            entry.Ownership == PlaylistOwnership.Global && entry.SourceId is null),
            "Multiple playlist entries must preserve their native stride and global ownership.");
        RequireThrows<ArgumentOutOfRangeException>(() => musikcore.ReplacePlaylistTracksAsync(0, []));
        _ = Pump(musikcore, musikcore.ReplacePlaylistTracksAsync(playlist, retained), wake);
        using (var replaced = Pump(musikcore, musikcore.OpenPlaylistAsync(playlist), wake))
        {
            Require(replaced.Count == 1, "Replacement must overwrite the saved tracks.");
        }
        Require(playlists.Single(entry => entry.Id == playlist).Name == "Écouter en boucle",
            "The copied playlist title must preserve UTF-8.");
        Require(Pump(musikcore, musikcore.GetPlaylistsAsync(), wake).Single(entry => entry.Id == playlist).Name ==
            "Écouter en boucle", "Replacing tracks must preserve the playlist name.");
        _ = Pump(musikcore, musikcore.DeletePlaylistAsync(playlist), wake);
        _ = Pump(musikcore, musikcore.DeletePlaylistAsync(anotherPlaylist), wake);
        Require(Pump(musikcore, musikcore.GetPlaylistsAsync(), wake).All(entry => entry.Id != playlist),
            "Deleting a playlist must update subsequent snapshots.");
        Require(notices.Contains(PlaylistEvent.Created) && notices.Contains(PlaylistEvent.Deleted),
            "Playlist observers must receive creation and deletion on the dispatcher.");
        if (!notices.SequenceEqual(otherNotices)) throw new Exception("Playlist listeners disagreed.");
        playlistSubscription.Dispose();
        _ = Pump(musikcore, musikcore.GetCategoryFieldsAsync(), wake);
        RequireThrows<ArgumentOutOfRangeException>(() => musikcore.FilterCategoriesByNameAsync(
            new CategoryNameQuery(TrackFields.Album) { Limit = 0 }));
        RequireThrows<ArgumentOutOfRangeException>(() => musikcore.FilterCategoriesByNameAsync(
            new CategoryNameQuery(TrackFields.Album) { Limit = CategoryNameQuery.MaximumPageSize + 1 }));
        var category = Pump(musikcore, musikcore.FilterCategoriesByNameAsync(new CategoryNameQuery(TrackFields.Album)
        {
            Limit = 1
        }), wake);
        var categoryTail = Pump(musikcore, musikcore.FilterCategoriesByNameAsync(new CategoryNameQuery(TrackFields.Album)
        {
            Offset = 100,
            Limit = 1
        }), wake);
        Require(category.TotalCount > 0 && category.Entries.Count == 1 &&
            categoryTail.Entries.Count == 0 && categoryTail.TotalCount == category.TotalCount,
            "A category page must return its full count even beyond the end.");
        var selected = category.Entries[0];
        Require(selected.Key > 0, "The category fixture must have a valid anchor ID.");
        var anchored = Pump(musikcore, musikcore.FilterCategoriesByNameAsync(new CategoryNameQuery(TrackFields.Album)
        {
            Limit = 1,
            AnchorKey = selected.Key
        }), wake);
        Require(anchored.AnchorIndex == 0 && anchored.Entries[0] == selected,
            "An anchor must locate the selected category in the complete result.");
        var noCategory = Pump(musikcore, musikcore.FilterCategoriesByNameAsync(new CategoryNameQuery(TrackFields.Album)
        {
            NameFilter = "no such category name",
            NameMatchMode = SearchMode.Substring
        }), wake);
        var noTrack = Pump(musikcore, musikcore.GetRelatedCategoriesAsync(new RelatedCategoriesQuery(TrackFields.Album)
        {
            Filter = new LibraryFilter { TrackFilter = "no such track title" }
        }), wake);
        Require(noCategory.TotalCount == 0 && noTrack.TotalCount == 0,
            "Category-name and track searches must each filter their own input.");
        var browse = new LibraryFilter { Selections = [new CategorySelection(TrackFields.Album, selected.Key)] };
        var filteredTracks = Pump(musikcore, musikcore.QueryTracksAsync(filter: browse), wake);
        using var filteredResult = Pump(musikcore, musikcore.SearchTracksAsync(filter: browse), wake);
        Require(filteredTracks.TotalCount > 0 && filteredTracks.TotalCount == filteredResult.Count,
            "Paged and retained track searches must apply the same category constraints.");
        var zeroRating = Pump(musikcore, musikcore.GetRelatedCategoriesAsync(new RelatedCategoriesQuery(TrackFields.Rating)
        {
            AnchorKey = 0
        }), wake);
        Require(zeroRating.Entries.Any(entry => entry.Key == 0) && zeroRating.AnchorIndex is not null,
            "A zero-valued numeric category must be returned and anchorable.");
        var unrated = new LibraryFilter { Selections = [new CategorySelection(TrackFields.Rating, 0)] };
        Require(Pump(musikcore, musikcore.QueryTracksAsync(filter: unrated), wake).TotalCount > 0,
            "A zero-valued numeric category must be selectable.");
        _ = Pump(musikcore, musikcore.GetAlbumsAsync(), wake);

        playback.Play(retained);
        var bins = new float[Context.SpectrumBinCount];
        var playbackDeadline = Stopwatch.StartNew();
        while (!musikcore.TryReadSpectrum(bins, out var sampleRate) || sampleRate <= 0)
        {
            Require(playbackDeadline.Elapsed < TimeSpan.FromSeconds(5), "Indexed WAV did not produce an FFT frame.");
            musikcore.Dispatch();
            wake.WaitOne(15);
        }

        playback.Control(PlaybackCommand.Pause);
        Require(playback.GetState().TransportState == PlaybackTransportState.Paused, "Pause must reach the native transport.");
        playback.Control(PlaybackCommand.Resume);
        Require(playback.GetState().TransportState == PlaybackTransportState.Playing, "Resume must restart the paused track.");
        playback.Control(PlaybackCommand.Stop);
        Require(playback.GetState().TransportState == PlaybackTransportState.Stopped, "Stop should update transport state.");
        using (var oldQueue = playback.GetQueue())
        {
            using var other = Library.OpenLocal(Path.Combine(folder, "other-library"), LibraryAccess.ReadWrite);
            using var sameIds = musikcore.CreateTrackList(retained.GetIds(), other);
            playback.InsertTracks(sameIds, QueueInsertion.Append);
            playback.InsertTracks(retained, QueueInsertion.Append);
            using var newQueue = playback.GetQueue();
            Require(newQueue.Count == 3 && newQueue.GetIds().Length == 0 && newQueue.Revision != oldQueue.Revision && !newQueue.HasSameEntries(oldQueue),
                "A mixed queue must retain all rows without exposing ambiguous IDs.");
            TrackList selection;
            using (var mixed = newQueue.OpenTracks())
            {
                selection = mixed.CopyRows([2, 1, 2]);
                RequireStatus(Status.NotFound, () => mixed.CopyRows([0, 3]));
            }
            using (selection)
            {
                for (int row = 0; row < 3; ++row)
                {
                    using var track = selection.OpenTrack(row);
                    using var origin = track.OpenLibrary();
                    Require(origin.SameLibrary(other) == (row == 1), "Selections must retain each row's library independently.");
                }
            }
            RequireStatus(Status.StaleSnapshot, () => playback.RemoveQueueRow(oldQueue, 0));
            playback.RemoveQueueRow(newQueue, 0);
        }

        using (var player = musikcore.CreatePlayer())
        {
            var observed = false;
            using var playerListener = player.RegisterListener(snapshot => observed |= snapshot.State == PlayerState.Playing);
            player.Play(Path.Combine(folder, "Björk.wav"));
            var playerDeadline = Stopwatch.StartNew();
            while (!observed)
            {
                musikcore.Dispatch();
                Require(playerDeadline.Elapsed < TimeSpan.FromSeconds(5), "URI player did not deliver a playing snapshot.");
                wake.WaitOne(15);
            }

            player.Stop();
        }

        CheckRemote(musikcore, wake, page.Rows[0].Id);

        Require(!Pump(musikcore, musikcore.QueryTracksAsync("no such title"), wake).Rows.Any(),
            "Search text must constrain the result.");
        using var cancelled = new CancellationTokenSource();
        cancelled.Cancel();
        Require(musikcore.QueryTracksAsync(cancellationToken: cancelled.Token).IsCanceled,
            "A pre-cancelled request must complete as cancelled.");

        using var running = new CancellationTokenSource();
        var request = musikcore.QueryTracksAsync(cancellationToken: running.Token);
        Require(!request.IsCompleted, "Accepted work should settle during dispatch or shutdown.");
        Task.Run(running.Cancel).GetAwaiter().GetResult();
        try
        {
            _ = musikcore.Wait(request);
        }
        catch (OperationCanceledException error) when (error.CancellationToken == running.Token)
        {
            // A result that wins the native cancellation race is also valid.
        }

        musikcore.CancelScan();
        musikcore.RemoveMusicFolder(folder);
        Require(!musikcore.GetMusicFolders().Contains(folder), "The removed folder must disappear.");
        var pending = musikcore.QueryTracksAsync();
        musikcore.Shutdown();
        Require(pending.IsCompleted, "Shutdown must settle an accepted request.");
        musikcore.Dispose();
        try
        {
            _ = playback.GetState();
            throw new InvalidOperationException("The playback handle cannot be used after context shutdown.");
        }
        catch (ObjectDisposedException)
        {
        }
    }

    Require(page.Fields.SequenceEqual([TrackFields.Filename, TrackField.Custom("test_missing_tag")]), "Projection order must survive disposal.");
    Require(page.Rows[0].Values[0][0].EndsWith("Björk.wav", StringComparison.Ordinal),
        "Copied UTF-8 values must remain readable after shutdown.");
    Require(page.TryGetValues(0, TrackField.Custom("test_missing_tag"), out var missing) && missing.Count == 0,
        "A projected field with missing metadata should return an empty list.");
    Require(!page.TryGetValues(0, TrackFields.Artist, out var unprojected) && unprojected is null,
        "A field outside the projection must be distinguishable from missing metadata.");
    Require(page.TryGetFirstValue(0, TrackFields.Filename, out var filename) && filename.EndsWith("Björk.wav", StringComparison.Ordinal),
        "A projected field should be accessible by its named key.");
    RequireThrows<ArgumentException>(() => TrackField.Custom("invalid\0key"));
    using (retained)
    {
        Require(retained.GetIds().SequenceEqual([page.Rows[0].Id]),
            "Retained search membership must remain readable after context shutdown.");
    }

    CheckBlockingWaits(runtime);
    CheckWakeFailure(runtime);
    Console.WriteLine("Native .NET integration checks passed.");
}

static void CheckBlockingWaits(string runtime)
{
    // A console host can wait without installing a wake hook or polling.
    using var musikcore = new Context(new ContextOptions
    {
        Services = Services.Library,
        StartLocal = true,
        PluginDirectory = Path.Combine(runtime, "plugins")
    });
    var query = musikcore.QueryTracksAsync();
    var page = musikcore.Wait(query);
    Require(ReferenceEquals(page, musikcore.Wait(query)), "Repeated waits must preserve the original result.");
    var next = musikcore.QueryTracksAsync();
    while (!next.IsCompleted)
    {
        musikcore.WaitAndDispatch();
    }
    musikcore.Wait((Task)next);

    // The server accepts a connection but never replies. A cancellation
    // from another thread must wake the native wait without a managed hook.
    using var listener = new TcpListener(IPAddress.Loopback, 0);
    listener.Start();
    using (var remote = musikcore.CreateRemoteSession(new RemoteOptions("127.0.0.1")
    {
        WebSocketPort = (ushort)((IPEndPoint)listener.LocalEndpoint).Port
    }))
    using (var stop = new CancellationTokenSource())
    {
        var connect = remote.ConnectAsync(stop.Token);
        var cancel = Task.Run(() =>
        {
            using var client = listener.AcceptTcpClient();
            stop.Cancel();
        });
        RequireThrows<OperationCanceledException>(() => musikcore.Wait(connect));
        cancel.GetAwaiter().GetResult();
    }

    // An unrelated pending task cannot be advanced by this dispatcher.
    var foreign = new TaskCompletionSource();
    RequireThrows<ArgumentException>(() => musikcore.Wait(foreign.Task));
    Task.Run(() => RequireThrows<InvalidOperationException>(musikcore.WaitAndDispatch)).GetAwaiter().GetResult();
    musikcore.Shutdown();
    RequireStatus(Status.Busy, musikcore.WaitAndDispatch);
}

static void CheckWakeFailure(string runtime)
{
    var failure = new InvalidOperationException("Wake hook failed.");
    Exception? reported = null;
    using var musikcore = new Context(new ContextOptions
    {
        Services = Services.Library,
        StartLocal = true,
        PluginDirectory = Path.Combine(runtime, "plugins"),
        WakeFailureHandler = error => Volatile.Write(ref reported, error)
    }, () => throw failure);
    using var cancellation = new CancellationTokenSource();
    var query = musikcore.QueryTracksAsync(cancellationToken: cancellation.Token);
    cancellation.Cancel();
    Require(ReferenceEquals(musikcore.LastWakeFailure, failure) && ReferenceEquals(Volatile.Read(ref reported), failure),
        "A failed wake must be observable through both the context and the host handler.");

    var deadline = Stopwatch.StartNew();
    while (!query.IsCompleted)
    {
        musikcore.Dispatch();
        Require(deadline.Elapsed < TimeSpan.FromSeconds(5), "Manual dispatch did not recover after wake failure.");
        Thread.Yield();
    }

    if (!query.IsCanceled)
    {
        _ = query.GetAwaiter().GetResult();
    }
}

static void CheckObserverFailures(Context musikcore)
{
    var firstFailure = new InvalidOperationException("First remote observer failed.");
    var secondFailure = new InvalidOperationException("Second remote observer failed.");
    using var first = musikcore.CreateRemoteSession(new RemoteOptions("127.0.0.1"));
    using var second = musikcore.CreateRemoteSession(new RemoteOptions("127.0.0.1"));

    // Registration queues both initial snapshots before dispatch. No network connection is needed.
    using var firstListener = first.RegisterListener(_ => throw firstFailure);
    using var secondListener = second.RegisterListener(_ => throw secondFailure);
    try
    {
        musikcore.WaitAndDispatch();
        throw new InvalidOperationException("Dispatch should report the observer failures.");
    }
    catch (AggregateException error)
    {
        Require(error.InnerExceptions.Contains(firstFailure) && error.InnerExceptions.Contains(secondFailure),
            "One dispatch must surface both observer failures.");
    }

    musikcore.Dispatch();
}

static void CheckSubscriptions()
{
    using var source = new EventSource<int>();
    var observed = new List<int>();
    Subscription? first = null;
    first = source.Subscribe(value =>
    {
        observed.Add(value);
        first!.Dispose();
    });
    using (first)
    using (source.Subscribe(value => observed.Add(value * 10)))
    {
        source.Publish(2);
        source.Publish(3);
    }

    Require(observed.SequenceEqual([2, 20, 30]), "Subscriptions must deliver in order and support self-disconnect.");
    using var broken = source.Subscribe(_ => throw new ArgumentException("subscriber failure"));
    try
    {
        source.Publish(4);
        throw new InvalidOperationException("A subscriber exception must return to the publisher.");
    }
    catch (ArgumentException error) when (error.Message == "subscriber failure")
    {
    }
}

static void CheckRemote(Context musikcore, AutoResetEvent wake, long localTrack)
{
    var metadata = new TcpListener(IPAddress.Loopback, 0);
    var audio = new TcpListener(IPAddress.Loopback, 0);
    var previous = musikcore.GetServerConfiguration();
    ServerConfiguration server;
    try
    {
        metadata.Start();
        audio.Start();
        server = previous with
        {
            MetadataEnabled = true,
            AudioEnabled = true,
            UseIpv6 = false,
            MetadataPort = (ushort)((IPEndPoint)metadata.LocalEndpoint).Port,
            AudioPort = (ushort)((IPEndPoint)audio.LocalEndpoint).Port,
            Password = Guid.NewGuid().ToString("N")
        };
    }
    finally
    {
        metadata.Stop();
        audio.Stop();
    }

    musikcore.ConfigureServer(server);
    try
    {
        using var remote = musikcore.CreateRemoteSession(new RemoteOptions("127.0.0.1")
        {
            Password = server.Password,
            WebSocketPort = server.MetadataPort,
            AudioPort = server.AudioPort
        });
        Require(remote.State == RemoteState.Disconnected, "Creating a session should leave it disconnected.");
        var connected = false;
        using var remoteListener = remote.RegisterListener(state => connected |= state == RemoteState.Connected);
        Require(Pump(musikcore, remote.ConnectAsync(), wake) == RemoteState.Connected,
            "The authenticated remote connection must complete on dispatch.");
        musikcore.Dispatch();
        Require(connected, "The observer must receive the connection state on dispatch.");
        using var remoteLibrary = remote.OpenLibrary();
        var selectionChanged = false;
        using var libraryListener = musikcore.RegisterLibraryListener(changed => selectionChanged |= changed);
        musikcore.SelectRemoteLibrary(remote);
        musikcore.Dispatch();
        Require(selectionChanged, "The library event payload must identify a selection change.");
        Require(musikcore.GetLibraryStatus().Kind == LibraryKind.Remote, "Remote selection must be visible in the status.");
        using var tracks = Pump(musikcore, musikcore.SearchTracksAsync(), wake);
        Require(Pump(musikcore, musikcore.ReadTracksAsync(tracks), wake).Rows.Count == 1,
            "Retained remote results should page through the same API as local results.");
        musikcore.SelectLocalLibrary();
        remote.Disconnect();
        Require(remote.State == RemoteState.Disconnected, "Disconnect should update the session state.");
        RequireStatus(Status.Io, () => Pump(musikcore, musikcore.SearchTracksAsync(library: remoteLibrary), wake));
        Require(Pump(musikcore, remote.ConnectAsync(), wake) == RemoteState.Connected,
            "Reconnecting to the same database should succeed.");
        using var fresh = remote.OpenLibrary();
        using var originalTrack = tracks.OpenTrack(0);
        using var origin = originalTrack.OpenLibrary();
        Require(origin.SameLibrary(fresh), "A retained track should still belong to the same database.");
        Require(remoteLibrary.SameLibrary(fresh), "Existing views must follow the authenticated library.");
        using var refreshed = Pump(musikcore, musikcore.SearchTracksAsync(library: remoteLibrary), wake);
        Require(refreshed.GetIds().SequenceEqual(tracks.GetIds()), "The original view should issue new queries.");
        Require(Pump(musikcore, musikcore.ReadTracksAsync(tracks), wake).Rows.Count == 1,
            "Retained tracks should be readable after reconnecting to the same database.");
        using var local = Pump(musikcore, musikcore.SearchTracksAsync(), wake);
        Require(local.GetIds().SequenceEqual([localTrack]), "Switching back must restore local selection.");
    }
    finally
    {
        musikcore.SelectLocalLibrary();
        musikcore.ConfigureServer(previous);
    }
}

static void CheckRuleEditor(TrackPredicateQuerySchema schema)
{
    var blank = SmartRule.Condition.Blank(schema);
    Require(blank.Comparison == PredicateComparison.Contains, "New text conditions should use contains.");

    blank.ChangeField(schema, "rating");
    Require(blank.Comparison == PredicateComparison.Equal, "Ratings should still default to equality.");
    blank.ChangeField(schema, "tag:absent");
    Require(blank.Comparison == PredicateComparison.Contains, "A tag should not inherit numeric equality.");

    // A saved instant can fall in an ambiguous local hour. Preserve seconds,
    // raw tag keys and nested negations without editing the user's expression.
    var date = new TrackPredicate.Number("last_played", PredicateComparison.Before, 1730626201);
    var tag = new TrackPredicate.Text("tag:absent", PredicateComparison.Equal, "Blue");
    var group = SmartRule.Load(new TrackPredicate.Any(date, new TrackPredicate.Not(tag)), schema);
    Require(group.BuildRoot(schema, out _) is TrackPredicate.Any
    {
        Children: [TrackPredicate.Number savedDate, TrackPredicate.Not { Child: TrackPredicate.Text savedTag }]
    } && date == savedDate && tag == savedTag, "Loading rules must preserve the exact date, tag and grouping.");

    var single = SmartRule.Load(tag, schema);
    Require(single.BuildRoot(schema, out _) == tag, "An unchanged single rule must remain a single predicate.");
    var empty = new SmartRule.Group();
    single.Children.Add(empty);
    Require(single.BuildRoot(schema, out var problem) is null && problem?.Rule == empty,
        "An incomplete nested group must identify its own row and prevent saving.");
    single.Children.Clear();
    Require(single.BuildRoot(schema, out _) is TrackPredicate.MatchAll,
        "Removing the last rule must clear the filter.");
}

static void CheckSmartPlaylists(Context context, AutoResetEvent wake)
{
    var sources = Pump(context, context.GetLibrarySourcesAsync(), wake);
    Require(sources.Any(source => source.Id == 0 && source.Label.Length > 0),
        "Source discovery must distinguish Files from global ownership.");

    var schema = Pump(context, context.GetTrackPredicateQuerySchemaAsync(PlaylistOwner.Global), wake);
    CheckRuleEditor(schema);
    Require(schema.TestsFor("tag:absent").Any(test => test.Operand == PredicateOperand.Text) &&
        schema.TestsFor("rating").Any(test => test.Comparison == PredicateComparison.AtLeast),
        "The schema must include custom text tags and numeric ratings.");

    var query = new TrackPredicateQuery(new TrackPredicate.All(
        new TrackPredicate.Any(new TrackPredicate.Number("rating", PredicateComparison.AtLeast, 0),
            new TrackPredicate.Text("title", PredicateComparison.Contains, "Été")),
        new TrackPredicate.Not(new TrackPredicate.Text("tag:absent", PredicateComparison.Equal, "Mood"))), TrackSort.Title, 1);
    using var matches = Pump(context, context.OpenTrackPredicateQueryAsync(query, PlaylistOwner.Global), wake);
    Require(matches.Count == 1, "A limited query must return one match.");
    var id = Pump(context, context.CreateSmartPlaylistAsync(new SmartPlaylist("Été", query)), wake);
    var saved = Pump(context, context.ReadSmartPlaylistDefinitionAsync(id), wake);
    Require(saved.Id == id && saved.Revision == 1 && saved.Playlist.Name == "Été" &&
        saved.Playlist.Query is
        {
            Order: TrackSort.Title, MaxTracks: 1, Predicate: TrackPredicate.All
            {
                Children: [TrackPredicate.Any { Children: [TrackPredicate.Number, TrackPredicate.Text { Value: "Été" }] },
                TrackPredicate.Not { Child: TrackPredicate.Text { Field: "tag:absent" } }]
            }
        },
        "The definition must own strings and preserve nested sibling order.");

    using var original = Pump(context, context.OpenPlaylistAsync(id), wake);
    var copy = Pump(context, context.CreatePlaylistFromTracksAsync("Fixed", original), wake);
    var changed = saved with
    {
        Playlist = new SmartPlaylist("Changed",
        new TrackPredicateQuery(new TrackPredicate.Not(new TrackPredicate.MatchAll())), new PlaylistOwner(0))
    };
    Require(Pump(context, context.UpdateSmartPlaylistAsync(changed), wake) == id, "Update must preserve the ID.");
    RequireStatus(Status.StaleSnapshot, () => Pump(context, context.UpdateSmartPlaylistAsync(changed), wake));
    var entries = Pump(context, context.GetPlaylistsAsync(), wake);
    Require(entries.Any(p => p.Id == id && p.Kind == PlaylistKind.Smart && p.SourceId == 0) &&
        entries.Any(p => p.Id == copy && p.Kind == PlaylistKind.Manual), "Kinds and owners must survive listing.");
    using var current = Pump(context, context.OpenPlaylistAsync(id), wake);
    using var frozen = Pump(context, context.OpenPlaylistAsync(copy), wake);
    Require(current.Count == 0 && frozen.Count == 1, "Fixed copies must retain the evaluated snapshot.");
    RequireStatus(Status.Unsupported, () => Pump(context, context.ReadSmartPlaylistDefinitionAsync(copy), wake));
    RequireThrows<OperationCanceledException>(() => context.GetTrackPredicateQuerySchemaAsync(
        cancellationToken: new CancellationToken(true)).GetAwaiter().GetResult());
    Pump(context, context.DeletePlaylistAsync(id), wake);
    Pump(context, context.DeletePlaylistAsync(copy), wake);
}

static T Pump<T>(Context musikcore, Task<T> task, AutoResetEvent wake)
{
    var deadline = Stopwatch.StartNew();
    while (!task.IsCompleted)
    {
        musikcore.Dispatch();
        if (!task.IsCompleted)
        {
            Require(deadline.Elapsed < TimeSpan.FromSeconds(5), "Native completion timed out.");
            Require(wake.WaitOne(TimeSpan.FromSeconds(5)), "Native completion did not wake the consumer.");
        }
    }

    return task.GetAwaiter().GetResult();
}

static void RequireStatus(Status expected, Action action, string? message = null)
{
    try
    {
        action();
        throw new InvalidOperationException($"Expected {expected}.");
    }
    catch (MusikcoreException error) when (error.Status == expected)
    {
        Require(message is null || error.Message.Contains(message, StringComparison.Ordinal),
            "The managed exception must keep the native diagnostic.");
    }
}

static void RequireThrows<T>(Action action) where T : Exception
{
    try
    {
        action();
    }
    catch (T)
    {
        return;
    }

    throw new InvalidOperationException($"Expected {typeof(T).Name}.");
}

static void Require(bool condition, string message)
{
    if (!condition)
    {
        throw new InvalidOperationException(message);
    }
}

static void WriteWave(string path)
{
    const int rate = 44100;
    const int bytes = rate * sizeof(short) * 3;
    using var output = new BinaryWriter(File.Create(path));
    output.Write("RIFF"u8);
    output.Write(bytes + 36);
    output.Write("WAVEfmt "u8);
    output.Write(16);
    output.Write((short)1);
    output.Write((short)1);
    output.Write(rate);
    output.Write(rate * sizeof(short));
    output.Write((short)sizeof(short));
    output.Write((short)16);
    output.Write("data"u8);
    output.Write(bytes);
    output.Write(new byte[bytes]);
}

// The caller can close the context while its settings are being enumerated.
sealed class DisposingSettings(Context context) : Dictionary<string, SettingValue>, IReadOnlyDictionary<string, SettingValue>
{
    IEnumerator<KeyValuePair<string, SettingValue>> IEnumerable<KeyValuePair<string, SettingValue>>.GetEnumerator()
    {
        context.Dispose();
        return GetEnumerator();
    }
}
