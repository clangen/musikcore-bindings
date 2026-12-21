using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using static Musikcore.Interop;

namespace Musikcore;

public sealed unsafe partial class Context
{
    /// <summary>
    /// Discovers fields, comparisons, units and sort orders. Null uses the browsing scope.
    /// For a playlist editor, pass the proposed owner including PlaylistOwner.Global.
    /// </summary>
    public Task<TrackPredicateQuerySchema> GetTrackPredicateQuerySchemaAsync(PlaylistOwner? owner = null,
        Library? library = null, CancellationToken cancellationToken = default)
    {
        var context = DangerousGetHandle();
        using var selected = library is null ? OpenSelectedLibrary() : null;
        using var borrowed = new LibraryBorrow(library ?? selected);
        return Submit<TrackPredicateQuerySchema>(cancellationToken, (nint callback, nint data, out ulong id) =>
        {
            var scope = new NativeOwner(owner.GetValueOrDefault());
            return mc_library_get_track_predicate_query_schema_async(context, borrowed.Handle,
                owner.HasValue ? &scope : null, callback, data, out id);
        }, ReadSchema);
    }

    private static TrackPredicateQuerySchema ReadSchema(ref nint payload)
    {
        if (payload == 0) throw new InvalidDataException("Missing predicate schema.");
        var schema = *(NativeSchema*)payload;
        var fields = new PredicateField[checked((int)schema.FieldCount)];
        for (int i = 0; i < fields.Length; ++i)
        {
            var field = schema.Fields[i];
            fields[i] = new(Marshal.PtrToStringUTF8(field.Key) ?? throw new InvalidDataException("Missing field."), field.Type);
        }
        var tests = new PredicateTest[checked((int)schema.TestCount)];
        for (int i = 0; i < tests.Length; ++i)
        {
            var test = schema.Tests[i];
            tests[i] = new(test.Type, test.Comparison, test.Operand, test.Minimum, test.Maximum);
        }
        var orders = new ReadOnlySpan<TrackSort>(schema.Orders, checked((int)schema.OrderCount)).ToArray();
        return new(fields, schema.CustomTagType, tests, orders);
    }

    /// <summary>
    /// Evaluates a draft without saving it. Use the same owner as schema discovery.
    /// Dispose the returned snapshot after reading its limited count or tracks.
    /// </summary>
    public Task<TrackList> OpenTrackPredicateQueryAsync(TrackPredicateQuery query, PlaylistOwner? owner = null,
        Library? library = null, CancellationToken cancellationToken = default)
    {
        var context = DangerousGetHandle();
        using var selected = library is null ? OpenSelectedLibrary() : null;
        using var borrowed = new LibraryBorrow(library ?? selected);
        using var tree = new PredicateTree();
        var nodes = tree.Flatten(query);
        return Submit<TrackList>(cancellationToken, (nint callback, nint data, out ulong id) =>
        {
            var scope = new NativeOwner(owner.GetValueOrDefault());
            fixed (NativeNode* buffer = nodes)
            {
                var native = PredicateTree.Query(query, buffer, nodes.Length);
                return mc_library_open_track_predicate_query_async(context, borrowed.Handle,
                    owner.HasValue ? &scope : null, native, callback, data, out id);
            }
        }, TrackList.DangerousAdopt, mc_track_list_destroy);
    }

    /// <summary>Reads the editable rules, ownership and current revision. Manual playlists return Unsupported.</summary>
    public Task<SmartPlaylistDefinition> ReadSmartPlaylistDefinitionAsync(long playlistId,
        Library? library = null, CancellationToken cancellationToken = default)
    {
        ArgumentOutOfRangeException.ThrowIfNegativeOrZero(playlistId);
        var context = DangerousGetHandle();
        using var selected = library is null ? OpenSelectedLibrary() : null;
        using var borrowed = new LibraryBorrow(library ?? selected);
        delegate* unmanaged[Cdecl]<Status, NativePlaylistEntry*, NativePredicateQuery*, ulong, nint, nint, void> callback = &CompleteDefinition;
        return Submit<SmartPlaylistDefinition>(cancellationToken, (nint complete, nint data, out ulong id) =>
            mc_library_read_smart_playlist_definition_async(context, borrowed.Handle, playlistId, complete, data, out id),
            ReadDefinition, callbackAddress: (nint)callback);
    }

