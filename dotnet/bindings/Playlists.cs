using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using static Musikcore.Interop;
using static Musikcore.MusikcoreException;

namespace Musikcore;

public sealed unsafe partial class Context
{
    /// <summary>Lists the saved playlists in the selected library.</summary>
    public Task<IReadOnlyList<LibraryEntry>> GetPlaylistsAsync(Library? library = null, CancellationToken cancellationToken = default)
    {
        var context = DangerousGetHandle();
        using var borrowed = new LibraryBorrow(library);
        return SubmitEntries(cancellationToken, (nint callback, nint data, out ulong id) =>
            mc_library_list_playlists_async(context, borrowed.Handle, callback, data, out id));
    }

    /// <summary>
    /// Creates a named playlist. Older remote servers can return zero for creation.
    /// Refresh before retrying an OutcomeUnknown error.
    /// </summary>
    public Task<long> CreatePlaylistAsync(string name, ReadOnlySpan<long> trackIds = default,
        Library? library = null, CancellationToken cancellationToken = default)
    {
        ArgumentException.ThrowIfNullOrWhiteSpace(name);
        return SavePlaylistAsync(0, name, trackIds, library, cancellationToken);
    }

    /// <summary>Replaces the tracks of an existing playlist without changing its name.</summary>
    public Task<long> ReplacePlaylistTracksAsync(long playlistId, ReadOnlySpan<long> trackIds,
        Library? library = null, CancellationToken cancellationToken = default)
    {
        ArgumentOutOfRangeException.ThrowIfNegativeOrZero(playlistId);
        return SavePlaylistAsync(playlistId, null, trackIds, library, cancellationToken);
    }

    private Task<long> SavePlaylistAsync(long playlistId, string? name, ReadOnlySpan<long> trackIds,
        Library? library, CancellationToken cancellationToken)
    {
        var title = name is null ? default : AllocateUtf8(name);
        try
        {
            var count = (nuint)trackIds.Length;
            fixed (long* ids = trackIds)
            {
                var address = (nint)ids;
                return SubmitPlaylistWrite(cancellationToken, library,
                    (nint context, nint libraryHandle, nint callback, nint data, out ulong id) =>
                        mc_library_save_playlist_async(context, libraryHandle, playlistId, title.Data, address, count, callback, data, out id));
            }
        }
        finally
        {
            Marshal.FreeCoTaskMem(title.Data);
        }
    }

    /// <summary>Changes a playlist's name. Refresh before retrying an OutcomeUnknown error.</summary>
    public Task<long> RenamePlaylistAsync(long playlistId, string name,
        Library? library = null, CancellationToken cancellationToken = default)
    {
        ArgumentNullException.ThrowIfNull(name);
        var title = AllocateUtf8(name);
        try
        {
            return SubmitPlaylistWrite(cancellationToken, library,
                (nint context, nint libraryHandle, nint callback, nint data, out ulong id) =>
                    mc_library_rename_playlist_async(context, libraryHandle, playlistId, title.Data, callback, data, out id));
        }
        finally
        {
            Marshal.FreeCoTaskMem(title.Data);
        }
    }

    /// <summary>Deletes a playlist. Refresh before retrying an OutcomeUnknown error.</summary>
    public Task<long> DeletePlaylistAsync(long playlistId, Library? library = null, CancellationToken cancellationToken = default) =>
        SubmitPlaylistWrite(cancellationToken, library, (nint context, nint libraryHandle, nint callback, nint data, out ulong id) =>
            mc_library_delete_playlist_async(context, libraryHandle, playlistId, callback, data, out id));

    /// <summary>Appends tracks in order. Refresh before retrying an OutcomeUnknown error.</summary>
    public Task<long> AppendPlaylistAsync(long playlistId, ReadOnlySpan<long> trackIds,
        Library? library = null, CancellationToken cancellationToken = default)
    {
        var count = (nuint)trackIds.Length;
        fixed (long* ids = trackIds)
        {
            var address = (nint)ids;
            return SubmitPlaylistWrite(cancellationToken, library,
                (nint context, nint libraryHandle, nint callback, nint data, out ulong id) =>
                    mc_library_append_playlist_async(context, libraryHandle, playlistId, address, count, callback, data, out id));
        }
    }

    /// <summary>Replaces playlist entries with a snapshot from the same library.</summary>
    public Task<long> ReplacePlaylistTracksAsync(long playlistId, TrackList tracks,
        Library? library = null, CancellationToken cancellationToken = default)
    {
        ArgumentOutOfRangeException.ThrowIfNegativeOrZero(playlistId);
        ArgumentNullException.ThrowIfNull(tracks);
        return SubmitPlaylistWrite(cancellationToken, library,
            (nint context, nint libraryHandle, nint callback, nint data, out ulong id) =>
                mc_library_save_playlist_from_tracks_async(context, libraryHandle, playlistId, default, tracks, callback, data, out id));
    }

    /// <summary>Appends an ordered snapshot from the same library.</summary>
    public Task<long> AppendPlaylistAsync(long playlistId, TrackList tracks,
        Library? library = null, CancellationToken cancellationToken = default)
    {
        ArgumentOutOfRangeException.ThrowIfNegativeOrZero(playlistId);
        ArgumentNullException.ThrowIfNull(tracks);
        return SubmitPlaylistWrite(cancellationToken, library,
            (nint context, nint libraryHandle, nint callback, nint data, out ulong id) =>
                mc_library_append_tracks_to_playlist_async(context, libraryHandle, playlistId, tracks, callback, data, out id));
    }

    private delegate Status PlaylistWrite(nint context, nint library, nint callback, nint data, out ulong id);

    private Task<long> SubmitPlaylistWrite(CancellationToken token, Library? library, PlaylistWrite submit)
    {
        var context = DangerousGetHandle();
        delegate* unmanaged[Cdecl]<Status, long, nint, nint, void> callback = &CompletePlaylistWrite;
        if (token.IsCancellationRequested)
        {
            return Task.FromCanceled<long>(token);
        }

        try
        {
            using var selected = library is null ? OpenSelectedLibrary() : null;
            using var borrowed = new LibraryBorrow(library ?? selected);
            return Submit<long>(token, (nint complete, nint data, out ulong id) =>
                submit(context, borrowed.Handle, complete, data, out id),
                (ref nint payload) => *(long*)payload, callbackAddress: (nint)callback);
        }
        catch (MusikcoreException error)
        {
            return Task.FromException<long>(error);
        }
    }

    [UnmanagedCallersOnly(CallConvs = [typeof(CallConvCdecl)])]
    private static void CompletePlaylistWrite(Status status, long playlistId, nint error, nint data) =>
        FinishRequest(status, (nint)(&playlistId), error, data);
}

internal static unsafe partial class Interop
{
    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_library_list_playlists_async(
        nint context, nint library, nint callback, nint data, out ulong request);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_library_save_playlist_async(
        nint context, nint library, long playlistId, nint name, nint ids, nuint count,
        nint callback, nint data, out ulong request);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_library_rename_playlist_async(
        nint context, nint library, long playlistId, nint name, nint callback, nint data, out ulong request);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_library_delete_playlist_async(
        nint context, nint library, long playlistId, nint callback, nint data, out ulong request);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_library_append_playlist_async(
        nint context, nint library, long playlistId, nint ids, nuint count, nint callback, nint data, out ulong request);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_library_save_playlist_from_tracks_async(
        nint context, nint library, long playlistId, nint name, TrackList tracks, nint callback, nint data, out ulong request);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_library_append_tracks_to_playlist_async(
        nint context, nint library, long playlistId, TrackList tracks, nint callback, nint data, out ulong request);
}
