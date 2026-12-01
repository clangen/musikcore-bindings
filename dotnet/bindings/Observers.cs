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

/// <summary>An update to a playlist in the managed local catalog.</summary>
public enum PlaylistEvent : uint
{
    ContentsChanged,
    Created,
    Renamed,
    Deleted
}

public sealed unsafe partial class Context
{
    private readonly HashSet<ObserverSlot> observers = [];
    private readonly Queue<ExceptionDispatchInfo> observerFailures = [];
    private readonly ObserverSlot indexerObserver = new();
    private readonly ObserverSlot libraryObserver = new();
    private readonly ObserverSlot equalizerObserver = new();
    private readonly ObserverSlot playlistObserver = new();

    /// <summary>Replaces the indexer observer. It runs on Dispatch. Pass null to unsubscribe.</summary>
    public void SetIndexerObserver(Action<IndexerEvent, int>? observer)
    {
        var context = DangerousGetHandle();
        IndexerNotice? callback = observer is null ? null : (_, change, count) =>
            RunObserver(() => observer(change, count));
        indexerObserver.Set(this, callback, value => mc_indexer_set_callback(context, value, 0));
    }

    /// <summary>Observes selected-library changes on Dispatch. The flag identifies a selection change.</summary>
    public void SetLibraryObserver(Action<bool>? observer)
    {
        var context = DangerousGetHandle();
        LibraryNotice? callback = observer is null ? null : (_, selected) => RunObserver(() => observer(selected != 0));
        libraryObserver.Set(this, callback, value => mc_context_set_library_changed_callback(context, value, 0));
    }

    /// <summary>Observes equalizer updates on Dispatch. Pass null to unsubscribe.</summary>
    public void SetEqualizerObserver(Action? observer)
    {
        var context = DangerousGetHandle();
        Notice? callback = observer is null ? null : _ => RunObserver(observer);
        equalizerObserver.Set(this, callback, value => mc_context_set_equalizer_changed_callback(context, value, 0));
    }

    /// <summary>Observes managed local playlist changes on Dispatch. Pass null to unsubscribe.</summary>
    public void SetPlaylistObserver(Action<PlaylistEvent, long>? observer)
    {
        var context = DangerousGetHandle();
        PlaylistNotice? callback = observer is null ? null : (_, change, id) => RunObserver(() => observer(change, id));
        playlistObserver.Set(this, callback, value => mc_context_set_playlist_changed_callback(context, value, 0));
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

    internal sealed class ObserverSlot
    {
        private GCHandle root;

        internal void Set<T>(Context owner, T? callback, Func<T?, Status> register) where T : Delegate
        {
            var next = callback is null ? default : GCHandle.Alloc(callback);
            var added = false;
            try
            {
                if (next.IsAllocated)
                {
                    added = owner.observers.Add(this);
                }

                ThrowIfFailed(register(callback));
            }
            catch
            {
                if (added)
                {
                    owner.observers.Remove(this);
                }

                if (next.IsAllocated)
                {
                    next.Free();
                }

                throw;
            }

            Free();
            root = next;
            if (!next.IsAllocated)
            {
                owner.observers.Remove(this);
            }
        }

        internal void Release(Context owner)
        {
            Free();
            owner.observers.Remove(this);
        }

        internal void Free()
        {
            if (root.IsAllocated)
            {
                root.Free();
            }
        }
    }
}

public sealed partial class Playback
{
    private readonly Context.ObserverSlot changedObserver = new();
    private readonly Context.ObserverSlot queueObserver = new();

    /// <summary>Replaces the playback observer. It receives coalesced change kinds on Dispatch.</summary>
    public void SetChangedObserver(Action<PlaybackEvent>? observer)
    {
        var playback = DangerousGetHandle();
        PlaybackNotice? callback = observer is null ? null : (_, change) => context.RunObserver(() => observer(change));
        changedObserver.Set(context, callback, value => mc_playback_set_changed_callback(playback, value, 0, 0, 0));
    }

    /// <summary>Replaces the queue observer. It runs on Dispatch, and changes may be coalesced.</summary>
    public void SetQueueObserver(Action? observer)
    {
        var playback = DangerousGetHandle();
        Notice? callback = observer is null ? null : _ => context.RunObserver(observer);
        queueObserver.Set(context, callback, value => mc_playback_set_queue_changed_callback(playback, value, 0));
    }
}

internal static unsafe partial class Interop
{
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    internal delegate void Notice(nint data);

    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    internal delegate void PlaybackNotice(nint data, PlaybackEvent change);

    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    internal delegate void IndexerNotice(nint data, IndexerEvent change, int count);

    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    internal delegate void LibraryNotice(nint data, byte selected);

    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    internal delegate void PlaylistNotice(nint data, PlaylistEvent change, long playlistId);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_playback_set_changed_callback(
        nint playback, PlaybackNotice? callback, nint data, nint events, nuint count);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_playback_set_queue_changed_callback(nint playback, Notice? callback, nint data);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_indexer_set_callback(nint context, IndexerNotice? callback, nint data);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_context_set_library_changed_callback(nint context, LibraryNotice? callback, nint data);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_context_set_equalizer_changed_callback(nint context, Notice? callback, nint data);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_context_set_playlist_changed_callback(nint context, PlaylistNotice? callback, nint data);
}