    private struct DefinitionPayload
    {
        internal NativePlaylistEntry* Entry;
        internal NativePredicateQuery* Query;
        internal ulong Revision;
    }

    [UnmanagedCallersOnly(CallConvs = [typeof(CallConvCdecl)])]
    private static void CompleteDefinition(Status status, NativePlaylistEntry* entry, NativePredicateQuery* query,
        ulong revision, nint error, nint data)
    {
        // FinishRequest copies all borrowed data before this callback returns.
        var payload = new DefinitionPayload { Entry = entry, Query = query, Revision = revision };
        FinishRequest(status, (nint)(&payload), error, data);
    }

    private static SmartPlaylistDefinition ReadDefinition(ref nint payload)
    {
        var value = *(DefinitionPayload*)payload;
        if (value.Entry == null || value.Query == null || value.Revision == 0 || value.Entry->Kind != PlaylistKind.Smart)
            throw new InvalidDataException("Invalid smart playlist definition.");
        var entry = *value.Entry;
        var owner = entry.Ownership switch
        {
            PlaylistOwnership.Global => PlaylistOwner.Global,
            PlaylistOwnership.Source => new PlaylistOwner(entry.SourceId),
            _ => throw new InvalidDataException("Invalid playlist ownership.")
        };
        return new(entry.Id, value.Revision,
            new SmartPlaylist(entry.Name.Decode() ?? "", PredicateTree.Read(*value.Query), owner));
    }

    /// <summary>Creates a smart playlist and returns its ID. Check the library before retrying an unknown outcome.</summary>
    public Task<long> CreateSmartPlaylistAsync(SmartPlaylist playlist, Library? library = null,
        CancellationToken cancellationToken = default) =>
        WriteSmartPlaylist(playlist, 0, 0, library, cancellationToken);

    /// <summary>Updates name, ownership and query together. On StaleSnapshot reread before merging or retrying.</summary>
    public Task<long> UpdateSmartPlaylistAsync(SmartPlaylistDefinition definition, Library? library = null,
        CancellationToken cancellationToken = default)
    {
        ArgumentNullException.ThrowIfNull(definition);
        ArgumentOutOfRangeException.ThrowIfNegativeOrZero(definition.Id);
        ArgumentOutOfRangeException.ThrowIfZero(definition.Revision);
        return WriteSmartPlaylist(definition.Playlist, definition.Id, definition.Revision, library, cancellationToken);
    }

    private Task<long> WriteSmartPlaylist(SmartPlaylist playlist, long playlistId, ulong revision,
        Library? library, CancellationToken token)
    {
        ArgumentNullException.ThrowIfNull(playlist);
        ArgumentException.ThrowIfNullOrWhiteSpace(playlist.Name);
        using var tree = new PredicateTree();
        var options = new NativePlaylistOptions { Name = tree.Store(playlist.Name), Owner = new(playlist.Owner) };
        var nodes = tree.Flatten(playlist.Query);
        return SubmitPlaylistWrite(token, library, (nint context, nint handle, nint callback, nint data, out ulong id) =>
        {
            fixed (NativeNode* buffer = nodes)
            {
                var query = PredicateTree.Query(playlist.Query, buffer, nodes.Length);
                return playlistId == 0
                    ? mc_library_create_smart_playlist_async(context, handle, options, query, callback, data, out id)
                    : mc_library_update_smart_playlist_async(context, handle, playlistId, revision, options, query, callback, data, out id);
            }
        });
    }

    /// <summary>Creates an editable global playlist from the exact supplied snapshot, preserving duplicates.</summary>
    public Task<long> CreatePlaylistFromTracksAsync(string name, TrackList tracks,
        Library? library = null, CancellationToken cancellationToken = default)
    {
        ArgumentException.ThrowIfNullOrWhiteSpace(name);
        ArgumentNullException.ThrowIfNull(tracks);
        var title = AllocateUtf8(name);
        try
        {
            return SubmitPlaylistWrite(cancellationToken, library,
                (nint context, nint handle, nint callback, nint data, out ulong id) =>
                    mc_library_save_playlist_from_tracks_async(context, handle, 0, title.Data, tracks, callback, data, out id));
        }
        finally
        {
            Marshal.FreeCoTaskMem(title.Data);
        }
    }
}
