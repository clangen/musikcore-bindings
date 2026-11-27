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

/// <summary>The order of tracks in a catalog search or category result.</summary>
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
/// An owned catalog result whose membership and order are retained, including duplicates.
/// IDs are scoped to the originating catalog. Reading a page resolves current metadata.
/// </summary>
public sealed class TrackResult : SafeHandleZeroOrMinusOneIsInvalid
{
    private TrackResult(nint value) : base(ownsHandle: true) => SetHandle(value);

    /// <summary>Adopts an owned native result and clears the calling code's handle slot.</summary>
    public static TrackResult DangerousAdopt(ref nint value)
    {
        if (value == 0)
        {
            throw new ArgumentException("An owned track result is required.", nameof(value));
        }

        var result = new TrackResult(value);
        value = 0;
        return result;
    }

    /// <summary>The number of retained tracks.</summary>
    public int Count => checked((int)mc_track_result_get_count(this));

    /// <summary>Returns the ID at the given zero-based position.</summary>
    public long GetId(int index)
    {
        ArgumentOutOfRangeException.ThrowIfNegative(index);
        ArgumentOutOfRangeException.ThrowIfGreaterThanOrEqual(index, Count);
        return mc_track_result_get_id(this, (nuint)index);
    }

    /// <summary>Copies all retained IDs in order.</summary>
    public long[] GetIds()
    {
        var ids = new long[Count];
        for (int i = 0; i < ids.Length; i++)
        {
            ids[i] = mc_track_result_get_id(this, (nuint)i);
        }

        return ids;
    }

    /// <summary>Reports whether the row begins an album group in this sort order.</summary>
    public bool StartsAlbum(int row)
    {
        ArgumentOutOfRangeException.ThrowIfNegative(row);
        return mc_track_result_starts_album(this, (nuint)row) != 0;
    }

    /// <summary>Returns the album group's total length at its first row, or zero elsewhere.</summary>
    public TimeSpan GetAlbumDuration(int row)
    {
        ArgumentOutOfRangeException.ThrowIfNegative(row);
        return TimeSpan.FromSeconds(mc_track_result_get_album_duration(this, (nuint)row));
    }

    /// <summary>Opens an owned track identity with its original catalog.</summary>
    public TrackReference OpenTrack(int row)
    {
        ArgumentOutOfRangeException.ThrowIfNegative(row);
        nint value = 0;
        try
        {
            ThrowIfFailed(mc_track_result_get_ref(this, (nuint)row, ref value));
            return TrackReference.Adopt(ref value);
        }
        finally
        {
            mc_track_ref_destroy(ref value);
        }
    }

    protected override bool ReleaseHandle()
    {
        mc_track_result_destroy(ref handle);
        return true;
    }
}

public sealed unsafe partial class Context
{
    /// <summary>Opens a retained search on the selected catalog. Dispatch on the owner thread to complete it.</summary>
    public Task<TrackResult> SearchTracksAsync(string text = "", TrackSort sort = TrackSort.Album,
        SearchMode mode = SearchMode.Substring, Library? library = null, CancellationToken cancellationToken = default, LibraryFilter? filter = null)
    {
        var context = DangerousGetHandle();
        using var borrowed = new LibraryBorrow(library);
        ArgumentNullException.ThrowIfNull(text);
        filter ??= new LibraryFilter { TrackFilter = text, TrackMatchMode = mode };
        return WithLibraryFilter(filter, browse =>
        {
            var query = new Search { Size = (uint)sizeof(Search), Filter = browse, Sort = sort };
            return Submit<TrackResult>(cancellationToken, (nint callback, nint data, out ulong id) =>
                mc_library_open_track_search_async(context, borrowed.Handle, in query, callback, data, out id),
                TrackResult.DangerousAdopt, mc_track_result_destroy);
        });
    }

    /// <summary>Opens a retained result for a metadata category, including an uncategorized ID of zero.</summary>
    public Task<TrackResult> OpenCategoryAsync(TrackField field, long categoryId, TrackSort sort = TrackSort.Album,
        Library? library = null, CancellationToken cancellationToken = default)
    {
        var context = DangerousGetHandle();
        using var borrowed = new LibraryBorrow(library);
        var view = AllocateUtf8(field.Name);
        try
        {
            return Submit<TrackResult>(cancellationToken, (nint callback, nint data, out ulong id) =>
                mc_library_open_category_async(context, borrowed.Handle, view, categoryId, sort, callback, data, out id),
                TrackResult.DangerousAdopt, mc_track_result_destroy);
        }
        finally
        {
            Marshal.FreeCoTaskMem(view.Data);
        }
    }

    /// <summary>Opens a saved playlist in its stored order, preserving duplicate IDs.</summary>
    public Task<TrackResult> OpenPlaylistAsync(long playlistId, Library? library = null, CancellationToken cancellationToken = default)
    {
        var context = DangerousGetHandle();
        using var borrowed = new LibraryBorrow(library);
        return Submit<TrackResult>(cancellationToken, (nint callback, nint data, out ulong id) =>
            mc_library_open_playlist_async(context, borrowed.Handle, playlistId, callback, data, out id),
            TrackResult.DangerousAdopt, mc_track_result_destroy);
    }

    /// <summary>Opens the tracks retained below a directory in the selected catalog.</summary>
    public Task<TrackResult> OpenDirectoryAsync(string directory, Library? library = null, CancellationToken cancellationToken = default)
    {
        var context = DangerousGetHandle();
        using var borrowed = new LibraryBorrow(library);
        ArgumentException.ThrowIfNullOrEmpty(directory);
        var view = AllocateUtf8(directory);
        try
        {
            return Submit<TrackResult>(cancellationToken, (nint callback, nint data, out ulong id) =>
                mc_library_open_directory_async(context, borrowed.Handle, view, callback, data, out id),
                TrackResult.DangerousAdopt, mc_track_result_destroy);
        }
        finally
        {
            Marshal.FreeCoTaskMem(view.Data);
        }
    }

    /// <summary>Copies catalog-scoped IDs into a retained result in the order provided.</summary>
    public TrackResult CreateTrackResult(ReadOnlySpan<long> trackIds, Library? library = null)
    {
        _ = DangerousGetHandle();
        using var selected = library is null ? OpenSelectedLibrary() : null;
        using var catalog = new LibraryBorrow(library ?? selected);
        nint result = 0;
        try
        {
            fixed (long* ids = trackIds)
            {
                ThrowIfFailed(mc_library_make_track_result(catalog.Handle, ids, (nuint)trackIds.Length, ref result));
            }

            return TrackResult.DangerousAdopt(ref result);
        }
        finally
        {
            mc_track_result_destroy(ref result);
        }
    }

    /// <summary>Fetches current metadata for a range without changing the retained membership or order.</summary>
    public Task<TrackPage> ReadTracksAsync(TrackResult result, IReadOnlyList<TrackField>? fields = null,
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
                    Size = (uint)sizeof(TrackRange),
                    Offset = (nuint)offset,
                    Limit = (nuint)limit,
                    Fields = (StringView*)address,
                    FieldCount = count
                };
                return mc_track_result_read_async(context, result, in range, callback, data, out id);
            });
    }
}
