using Microsoft.UI.Dispatching;
using Musikcore;

namespace Musikcube.WinUI;

internal record Choice(long Id, string Name)
{
    public override string ToString() => Name;
}
internal sealed record Album(long Id, string Name, string Artist, long Cover);
internal sealed record Track(int Row, long Id, string Title, string Artist, string Album, string Duration);
internal sealed record NowPlaying(long Id, string Title, string Artist, string Album, string Genre);
internal sealed record OutputDevice(string Id, string Name)
{
    public override string ToString() => Name;
}
internal sealed record OutputSettings(string[] Drivers, string Driver, OutputDevice[] Devices, string Device, OutputTransport Transport);
internal sealed record Plugin(string Id, string Name, string Version, string Filename, bool Enabled)
{
    public override string ToString() => Name;
}
internal sealed class Core : IDisposable
{
    private readonly DispatcherQueue queue;
    private readonly Context musikcore;
    private RemoteSession? remote;
    private Playback? playbackSession;
    private int scheduled;
    private bool disposed;
    private bool remoteFacetsAvailable = true;
    private string remoteCatalogKey = "";
    internal bool IsRemote { get; private set; }
    internal string RemoteHost { get; private set; } = "";
    internal bool CanUseRemote => remote?.State == RemoteState.Connected;
    internal string CatalogKey { get; private set; } = "local";
    internal event Action<PlaybackEvent>? PlaybackUpdated;
    internal event Action? QueueUpdated;
    internal event Action<IndexerEvent, int>? IndexerUpdated;

    internal Core(DispatcherQueue queue)
    {
        this.queue = queue;
        var runtime = Path.Combine(AppContext.BaseDirectory, "musikcore");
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
            playbackSession.SetChangedObserver(change => PlaybackUpdated?.Invoke(change));
            playbackSession.SetQueueObserver(() => queue.TryEnqueue(() => QueueUpdated?.Invoke()));
            musikcore.SetIndexerObserver((change, updates) => IndexerUpdated?.Invoke(change, updates));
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
        musikcore.SelectLocalLibrary();
        IsRemote = false;
        CatalogKey = "local";
    }

    internal void UseRemote()
    {
        SelectRemote(remote ?? throw new MusikcoreException(Status.NotFound, "Connect to a server first."));
        CatalogKey = remoteCatalogKey;
    }

    private void SelectRemote(RemoteSession session)
    {
        musikcore.SelectRemoteLibrary(session);
        IsRemote = true;
    }

