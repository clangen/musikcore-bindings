using Microsoft.Win32.SafeHandles;
using System.Runtime.InteropServices;
using static Musikcore.Interop;
using static Musikcore.MusikcoreException;

namespace Musikcore;

/// <summary>Where to insert tracks in the current play queue.</summary>
public enum QueueInsertion : uint
{
    Next = 2,
    Append,
    Prepend
}

/// <summary>An owned snapshot of the queue, with a revision used to reject stale updates.</summary>
public sealed unsafe class PlayQueue : SafeHandleZeroOrMinusOneIsInvalid
{
    internal PlayQueue(nint value) : base(ownsHandle: true) => SetHandle(value);

    /// <summary>Number of captured entries, including tracks without a track ID in the library.</summary>
    public int Count => checked((int)mc_play_queue_get_count(this));

    /// <summary>Revision of the captured entries.</summary>
    public ulong Revision => mc_play_queue_get_revision(this);

    /// <summary>The actively playing row, or null when no row is active.</summary>
    public int? CurrentRow => RowOrNull(mc_play_queue_get_current_index(this));

    /// <summary>The retained position, including after playback stops.</summary>
    public int? RetainedRow => RowOrNull(mc_play_queue_get_retained_index(this));

    /// <summary>Whether the captured queue is shuffled.</summary>
    public bool IsShuffled => mc_play_queue_is_shuffled(this) != 0;

    /// <summary>
    /// Copies IDs if all rows belong to one library. Mixed and display-only queues return an empty array.
    /// Use Count for the queue size and OpenTracks to access individual rows.
    /// </summary>
    public long[] GetIds()
    {
        bool retained = false;
        try
        {
            DangerousAddRef(ref retained);
            var ids = mc_play_queue_get_ids(DangerousGetHandle(), out var count);
            return new ReadOnlySpan<long>(ids, checked((int)count)).ToArray();
        }
        finally
        {
            if (retained)
            {
                DangerousRelease();
            }
        }
    }

    /// <summary>Checks whether the queue membership and row order have the same revision.</summary>
    public bool HasSameEntries(PlayQueue other)
    {
        ArgumentNullException.ThrowIfNull(other);
        return mc_play_queue_same_entries(this, other) != 0;
    }

    /// <summary>Opens the captured tracks with each row's originating library.</summary>
    public TrackList OpenTracks()
    {
        nint result = 0;
        try
        {
            ThrowIfFailed(mc_play_queue_get_tracks(this, ref result));
            return TrackList.DangerousAdopt(ref result);
        }
        finally
        {
            mc_track_list_destroy(ref result);
        }
    }

    protected override bool ReleaseHandle()
    {
        mc_play_queue_destroy(ref handle);
        return true;
    }

    private static int? RowOrNull(nuint row) => row == nuint.MaxValue ? null : checked((int)row);
}

public sealed partial class Playback
{
    /// <summary>Captures the current play queue on the playback owner thread.</summary>
    public PlayQueue GetQueue()
    {
        var playback = DangerousGetHandle();
        nint value = 0;
        try
        {
            ThrowIfFailed(mc_playback_get_queue(playback, ref value));
            var queue = new PlayQueue(value);
            value = 0;
            return queue;
        }
        finally
        {
            mc_play_queue_destroy(ref value);
        }
    }

    /// <summary>Plays the row if the supplied snapshot is still current.</summary>
    public void PlayQueueEntry(PlayQueue queue, int row)
    {
        ArgumentNullException.ThrowIfNull(queue);
        ArgumentOutOfRangeException.ThrowIfNegative(row);
        ThrowIfFailed(mc_playback_play_queue_entry(DangerousGetHandle(), queue, (nuint)row));
    }

    /// <summary>Moves a row if the supplied snapshot is still current.</summary>
    public void MoveQueueRow(PlayQueue queue, int from, int to)
    {
        ArgumentNullException.ThrowIfNull(queue);
        ArgumentOutOfRangeException.ThrowIfNegative(from);
        ArgumentOutOfRangeException.ThrowIfNegative(to);
        ThrowIfFailed(mc_playback_queue_move(DangerousGetHandle(), queue, (nuint)from, (nuint)to));
    }

    /// <summary>Removes a row if the supplied snapshot is still current.</summary>
    public void RemoveQueueRow(PlayQueue queue, int row)
    {
        ArgumentNullException.ThrowIfNull(queue);
        ArgumentOutOfRangeException.ThrowIfNegative(row);
        ThrowIfFailed(mc_playback_queue_remove(DangerousGetHandle(), queue, (nuint)row));
    }

    /// <summary>Clears the current queue.</summary>
    public void ClearQueue() => ThrowIfFailed(mc_playback_queue_clear(DangerousGetHandle()));

    /// <summary>Replaces the queue with the supplied tracks without starting playback.</summary>
    public void ReplaceQueue(TrackList tracks)
    {
        ArgumentNullException.ThrowIfNull(tracks);
        ThrowIfFailed(mc_playback_replace_queue(DangerousGetHandle(), tracks));
    }

    /// <summary>Replaces the queue while retaining playback, using the given row as a lookup hint.</summary>
    public void HotSwapQueue(TrackList tracks, int row)
    {
        ArgumentNullException.ThrowIfNull(tracks);
        ArgumentOutOfRangeException.ThrowIfNegative(row);
        ThrowIfFailed(mc_playback_hot_swap_queue(DangerousGetHandle(), tracks, (nuint)row));
    }

    /// <summary>Inserts tracks into the current queue in retained order.</summary>
    public void InsertTracks(TrackList tracks, QueueInsertion position)
    {
        ArgumentNullException.ThrowIfNull(tracks);
        ThrowIfFailed(mc_playback_insert_result(DangerousGetHandle(), tracks, position));
    }
}

internal static unsafe partial class Interop
{
    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_playback_get_queue(nint playback, ref nint queue);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern void mc_play_queue_destroy(ref nint queue);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern long* mc_play_queue_get_ids(nint queue, out nuint count);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern nuint mc_play_queue_get_current_index(PlayQueue queue);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern nuint mc_play_queue_get_retained_index(PlayQueue queue);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern byte mc_play_queue_is_shuffled(PlayQueue queue);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern byte mc_play_queue_same_entries(PlayQueue queue, PlayQueue other);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_play_queue_get_tracks(PlayQueue queue, ref nint result);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_playback_play_queue_entry(nint playback, PlayQueue queue, nuint row);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_playback_queue_move(nint playback, PlayQueue queue, nuint from, nuint to);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_playback_queue_remove(nint playback, PlayQueue queue, nuint row);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_playback_queue_clear(nint playback);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_playback_replace_queue(nint playback, TrackList result);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_playback_hot_swap_queue(nint playback, TrackList result, nuint row);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_playback_insert_result(nint playback, TrackList result, QueueInsertion position);
}
