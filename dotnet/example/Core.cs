using System.Globalization;
using Microsoft.UI.Dispatching;
using Musikcore;

namespace Musikcube.WinUI;

internal record Choice(long Id, string Name)
{
    public override string ToString() => Name;
}
internal sealed record Track(int Row, long Id, string Title, string Artist, string Album, string Duration,
    bool Unavailable, string LibraryName, bool InSelectedLibrary);
internal sealed record NowPlaying(long Id, string Title, string Artist, string Album, string Genre,
    bool InSelectedLibrary, Guid? LibraryUuid, long ThumbnailId);
internal sealed record OutputDevice(string Id, string Name)
{
    public override string ToString() => Name;
}
internal sealed record OutputSettings(string[] Drivers, string Driver, OutputDevice[] Devices, string Device, OutputTransport Transport);
internal sealed record Plugin(string Id, string Name, string Version, string Filename, bool Enabled)
{
    public override string ToString() => Name.Length == 0 ? Filename : Name;
}
internal sealed class Core : IDisposable
{
    private readonly DispatcherQueue queue;
    private readonly Context musikcore;
    private RemoteSession? remote;
    private Playback? playbackSession;
    private readonly List<Subscription> subscriptions = [];
    private int scheduled;
    private bool disposed;
    private string remoteLibraryKey = "";
    private bool controlPlaybackOnServer;
    internal bool IsRemote { get; private set; }
    internal string RemoteHost { get; private set; } = "";
    internal bool CanUseRemote => remote?.State == RemoteState.Connected;
    internal string LibraryKey { get; private set; } = "local";
    internal event Action<PlaybackEvent>? PlaybackUpdated;
    internal event Action? QueueUpdated;
    internal event Action<PlaylistEvent, long>? PlaylistUpdated;
    internal event Action<IndexerEvent, int>? IndexerUpdated;

    internal Core(DispatcherQueue queue)
    {
        this.queue = queue;
        var runtime = File.Exists(Path.Combine(AppContext.BaseDirectory, "musikcore.dll"))
            ? AppContext.BaseDirectory
            : File.Exists(Path.Combine(AppContext.BaseDirectory, "..", "musikcore.dll"))
                ? Path.GetFullPath(Path.Combine(AppContext.BaseDirectory, ".."))
                : Path.Combine(AppContext.BaseDirectory, "musikcore");
        NativeRuntime.LoadFromDirectory(runtime);
        NativeRuntime.ConfigureWindowsPluginSearch();
        musikcore = new Context(new Musikcore.ContextOptions
        {
            StartLocal = true,
            PluginDirectory = Path.Combine(runtime, "plugins"),
            WakeFailureHandler = error => System.Diagnostics.Trace.TraceError(error.ToString())
        }, Wakeup);

        try
        {
            playbackSession = musikcore.OpenPlayback();
            subscriptions.Add(playbackSession.RegisterListener(change => PlaybackUpdated?.Invoke(change)));
            subscriptions.Add(playbackSession.RegisterQueueListener(() => queue.TryEnqueue(() => QueueUpdated?.Invoke())));
            subscriptions.Add(musikcore.RegisterPlaylistListener((change, id) =>
            {
                var key = LibraryKey;
                queue.TryEnqueue(() =>
                {
                    if (!disposed && LibraryKey == key)
                    {
                        PlaylistUpdated?.Invoke(change, id);
                    }
                });
            }));
            subscriptions.Add(musikcore.RegisterIndexerListener((change, updates) => IndexerUpdated?.Invoke(change, updates)));
            musikcore.EnableSpectrum();
        }
        catch
        {
            Dispose();
            throw;
        }
    }

    private void Wakeup()
    {
        if (Interlocked.Exchange(ref scheduled, 1) != 0)
        {
            return;
        }

        try
        {
            if (!queue.TryEnqueue(() =>
            {
                Interlocked.Exchange(ref scheduled, 0);
                if (!disposed)
                {
                    musikcore.Dispatch();
                }
            }))
            {
                throw new InvalidOperationException("The WinUI dispatcher rejected a musikcore wake.");
            }
        }
        catch
        {
            Interlocked.Exchange(ref scheduled, 0);
            throw;
        }
    }

    internal void UseLocal()
    {
        if (controlPlaybackOnServer)
        {
            musikcore.ConfigurePlaybackDestination(PlaybackDestination.Local);
        }
        musikcore.SelectLocalLibrary();
        IsRemote = false;
        LibraryKey = "local";
    }

