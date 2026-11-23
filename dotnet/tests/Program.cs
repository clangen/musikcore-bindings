using System.Diagnostics;
using System.Net;
using System.Net.Sockets;
using Musikcore;

try
{
    Run(args);
    return 0;
}
catch (Exception error)
{
    Console.Error.WriteLine(error);
    return 1;
}

static void Run(string[] args)
{
    if (args.Length != 2)
    {
        throw new ArgumentException("Pass the SDK runtime directory and a new isolated test directory.");
    }

    var profile = Path.GetFullPath(args[1]);
    Require(!Directory.Exists(profile), "Use a new directory for an isolated native profile.");
    Directory.CreateDirectory(profile);
    Environment.SetEnvironmentVariable("APPDATA", profile);
    Environment.SetEnvironmentVariable("XDG_CONFIG_HOME", profile);
    Environment.SetEnvironmentVariable("HOME", profile);
    var runtime = Path.GetFullPath(args[0]);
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
        RequireStatus(Status.NotFound, () => musikcore.QueryTracksAsync().GetAwaiter().GetResult());
        RequireStatus(Status.Unsupported, () => musikcore.GetMusicFolders());
        RequireStatus(Status.Unsupported, () => musikcore.OpenPlayback());
        RequireStatus(Status.Busy, () => new Context(new ContextOptions { Services = Services.None }).Dispose(),
            "A context is already active");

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
    TrackResult retained;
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
        Require(plugins.Any(plugin => plugin.Name == "Null IOutput"),
            "Installed plugin metadata should be available.");
        var schemas = 0;
        foreach (var plugin in plugins)
        {
            try
            {
                var settings = musikcore.GetPluginSettings(plugin.Id);
                Require(settings.All(setting => setting.Key.Length > 0), "Copied schema keys must be present.");
                schemas++;
            }
            catch (MusikcoreException error) when (error.Status == Status.Unsupported)
            {
            }
        }

        Require(schemas > 0, "The installed runtime must provide at least one plugin settings schema.");
        var marker = new PreferenceValue.Text("Écouter");
        var preferences = new Dictionary<string, PreferenceValue>
        {
            ["DotnetSmoke"] = marker,
            ["DotnetFlag"] = new PreferenceValue.Boolean(true),
            ["DotnetInteger"] = new PreferenceValue.Integer(-42),
            ["DotnetNumber"] = new PreferenceValue.Number(3.5)
        };
        musikcore.SetCustomPreferences(PreferenceScope.Session, preferences);
        Require(preferences.All(pair => musikcore.GetCustomPreference(PreferenceScope.Session, pair.Key, pair.Value) == pair.Value),
            "Every preference type must round-trip through the native tagged union.");
        RequireStatus(Status.InvalidArgument, () => musikcore.SetCustomPreferences(PreferenceScope.Session,
            new Dictionary<string, PreferenceValue>
            {
                ["DotnetInteger"] = new PreferenceValue.Integer(10),
                ["DotnetNumber"] = new PreferenceValue.Number(double.NaN)
            }));
        Require(musikcore.GetCustomPreference(PreferenceScope.Session, "DotnetInteger", new PreferenceValue.Integer(0)) ==
            preferences["DotnetInteger"], "An invalid preference batch must leave earlier values intact.");
        Require(musikcore.GetPreferenceKeys(PreferenceScope.Session).Contains("DotnetSmoke"),
            "Preference keys must be copied from the store.");
        musikcore.SetPreference(PreferenceScope.Settings, PreferenceKeys.IndexerLogEnabled, false);
        Require(!musikcore.GetPreference(PreferenceScope.Settings, PreferenceKeys.IndexerLogEnabled, true),
            "The built-in preference key must select the native Boolean type.");
        musikcore.SetPreference(PreferenceScope.Settings, PreferenceKeys.RemoteLibraryHttpPort, 12345);
        Require(musikcore.GetPreference(PreferenceScope.Settings, PreferenceKeys.RemoteLibraryHttpPort, 0) == 12345,
            "The built-in preference key must select the native integer type.");
        musikcore.SavePreferences(PreferenceScope.Session);
        Require(Directory.Exists(musikcore.GetPath(PathKind.Data)), "Native data path must resolve in the test profile.");
        Require(musikcore.Translate("dotnet_missing_translation") == "dotnet_missing_translation",
            "Missing translations should fall back to their key.");
        Require(musikcore.GetLastFmAccount() is null, "The isolated profile must start without a linked account.");
        RequireStatus(Status.InvalidArgument, () =>
            musikcore.QueryTracksAsync(fields: [TrackFields.Title, TrackFields.Artist, TrackFields.Album, TrackFields.Genre, TrackFields.Duration]).GetAwaiter().GetResult());
        using var playback = musikcore.OpenPlayback();
        Require(playback.GetSnapshot().State == PlaybackState.Stopped, "Playback should start stopped.");
        musikcore.SelectOutputDriver("Null");
        var output = musikcore.GetOutputConfiguration();
        Require(output.Drivers.Contains("Null") && output.SelectedDriver == "Null",
            "Output settings must preserve the selected driver and copy the driver list.");
        playback.Control(PlaybackCommand.ReloadOutput);
        musikcore.SetPreamp(1.5);
        musikcore.SetReplayGain(ReplayGain.Track);
        Require(musikcore.GetGainSettings() == new GainSettings(1.5, ReplayGain.Track),
            "Gain settings must round-trip with the configured mode.");
        var equalizer = musikcore.GetEqualizer();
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
        RequireThrows<ArgumentOutOfRangeException>(() => playback.Control((PlaybackCommand)15));
        Require(Math.Abs(playback.GetSnapshot().Volume - 0.35) < 0.02, "Volume must round-trip on playback.");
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

        retained = Pump(musikcore, musikcore.SearchTracksAsync(sort: TrackSort.Title), wake);
        Require(retained.Count == 1 && retained.GetId(0) == page.Rows[0].Id,
            "A retained search must use the selected catalog.");
        CheckObserverFailures(musikcore);
        using (var track = retained.OpenTrack(0))
        using (var origin = track.OpenLibrary())
        {
            Require(Pump(musikcore, musikcore.ReadTrackAsync(track, [TrackFields.Filename]), wake).Rows[0].Id == track.Id,
                "Track references must resolve their originating catalog.");
            using var originSearch = Pump(musikcore, musikcore.SearchTracksAsync(library: origin), wake);
            Require(originSearch.GetId(0) == track.Id, "An explicit library must be usable without changing selection.");
        }
        using (var duplicates = musikcore.CreateTrackResult([retained.GetId(0), retained.GetId(0)]))
        {
            var tail = musikcore.ReadTracksAsync(duplicates, [TrackFields.Filename], offset: 1, limit: 1);
            duplicates.Dispose();
            Require(Pump(musikcore, tail, wake).Rows.Single().Id == retained.GetId(0),
                "An accepted range read must retain the original result until completion.");
        }

        var notices = new List<PlaylistEvent>();
        musikcore.SetPlaylistObserver((change, _) => notices.Add(change));
        var playlist = Pump(musikcore, musikcore.CreatePlaylistAsync("Écouter", [retained.GetId(0)]), wake);
        _ = Pump(musikcore, musikcore.RenamePlaylistAsync(playlist, "Écouter en boucle"), wake);
        _ = Pump(musikcore, musikcore.AppendPlaylistAsync(playlist, [retained.GetId(0)]), wake);
        using (var saved = Pump(musikcore, musikcore.OpenPlaylistAsync(playlist), wake))
        {
            Require(saved.GetIds().SequenceEqual([retained.GetId(0), retained.GetId(0)]),
                "Playlist edits must preserve duplicates and retain the same track IDs.");
        }

        var playlists = Pump(musikcore, musikcore.GetPlaylistsAsync(), wake);
        RequireThrows<ArgumentOutOfRangeException>(() => musikcore.ReplacePlaylistTracksAsync(0, []));
        _ = Pump(musikcore, musikcore.ReplacePlaylistTracksAsync(playlist, [retained.GetId(0)]), wake);
        using (var replaced = Pump(musikcore, musikcore.OpenPlaylistAsync(playlist), wake))
        {
            Require(replaced.Count == 1, "Replacement must overwrite the saved tracks.");
        }
        Require(playlists.Single(entry => entry.Id == playlist).Name == "Écouter en boucle",
            "The copied playlist title must preserve UTF-8.");
        Require(Pump(musikcore, musikcore.GetPlaylistsAsync(), wake).Single(entry => entry.Id == playlist).Name ==
            "Écouter en boucle", "Replacing tracks must preserve the playlist name.");
        _ = Pump(musikcore, musikcore.DeletePlaylistAsync(playlist), wake);
        Require(Pump(musikcore, musikcore.GetPlaylistsAsync(), wake).All(entry => entry.Id != playlist),
            "Deleting a playlist must update subsequent snapshots.");
        Require(notices.Contains(PlaylistEvent.Created) && notices.Contains(PlaylistEvent.Deleted),
            "Playlist observers must receive creation and deletion on the dispatcher.");
        musikcore.SetPlaylistObserver(null);
        _ = Pump(musikcore, musikcore.GetCategoryFieldsAsync(), wake);
        _ = Pump(musikcore, musikcore.GetCategoriesAsync(TrackFields.Genre), wake);
        _ = Pump(musikcore, musikcore.GetFacetsAsync(FacetField.Album), wake);
        _ = Pump(musikcore, musikcore.GetAlbumsAsync(), wake);

        playback.Play(retained);
        var bins = new float[Context.SpectrumBinCount];
        var playbackDeadline = Stopwatch.StartNew();
        while (!musikcore.TryReadSpectrum(bins, out var sampleRate) || sampleRate != 44100)
        {
            Require(playbackDeadline.Elapsed < TimeSpan.FromSeconds(5), "Indexed WAV did not produce an FFT frame.");
            musikcore.Dispatch();
            wake.WaitOne(15);
        }

        playback.Control(PlaybackCommand.Stop);
        Require(playback.GetSnapshot().State == PlaybackState.Stopped, "Stop should update transport state.");
        using (var oldQueue = playback.GetQueue())
        {
            playback.InsertTracks(retained, QueueInsertion.Append);
            using var newQueue = playback.GetQueue();
            Require(newQueue.GetIds().Length == 2 && !newQueue.HasSameRows(oldQueue),
                "A changed queue must preserve duplicates and advance its row revision.");
            RequireStatus(Status.StaleSnapshot, () => playback.RemoveQueueRow(oldQueue, 0));
            playback.RemoveQueueRow(newQueue, 0);
        }

        using (var player = musikcore.CreatePlayer())
        {
            var observed = false;
            player.SetObserver(snapshot => observed |= snapshot.State == PlayerState.Playing);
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
            _ = Pump(musikcore, request, wake);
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
            _ = playback.GetSnapshot();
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

    CheckWakeFailure(runtime);
    Console.WriteLine("Native .NET integration checks passed.");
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
    first.SetObserver(_ => throw firstFailure);
    second.SetObserver(_ => throw secondFailure);
    try
    {
        musikcore.Dispatch();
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
        remote.SetObserver(state => connected |= state == RemoteState.Connected);
        Require(Pump(musikcore, remote.ConnectAsync(), wake) == RemoteState.Connected,
            "The authenticated remote connection must complete on dispatch.");
        musikcore.Dispatch();
        Require(connected, "The observer must receive the connection state on dispatch.");
        using var remoteCatalog = remote.OpenLibrary();
        musikcore.SelectRemoteLibrary(remote);
        Require(musikcore.GetLibraryStatus().Kind == LibraryKind.Remote, "Remote selection must be visible in the status.");
        using var tracks = Pump(musikcore, musikcore.SearchTracksAsync(), wake);
        Require(Pump(musikcore, musikcore.ReadTracksAsync(tracks), wake).Rows.Count == 1,
            "Retained remote results should page through the same API as local results.");
        musikcore.SelectLocalLibrary();
        remote.Disconnect();
        Require(remote.State == RemoteState.Disconnected, "Disconnect should update the session state.");
        RequireStatus(Status.Io, () => Pump(musikcore, musikcore.SearchTracksAsync(library: remoteCatalog), wake));
        using var local = Pump(musikcore, musikcore.SearchTracksAsync(), wake);
        Require(local.GetIds().SequenceEqual([localTrack]), "Switching back must restore local selection.");
    }
    finally
    {
        musikcore.SelectLocalLibrary();
        musikcore.ConfigureServer(previous);
    }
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
