using Microsoft.Win32.SafeHandles;
using System.Runtime.InteropServices;
using static Musikcore.Interop;
using static Musikcore.MusikcoreException;

namespace Musikcore;

/// <summary>How a search matches its text.</summary>
public enum SearchMode : uint
{
    Substring,
    RegularExpression
}

/// <summary>The order of tracks in a library search or category result.</summary>
public enum TrackSort : uint
{
    Album,
    Title,
    Artist,
    DateAddedAscending,
    DateAddedDescending,
    DateUpdatedAscending,
    DateUpdatedDescending,
    LastPlayedAscending,
    LastPlayedDescending,
    RatingAscending,
    RatingDescending,
    PlayCountAscending,
    PlayCountDescending,
    Genre,
    Duration
}

/// <summary>
/// An owned library result whose membership and order are retained, including duplicates.
/// IDs are scoped to the originating library. Reading a page resolves current metadata.
/// </summary>
public sealed class TrackList : SafeHandleZeroOrMinusOneIsInvalid
{
    private TrackList(nint value) : base(ownsHandle: true) => SetHandle(value);

    /// <summary>Adopts an owned native result and clears the calling code's handle slot.</summary>
    public static TrackList DangerousAdopt(ref nint value)
    {
        if (value == 0)
        {
            throw new ArgumentException("An owned track result is required.", nameof(value));
        }

        var result = new TrackList(value);
        value = 0;
        return result;
    }

    /// <summary>The number of retained tracks.</summary>
    public int Count => checked((int)mc_track_list_get_count(this));

    /// <summary>Returns the ID at the given zero-based position.</summary>
    public long GetId(int index)
    {
        ArgumentOutOfRangeException.ThrowIfNegative(index);
        ArgumentOutOfRangeException.ThrowIfGreaterThanOrEqual(index, Count);
        return mc_track_list_get_id(this, (nuint)index);
    }

    /// <summary>
    /// Copies one or more rows in order, retaining duplicates and each track's library.
    /// The returned list is independent of this list. If a row is unavailable or out of range,
    /// the whole selection fails.
    /// </summary>
    public unsafe TrackList CopyRows(ReadOnlySpan<int> rows)
    {
        ArgumentOutOfRangeException.ThrowIfZero(rows.Length);
        var positions = new nuint[rows.Length];
        for (int i = 0; i < rows.Length; i++)
        {
            ArgumentOutOfRangeException.ThrowIfNegative(rows[i]);
            positions[i] = (nuint)rows[i];
        }

        nint selected = 0;
        try
        {
            fixed (nuint* indices = positions)
            {
                ThrowIfFailed(mc_track_list_copy_rows(this, indices, (nuint)positions.Length, ref selected));
            }
            return DangerousAdopt(ref selected);
        }
        finally
        {
            mc_track_list_destroy(ref selected);
        }
    }

    /// <summary>Copies row IDs in order. IDs are local to each row's library and can be zero for inaccessible tracks.</summary>
    public long[] GetIds()
    {
        var ids = new long[Count];
        for (int i = 0; i < ids.Length; i++)
        {
            ids[i] = mc_track_list_get_id(this, (nuint)i);
        }

        return ids;
    }

    /// <summary>Reports whether the row begins an album group in this sort order.</summary>
    public bool StartsAlbum(int row)
    {
        ArgumentOutOfRangeException.ThrowIfNegative(row);
        return mc_track_list_starts_album(this, (nuint)row) != 0;
    }

    /// <summary>Returns the album group's total length at its first row, or zero elsewhere.</summary>
    public TimeSpan GetAlbumDuration(int row)
    {
        ArgumentOutOfRangeException.ThrowIfNegative(row);
        return TimeSpan.FromSeconds(mc_track_list_get_album_duration(this, (nuint)row));
    }

    /// <summary>Opens an owned track identity with its original library.</summary>
    public TrackReference OpenTrack(int row)
    {
        ArgumentOutOfRangeException.ThrowIfNegative(row);
        nint value = 0;
        try
        {
            ThrowIfFailed(mc_track_list_get_ref(this, (nuint)row, ref value));
            return TrackReference.Adopt(ref value);
        }
        finally
        {
            mc_track_ref_destroy(ref value);
        }
    }

    protected override bool ReleaseHandle()
    {
        mc_track_list_destroy(ref handle);
        return true;
    }
}