    internal void SetServerPlayback(bool enabled)
    {
        if (IsRemote)
        {
            SelectRemote(remote!, enabled);
        }
        controlPlaybackOnServer = enabled;
    }

    internal void UseRemote()
    {
        SelectRemote(remote ?? throw new MusikcoreException(Status.NotFound, "Connect to a server first."),
            controlPlaybackOnServer);
        LibraryKey = remoteLibraryKey;
    }

    private void SelectRemote(RemoteSession session, bool serverPlayback)
    {
        using var library = session.OpenLibrary();
        musikcore.ConfigurePlaybackDestination(serverPlayback ? PlaybackDestination.Remote : PlaybackDestination.Local,
            serverPlayback ? library : null);
        musikcore.SetLibrary(library);
        IsRemote = true;
    }

    internal async Task Connect(ServerSettings settings)
    {
        var host = settings.Host;
        var password = settings.Password;
        var websocketPort = settings.MetadataPort;
        var audioPort = settings.AudioPort;
        var tls = settings.Tls;
        var allowUntrustedCertificate = settings.AllowUntrustedCertificate;
        if (settings.ConnectLocal)
        {
            var local = musikcore.GetServerConfiguration();
            host = local.UseIpv6 ? "localhost" : "127.0.0.1";
            password = local.Password;
            websocketPort = local.MetadataPort;
            audioPort = local.AudioPort;
            tls = allowUntrustedCertificate = false;
        }
        var candidate = musikcore.CreateRemoteSession(new RemoteOptions(host)
        {
            Password = password,
            WebSocketPort = websocketPort,
            AudioPort = audioPort,
            UseWebSocketTls = tls,
            UseAudioTls = tls,
            AllowUntrustedAudioCertificate = tls && allowUntrustedCertificate
        });
        try
        {
            await candidate.ConnectAsync();
            SelectRemote(candidate, settings.ControlPlaybackOnServer);
            controlPlaybackOnServer = settings.ControlPlaybackOnServer;
            remote?.Dispose();
            remote = candidate;
            RemoteHost = settings.Host;
            remoteLibraryKey = $"remote:{host.ToLowerInvariant()}:{websocketPort}:{audioPort}:{tls}:{allowUntrustedCertificate}";
            LibraryKey = remoteLibraryKey;
        }
        finally
        {
            if (candidate != remote)
            {
                candidate.Dispose();
            }
        }
    }

    internal bool ReadSpectrum(float[] bins, out uint sampleRate) =>
        musikcore.TryReadSpectrum(bins, out sampleRate);

    internal string[] Visualizers() => musikcore.GetVisualizers().ToArray();

    internal bool VisualizerVisible() => musikcore.IsVisualizerVisible;

    internal void ShowVisualizer(int index) => musikcore.ShowVisualizer(index);

    internal void HideVisualizer() => musikcore.HideVisualizer();

    internal IReadOnlyList<string> IndexPaths() => musikcore.GetMusicFolders();

    internal IndexerState IndexerState() => musikcore.IndexerState;

    internal void AddIndexPath(string path) => musikcore.AddMusicFolder(path);

    internal void RemoveIndexPath(string path) => musikcore.RemoveMusicFolder(path);

    internal void Scan() => musikcore.ScheduleScan();

    internal Task<TrackList> Search(string text, TrackSort order = TrackSort.Album,
        IReadOnlyList<CategorySelection>? selections = null) =>
        musikcore.SearchTracksAsync(text, order, filter: new LibraryFilter
        {
            TrackFilter = text,
            Selections = selections ?? []
        });

    internal Task<TrackList> OpenCategory(TrackField field, long id, TrackSort order = TrackSort.Album) =>
        musikcore.OpenCategoryAsync(field, id, order);

    internal Task<TrackList> OpenPlaylist(long id) => musikcore.OpenPlaylistAsync(id);

    internal Task<CategoryPage> Categories(RelatedCategoriesQuery query, CancellationToken token) =>
        musikcore.GetRelatedCategoriesAsync(query, cancellationToken: token);

    internal async Task<byte[]> Cover(NowPlaying playing)
    {
        using var current = playbackSession!.OpenCurrentTrack();
        using var origin = current?.OpenLibrary();
        if (origin is null || current!.Id != playing.Id || origin.GetStatus().Uuid != playing.LibraryUuid)
        {
            throw new MusikcoreException(Status.StaleSnapshot, "Playback changed.");
        }
        return await musikcore.ReadArtworkAsync(playing.ThumbnailId, origin);
    }