    internal async Task Connect(string host, string password, ushort websocketPort, ushort audioPort, bool tls, bool allowUntrustedCertificate)
    {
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
            SelectRemote(candidate);
            remote?.Dispose();
            remote = candidate;
            remoteFacetsAvailable = true;
            RemoteHost = host;
            remoteCatalogKey = $"remote:{host.ToLowerInvariant()}:{websocketPort}:{audioPort}:{tls}:{allowUntrustedCertificate}";
            CatalogKey = remoteCatalogKey;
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

    internal Task<TrackResult> Search(string text, TrackSort order = TrackSort.Album) =>
        musikcore.SearchTracksAsync(text, order);

    internal Task<TrackResult> OpenCategory(TrackField field, long id, TrackSort order = TrackSort.Album) =>
        musikcore.OpenCategoryAsync(field, id, order);

    internal Task<TrackResult> OpenPlaylist(long id) => musikcore.OpenPlaylistAsync(id);

    internal async Task<Choice[]> Categories(TrackField field) =>
        (await musikcore.GetCategoriesAsync(field)).Select(entry => new Choice(entry.Id, entry.Name)).ToArray();

    internal async Task<Album[]> Albums() =>
        (await musikcore.GetAlbumsAsync()).Select(album => new Album(album.Id, album.Title, album.Artist, album.ThumbnailId)).ToArray();

    internal Task<byte[]> Cover(long id) => musikcore.ReadArtworkAsync(id);

    internal async Task<Choice[][]?> Facets(string query, Choice?[] selected, Func<bool> isCurrent)
    {
        if (IsRemote && !remoteFacetsAvailable)
        {
            return null;
        }
        var results = new Choice[3][];
        try
        {
            for (int i = 0; i < results.Length; i++)
            {
                if (!isCurrent())
                {
                    return null;
                }
                var selections = selected.Select((choice, index) => (choice, index))
                    .Where(item => item.index != i && item.choice is not null)
                    .Select(item => new FacetSelection((FacetField)(item.index + 1), item.choice!.Id)).ToArray();
                var values = await musikcore.GetFacetsAsync((FacetField)(i + 1), query, selections);
                results[i] = values.Select(entry => new Choice(entry.Id, entry.Name)).ToArray();
            }
            return results;
        }
        catch (MusikcoreException exception) when (isCurrent() && IsRemote &&
            exception.Status is Status.Unsupported or Status.Io)
        {
            // Old servers do not recognize the facet request.
            remoteFacetsAvailable = false;
            return null;
        }
    }

    internal async Task<Choice[]> Playlists() =>
        (await musikcore.GetPlaylistsAsync()).Select(entry => new Choice(entry.Id, entry.Name)).ToArray();

    internal Task<long> CreatePlaylist(string name) => musikcore.CreatePlaylistAsync(name);

    internal Task<long> ReplacePlaylistTracks(long id, long[] ids) => musikcore.ReplacePlaylistTracksAsync(id, ids);

    internal Task<long> RenamePlaylist(long id, string name) => musikcore.RenamePlaylistAsync(id, name);

    internal Task<long> DeletePlaylist(long id) => musikcore.DeletePlaylistAsync(id);

    internal Task<long> AppendPlaylist(long id, long trackId) => musikcore.AppendPlaylistAsync(id, [trackId]);

    internal TrackResult MakeResult(long[] ids) => musikcore.CreateTrackResult(ids);

    internal async Task<Track[]> Read(TrackResult result, int offset, int limit, CancellationToken cancellationToken = default)
    {
        var page = await musikcore.ReadTracksAsync(result,
            new[] { TrackFields.Title, TrackFields.Artist, TrackFields.Album, TrackFields.Duration },
            offset, limit, cancellationToken);
        return page.Rows.Select((row, index) => new Track(offset + index, row.Id,
            First(page, index, TrackFields.Title), First(page, index, TrackFields.Artist),
            First(page, index, TrackFields.Album), First(page, index, TrackFields.Duration))).ToArray();
    }

    internal TrackResult Queue()
    {
        using var queue = playbackSession!.GetQueue();
        return queue.OpenTracks();
    }

    internal void Play(TrackResult result, int row, long expectedId)
    {
        if (result.GetId(row) != expectedId)
        {
            throw new MusikcoreException(Status.StaleSnapshot, "The track list changed. Select the track again.");
        }
        playbackSession!.Play(result, row);
    }
    internal void PlayQueueRow(int row, long expectedId)
    {
        using var queue = playbackSession!.GetQueue();
        var tracks = queue.GetIds();
        if (row < 0 || row >= tracks.Length || tracks[row] != expectedId)
        {
            throw new MusikcoreException(Status.StaleSnapshot, "The queue changed. Select the track again.");
        }

        playbackSession.PlayQueueRow(queue, row);
    }

    internal void MoveQueueTrack(long[] expected, int from, int to)
    {
        using var queue = playbackSession!.GetQueue();
        if (!queue.GetIds().SequenceEqual(expected))
        {
            throw new MusikcoreException(Status.StaleSnapshot, "The queue changed. Try the move again.");
        }

        playbackSession.MoveQueueRow(queue, from, to);
    }

    internal void PlayNext(long trackId)
    {
        using var result = MakeResult([trackId]);
        playbackSession!.InsertTracks(result, QueueInsertion.Next);
    }

    internal void Control(PlaybackCommand command) => playbackSession!.Control(command);

    internal void Seek(TimeSpan position) => playbackSession!.Seek(position);

    internal void SetVolume(double volume) => playbackSession!.SetVolume(volume);

    internal PlaybackSnapshot GetPlaybackSnapshot() => playbackSession!.GetSnapshot();

    internal NowPlaying GetTrackMetadata()
    {
        var page = playbackSession!.GetCurrentTrackMetadata();
        if (page is null || page.Rows.Count == 0)
        {
            return new(0, "", "", "", "");
        }

        return new(page.Rows[0].Id, First(page, 0, TrackFields.Title),
            First(page, 0, TrackFields.Artist), First(page, 0, TrackFields.Album), First(page, 0, TrackFields.Genre));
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

    internal Plugin[] Plugins() => musikcore.GetPlugins().OrderBy(plugin => plugin.Name)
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

    internal void WriteSetting(string pluginId, string key, PreferenceValue value) =>
        musikcore.SetPluginSetting(pluginId, key, value);

    public void Dispose()
    {
        if (disposed)
        {
            return;
        }

        playbackSession?.Dispose();
        remote?.Dispose();
        remote = null;
        musikcore.Dispose();
        disposed = true;
    }
}