public sealed unsafe partial class Context
{
    /// <summary>Opens a retained search on the selected library. Dispatch on the owner thread to complete it.</summary>
    public Task<TrackList> SearchTracksAsync(string text = "", TrackSort sort = TrackSort.Album,
        SearchMode mode = SearchMode.Substring, Library? library = null, CancellationToken cancellationToken = default, LibraryFilter? filter = null)
    {
        var context = DangerousGetHandle();
        using var borrowed = new LibraryBorrow(library);
        ArgumentNullException.ThrowIfNull(text);
        filter ??= new LibraryFilter { TrackFilter = text, TrackMatchMode = mode };
        return WithLibraryFilter(filter, browse =>
        {
            var query = new Search { Size = (uint)sizeof(Search), Filter = browse, Sort = sort };
            return Submit<TrackList>(cancellationToken, (nint callback, nint data, out ulong id) =>
                mc_library_open_track_search_async(context, borrowed.Handle, in query, callback, data, out id),
                TrackList.DangerousAdopt, mc_track_list_destroy);
        });
    }

    /// <summary>Opens a retained result for a metadata category, including an uncategorized ID of zero.</summary>
    public Task<TrackList> OpenCategoryAsync(TrackField field, long categoryId, TrackSort sort = TrackSort.Album,
        Library? library = null, CancellationToken cancellationToken = default)
    {
        var context = DangerousGetHandle();
        using var borrowed = new LibraryBorrow(library);
        var view = AllocateUtf8(field.Name);
        try
        {
            return Submit<TrackList>(cancellationToken, (nint callback, nint data, out ulong id) =>
                mc_library_open_category_async(context, borrowed.Handle, view.Data, categoryId, sort, callback, data, out id),
                TrackList.DangerousAdopt, mc_track_list_destroy);
        }
        finally
        {
            Marshal.FreeCoTaskMem(view.Data);
        }
    }

    /// <summary>Evaluates a smart playlist or opens manual entries in stored order, preserving duplicate IDs.</summary>
    public Task<TrackList> OpenPlaylistAsync(long playlistId, Library? library = null, CancellationToken cancellationToken = default)
    {
        var context = DangerousGetHandle();
        using var borrowed = new LibraryBorrow(library);
        return Submit<TrackList>(cancellationToken, (nint callback, nint data, out ulong id) =>
            mc_library_open_playlist_async(context, borrowed.Handle, playlistId, callback, data, out id),
            TrackList.DangerousAdopt, mc_track_list_destroy);
    }

    /// <summary>Opens the tracks retained below a directory in the selected library.</summary>
    public Task<TrackList> OpenDirectoryAsync(string directory, Library? library = null, CancellationToken cancellationToken = default)
    {
        var context = DangerousGetHandle();
        using var borrowed = new LibraryBorrow(library);
        ArgumentException.ThrowIfNullOrEmpty(directory);
        var view = AllocateUtf8(directory);
        try
        {
            return Submit<TrackList>(cancellationToken, (nint callback, nint data, out ulong id) =>
                mc_library_open_directory_async(context, borrowed.Handle, view.Data, callback, data, out id),
                TrackList.DangerousAdopt, mc_track_list_destroy);
        }
        finally
        {
            Marshal.FreeCoTaskMem(view.Data);
        }
    }

    /// <summary>Copies library-scoped IDs into a retained result in the order provided.</summary>
    public TrackList CreateTrackList(ReadOnlySpan<long> trackIds, Library? library = null)
    {
        _ = DangerousGetHandle();
        using var selected = library is null ? OpenSelectedLibrary() : null;
        using var borrowed = new LibraryBorrow(library ?? selected);
        nint result = 0;
        try
        {
            fixed (long* ids = trackIds)
            {
                ThrowIfFailed(mc_library_make_track_list(borrowed.Handle, ids, (nuint)trackIds.Length, ref result));
            }

            return TrackList.DangerousAdopt(ref result);
        }
        finally
        {
            mc_track_list_destroy(ref result);
        }
    }

    /// <summary>Fetches current metadata for a range without changing the retained membership or order.</summary>
    public Task<TrackPage> ReadTracksAsync(TrackList result, IReadOnlyList<TrackField>? fields = null,
        int offset = 0, int limit = 0, CancellationToken cancellationToken = default)
    {
        var context = DangerousGetHandle();
        ArgumentNullException.ThrowIfNull(result);
        ArgumentOutOfRangeException.ThrowIfNegative(offset);
        ArgumentOutOfRangeException.ThrowIfNegative(limit);
        return SubmitPage(fields, cancellationToken,
            (nint address, nuint count, nint callback, nint data, out ulong id) =>
            {
                var range = new TrackRange
                {
                    Offset = (nuint)offset,
                    Limit = (nuint)limit,
                    Fields = (nint*)address,
                    FieldCount = count
                };
                return mc_track_list_read_async(context, result, in range, callback, data, out id);
            });
    }
}