    internal Context PlaylistContext => musikcore;

    internal bool CanEditSmartPlaylists => musikcore.GetLibraryStatus().Capabilities
        .HasFlag(LibraryCapabilities.SmartPlaylists | LibraryCapabilities.Write);

    internal async Task<LibraryEntry[]> Playlists(TrackReference? track = null)
    {
        using var origin = track?.OpenLibrary();
        if (origin is not null && !IsSelected(origin))
        {
            throw new MusikcoreException(Status.LibraryMismatch, "Choose a playlist in the track's own library.");
        }
        var entries = await musikcore.GetPlaylistsAsync(origin);
        var names = CultureInfo.CurrentCulture.CompareInfo.GetStringComparer(
            CompareOptions.IgnoreCase | CompareOptions.NumericOrdering);
        return entries
            .Where(entry => track is null || entry.Kind == PlaylistKind.Manual)
            .OrderByDescending(entry => entry.Kind == PlaylistKind.Smart)
            .ThenBy(entry => entry.Name, names)
            .ThenBy(entry => entry.Id)
            .ToArray();
    }

    internal bool IsSelected(Library origin)
    {
        try
        {
            using var selected = musikcore.OpenSelectedLibrary();
            return origin.SameLibrary(selected);
        }
        catch (MusikcoreException error) when (error.Status == Status.NotFound)
        {
            return false;
        }
    }

    internal Task<long> CreatePlaylist(string name) => musikcore.CreatePlaylistAsync(name);

    internal Task<long> ReplacePlaylistTracks(long id, long[] ids) => musikcore.ReplacePlaylistTracksAsync(id, ids);

    internal Task<long> RenamePlaylist(long id, string name) => musikcore.RenamePlaylistAsync(id, name);

    internal Task<long> DeletePlaylist(long id) => musikcore.DeletePlaylistAsync(id);

    internal Task<long> AppendPlaylist(long id, TrackReference track)
    {
        using var origin = track.OpenLibrary();
        if (!IsSelected(origin))
        {
            throw new MusikcoreException(Status.LibraryMismatch, "Choose a playlist in the track's own library.");
        }
        return musikcore.AppendPlaylistAsync(id, [track.Id], origin);
    }

    internal TrackList MakeResult(long[] ids) => musikcore.CreateTrackList(ids);

    private (string Name, bool Selected) QueueLibrary(TrackList tracks, int index)
    {
        // Server-controlled queues may expose display metadata without a library handle.
        if (tracks.GetId(index) == 0)
        {
            return ("", false);
        }
        try
        {
            using var track = tracks.OpenTrack(index);
            using var library = track.OpenLibrary();
            var status = library.GetStatus();
            var name = status.Kind == LibraryKind.Local ? "Local" :
                string.IsNullOrEmpty(status.Endpoint) ? "Remote" : status.Endpoint;
            return (name, IsSelected(library));
        }
        catch (MusikcoreException error) when (error.Status == Status.NotFound)
        {
            return ("", false);
        }
    }

    internal async Task<Track[]> Read(TrackList result, int offset, int limit, bool queueRows, CancellationToken cancellationToken)
    {
        var page = await musikcore.ReadTracksAsync(result,
            new[] { TrackFields.Title, TrackFields.Artist, TrackFields.Album, TrackFields.Duration },
            offset, limit, cancellationToken);
        cancellationToken.ThrowIfCancellationRequested();
        return page.Rows.Select((row, index) =>
        {
            var (name, selected) = queueRows ? QueueLibrary(result, offset + index) : ("", true);
            return new Track(offset + index, row.Id,
                First(page, index, TrackFields.Title), First(page, index, TrackFields.Artist),
                First(page, index, TrackFields.Album), First(page, index, TrackFields.Duration),
                queueRows && row.Values.All(field => field.Count == 0), name, selected);
        }).ToArray();
    }

    internal PlayQueue Queue() => playbackSession!.GetQueue();

    internal void Play(TrackList result, int row, long expectedId)
    {
        if (result.GetId(row) != expectedId)
        {
            throw new MusikcoreException(Status.StaleSnapshot, "The track list changed. Select the track again.");
        }
        playbackSession!.Play(result, row);
    }
    internal void PlayQueueEntry(PlayQueue queue, int row) => playbackSession!.PlayQueueEntry(queue, row);

    internal void MoveQueueTrack(PlayQueue queue, int from, int to) =>
        playbackSession!.MoveQueueRow(queue, from, to);

