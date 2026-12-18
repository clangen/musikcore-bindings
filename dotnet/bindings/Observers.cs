using System.Runtime.ExceptionServices;
using System.Runtime.InteropServices;
using static Musikcore.Interop;
using static Musikcore.MusikcoreException;

namespace Musikcore;

/// <summary>Identifies the playback state that should be read again.</summary>
public enum PlaybackEvent
{
    Track = 1,
    State,
    Stream,
    Position,
    Volume,
    Mode,
    Target
}

/// <summary>An indexer's progress or terminal scan event.</summary>
public enum IndexerEvent : uint
{
    Started,
    Progress,
    Finished,
    Cancelled
}

/// <summary>An update to a playlist in a local library.</summary>
public enum PlaylistEvent : uint
{
    ContentsChanged,
    Created,
    Renamed,
    Deleted
}

public sealed unsafe partial class Context
{
    private readonly Queue<ExceptionDispatchInfo> observerFailures = [];

    /// <summary>Registers an independent listener on the context dispatcher. Dispose the returned subscription to disconnect.</summary>
    public Subscription RegisterIndexerListener(Action<IndexerEvent, int> observer)
    {
        ArgumentNullException.ThrowIfNull(observer);
        var context = DangerousGetHandle();
        IndexerNotice callback = (_, value) =>
        {
            var change = (IndexerEvent)value->Type;
            if (change <= IndexerEvent.Cancelled)
            {
                var count = value->Payload;
                RunObserver(() => observer(change, count));
            }
        };
        return Subscription.Create(callback, subscription =>
            mc_indexer_register_listener(context, callback, 0, ref subscription.Handle));
    }

    /// <summary>Registers an independent listener on the context dispatcher. Dispose the returned subscription to disconnect.</summary>
    public Subscription RegisterLibraryListener(Action<bool> observer)
    {
        ArgumentNullException.ThrowIfNull(observer);
        var context = DangerousGetHandle();
        LibraryNotice callback = (_, value) =>
        {
            if (value->Type == 0)
            {
                var selected = value->Payload != 0;
                RunObserver(() => observer(selected));
            }
        };
        return Subscription.Create(callback, subscription =>
            mc_library_register_listener(context, callback, 0, ref subscription.Handle));
    }

    /// <summary>
    /// Registers a listener on the dispatcher of a context with <see cref="Services.Plugins"/>.
    /// Dispose the returned subscription to disconnect.
    /// </summary>
    public Subscription RegisterEqualizerListener(Action observer)
    {
        ArgumentNullException.ThrowIfNull(observer);
        var context = DangerousGetHandle();
        Notice callback = (_, value) =>
        {
            if (value->Type == 0)
            {
                RunObserver(observer);
            }
        };
        return Subscription.Create(callback, subscription =>
            mc_equalizer_register_listener(context, callback, 0, ref subscription.Handle));
    }

    /// <summary>Watch one library across tab changes or omit it to follow the selection.
    /// Dispose the subscription to stop delivery on the context dispatcher.</summary>
    public Subscription RegisterPlaylistListener(Action<PlaylistEvent, long> observer, Library? library = null)
    {
        ArgumentNullException.ThrowIfNull(observer);
        var context = DangerousGetHandle();
        PlaylistNotice callback = (_, value) =>
        {
            var change = (PlaylistEvent)value->Type;
            if (change >= PlaylistEvent.ContentsChanged && change <= PlaylistEvent.Deleted)
            {
                var id = value->Payload;
                RunObserver(() => observer(change, id));
            }
        };
        using var borrowed = new LibraryBorrow(library);
        return Subscription.Create(callback, subscription =>
            mc_playlist_register_listener(context, borrowed.Handle, callback, 0, ref subscription.Handle));
    }

    internal void RunObserver(Action action)
    {
        try
        {
            action();
        }
        catch (Exception error)
        {
            observerFailures.Enqueue(ExceptionDispatchInfo.Capture(error));
        }
    }
}

public sealed unsafe partial class Playback
{
    /// <summary>Registers an independent listener on the context dispatcher. Dispose the returned subscription to disconnect.</summary>
    public Subscription RegisterListener(Action<PlaybackEvent> observer)
    {
        ArgumentNullException.ThrowIfNull(observer);
        var playback = DangerousGetHandle();
        PlaybackNotice callback = (_, value) =>
        {
            var change = (PlaybackEvent)value->Type;
            context.RunObserver(() => observer(change));
        };
        return Subscription.Create(callback, subscription =>
            mc_playback_register_listener(playback, callback, 0, 0, 0, ref subscription.Handle));
    }

    /// <summary>Registers an independent listener on the context dispatcher. Dispose the returned subscription to disconnect.</summary>
    public Subscription RegisterQueueListener(Action observer)
    {
        ArgumentNullException.ThrowIfNull(observer);
        var playback = DangerousGetHandle();
        Notice callback = (_, value) =>
        {
            if (value->Type == 0)
            {
                context.RunObserver(observer);
            }
        };
        return Subscription.Create(callback, subscription =>
            mc_play_queue_register_listener(playback, callback, 0, ref subscription.Handle));
    }
}

internal static unsafe partial class Interop
{
    /* Each native event starts with its size and type. Read the payload only
       for event types that define it, while the native callback is running. */
    [StructLayout(LayoutKind.Sequential)]
    internal struct NativeEvent<T> where T : unmanaged
    {
        internal uint Size;
        internal uint Type;
        internal T Payload;
    }

    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    internal delegate void Notice(nint data, NativeEvent<ulong>* value);

    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    internal delegate void PlaybackNotice(nint data, NativeEvent<ulong>* value);

    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    internal delegate void IndexerNotice(nint data, NativeEvent<int>* value);

    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    internal delegate void LibraryNotice(nint data, NativeEvent<byte>* value);

    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    internal delegate void PlaylistNotice(nint data, NativeEvent<long>* value);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_playback_register_listener(
        nint playback, PlaybackNotice callback, nint data, nint events, nuint count, ref nint subscription);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_play_queue_register_listener(nint playback, Notice callback, nint data, ref nint subscription);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_indexer_register_listener(nint context, IndexerNotice callback, nint data, ref nint subscription);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_library_register_listener(nint context, LibraryNotice callback, nint data, ref nint subscription);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_equalizer_register_listener(nint context, Notice callback, nint data, ref nint subscription);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_playlist_register_listener(nint context, nint library, PlaylistNotice callback, nint data, ref nint subscription);
}