    internal void Enqueue(TrackList result, int row, TrackAction action)
    {
        using var track = result.OpenTrack(row);
        playbackSession!.UseTrack(track, action);
    }

    internal void ClearQueue() => playbackSession!.ClearQueue();

    internal void RemoveQueueRows(PlayQueue displayed, int[] positions)
    {
        if (positions.Length > 1 && playbackSession!.GetStatus().Destination == PlaybackDestination.Remote)
        {
            throw new MusikcoreException(Status.InvalidArgument, "Remove one track at a time from a server queue.");
        }

        // Each removal changes the revision. Removing from the end keeps the
        // positions of all earlier entries valid, even when tracks repeat.
        var count = displayed.Count;
        foreach (var row in positions.OrderDescending())
        {
            using var current = Queue();
            if (current.Count != count || (count == displayed.Count && !displayed.HasSameEntries(current)))
            {
                throw new MusikcoreException(Status.StaleSnapshot, "The queue changed. Select the tracks again.");
            }
            playbackSession!.RemoveQueueRow(current, row);
            count--;
        }
    }

    internal void ReloadOutput() => musikcore.ReloadOutput();

    internal void Control(PlaybackCommand command) => playbackSession!.Control(command);

    internal void Seek(TimeSpan position) => playbackSession!.Seek(position);

    internal void SetVolume(double volume) => playbackSession!.SetVolume(volume);

    internal PlaybackState GetPlaybackState() => playbackSession!.GetState();

    internal NowPlaying GetTrackMetadata()
    {
        var page = playbackSession!.GetCurrentTrackMetadata();
        if (page is null || page.Rows.Count == 0)
        {
            return new(0, "", "", "", "", false, null, 0);
        }

        using var current = playbackSession.OpenCurrentTrack();
        using var origin = current?.OpenLibrary();
        long.TryParse(First(page, 0, TrackFields.ThumbnailId), out var thumbnailId);
        return new(page.Rows[0].Id, First(page, 0, TrackFields.Title),
            First(page, 0, TrackFields.Artist), First(page, 0, TrackFields.Album), First(page, 0, TrackFields.Genre),
            origin is not null && IsSelected(origin), origin?.GetStatus().Uuid, thumbnailId);
    }

    private static string First(TrackPage page, int row, TrackField field) =>
        page.TryGetFirstValue(row, field, out var value) ? value : "";

    internal EqualizerState Equalizer() => musikcore.GetEqualizer();

    internal void SetEqualizerGains(double[] gains) => musikcore.SetEqualizerGains(gains);

    internal void SetEqualizerEnabled(bool enabled) => musikcore.SetEqualizerEnabled(enabled);

    internal OutputSettings Output()
    {
        var config = musikcore.GetOutputConfiguration();
        return new OutputSettings(config.Drivers.ToArray(), config.SelectedDriver,
            config.Devices.Select(device => new OutputDevice(device.Id, device.Name)).ToArray(),
            config.SelectedDevice.Id, config.Transport);
    }

    internal void SelectDriver(string driver) => musikcore.SelectOutputDriver(driver);

    internal void SelectDevice(string driver, string device) => musikcore.SelectOutputDevice(driver, device);

    internal void SelectTransport(OutputTransport transport) => musikcore.SetOutputTransport(transport);

    internal Plugin[] Plugins() => musikcore.GetPlugins().OrderBy(plugin => plugin.Name.Length == 0 ? plugin.Filename : plugin.Name)
        .Select(plugin => new Plugin(plugin.Id, plugin.Name, plugin.Version, plugin.Filename, plugin.Enabled)).ToArray();

    internal void EnablePlugin(string file, bool enabled) => musikcore.SetPluginEnabled(file, enabled);

    internal IReadOnlyList<PluginSetting> Settings(string pluginId)
    {
        try
        {
            return musikcore.GetPluginSettings(pluginId);
        }
        catch (MusikcoreException error) when (error.Status == Status.Unsupported)
        {
            return [];
        }
    }

    internal void WriteSetting(string pluginId, string key, SettingValue value) =>
        musikcore.SetPluginSetting(pluginId, key, value);

    public void Dispose()
    {
        if (disposed)
        {
            return;
        }

        foreach (var subscription in subscriptions)
        {
            subscription.Dispose();
        }
        subscriptions.Clear();
        playbackSession?.Dispose();
        remote?.Dispose();
        remote = null;
        musikcore.Dispose();
        disposed = true;
    }
}
