import musikcore_c
import Foundation

/// A saved playlist as it appeared when listed. List again to refresh the name or membership.
public struct Playlist: Identifiable, Sendable, Equatable {
    public struct ID: Sendable, Hashable {
        public let libraryID: Library.ID
        fileprivate let value: Int64
    }

    /// Use a source from `Library.sources()` when creating a source-owned playlist.
    public typealias SourceID = LibrarySource.ID

    /// A change made after subscription. Read the playlist again for its current contents.
    public enum Change: Equatable, Sendable {
        case created(ID)
        case renamed(ID)
        case contentsChanged(ID)
        case deleted(ID)
    }

    public enum Kind: Sendable {
        /// A saved sequence. Each occurrence occupies a separate row.
        case manual
        /// A saved query, evaluated when opened. Its rows cannot be edited directly.
        case smart
    }

    public let id: ID
    public let name: String
    public let kind: Kind
    /// Nil for a global playlist, including one containing only tracks from a single source.
    public let sourceID: SourceID?
}

/* the SDK borrows the playlist names only through the callback. */
private struct PlaylistRow: Sendable {
    let id: Int64
    let name: String
    let kind: Playlist.Kind
    let source: Int32?

    init(_ row: mc_playlist_entry) throws {
        id = row.id
        name = copyString(row.name)
        switch row.kind {
        case MC_PLAYLIST_MANUAL: kind = .manual
        case MC_PLAYLIST_SMART: kind = .smart
        default: throw CoreError(MC_ERROR_UNSUPPORTED, "Unknown playlist kind.")
        }
        switch row.ownership {
        case MC_PLAYLIST_GLOBAL: source = nil
        case MC_PLAYLIST_SOURCE: source = row.source_id
        default: throw CoreError(MC_ERROR_UNSUPPORTED, "Unknown playlist ownership.")
        }
    }
}

private func finishWrite(
    _ result: mc_result, _ playlistID: Int64, _ error: OpaquePointer?, _ data: UnsafeMutableRawPointer?
) {
    Completion<Int64>.finish(data) {
        try CoreError.check(result, error)
        return playlistID
    }
}

private func validatePlaylistName(_ name: String) throws {
    try validateCString(name)
    guard !name.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty else {
        throw CoreError(MC_ERROR_INVALID_ARGUMENT, "A playlist name cannot be empty.")
    }
}

/* native callbacks can still run while the library awaits main actor teardown.
keep the subscription and the identity it needs alive together through unregistration. */
@MainActor
final class PlaylistObservers {
    let libraryID: Library.ID
    let changes = Observers<Playlist.Change>()

    init(libraryID: Library.ID) {
        self.libraryID = libraryID
    }
}

extension Library {
    /// Subscribe before calling `playlists()` to avoid missing changes during the initial read.
    /// Each stream buffers all subsequent changes in order. Releasing the library ends every stream.
    /// Libraries without playlist notifications throw `CoreError.Reason.unsupported`.
    public func playlistChanges() throws -> AsyncStream<Playlist.Change> {
        let observers = playlistObservers ?? PlaylistObservers(libraryID: id)
        playlistObservers = observers
        return try observers.changes.listen(bufferingPolicy: .unbounded) { _, listener in
            mc_playlist_register_listener(
                context.handle, handle,
                { data, event in
                    guard let event = event?.pointee else { return }
                    let observers = Unmanaged<PlaylistObservers>.fromOpaque(data!).takeUnretainedValue()
                    let id = Playlist.ID(libraryID: observers.libraryID, value: event.payload.playlist_id)
                    MainActor.assumeIsolated {
                        switch event.type {
                        case MC_PLAYLIST_CREATED: observers.changes.yield(.created(id))
                        case MC_PLAYLIST_RENAMED: observers.changes.yield(.renamed(id))
                        case MC_PLAYLIST_CONTENTS_CHANGED: observers.changes.yield(.contentsChanged(id))
                        case MC_PLAYLIST_DELETED: observers.changes.yield(.deleted(id))
                        default: break
                        }
                    }
                }, Unmanaged.passUnretained(observers).toOpaque(), &listener)
        }
    }

    /// List saved manual and smart playlists in this library.
    public func playlists() async throws -> [Playlist] {
        let rows: [PlaylistRow] = try await context.request { data, request in
            mc_library_list_playlists_async(
                context.handle, handle,
                { result, entries, count, error, data in
                    Completion<[PlaylistRow]>.finish(data) {
                        try CoreError.check(result, error)
                        return try UnsafeBufferPointer(start: entries, count: count).map(PlaylistRow.init)
                    }
                }, data, &request)
        }
        return rows.map { row in
            Playlist(
                id: Playlist.ID(libraryID: id, value: row.id), name: row.name, kind: row.kind,
                sourceID: row.source.map { Playlist.SourceID(libraryID: id, value: $0) })
        }
    }

    /// Open a saved playlist in playback order, preserving repeated tracks.
    public func tracks(in playlist: Playlist.ID) async throws -> TrackList {
        try requireLibrary(playlist.libraryID)
        let storage: ListStorage = try await context.request { data, request in
            mc_library_open_playlist_async(
                context.handle, handle, playlist.value, ListStorage.completion, data, &request)
        }
        return TrackList(library: self, storage: storage)
    }

    /// Create a manual playlist, optionally scoped to a source. Older servers may succeed
    /// without reporting the new ID. In that case, refresh with `playlists()`.
    /// For all playlist writes, once a change is in flight, await its actual result even after
    /// cancellation. If the result is `outcomeUnknown`, inspect the library before retrying.
    @discardableResult
    public func createPlaylist(
        named name: String, tracks: [Track.ID] = [], source: Playlist.SourceID? = nil
    ) async throws -> Playlist.ID? {
        let ids = try trackIDs(tracks)
        let value = try await writePlaylist(named: name, source: source) { options, data, request in
            ids.withUnsafeBufferPointer { rows in
                mc_library_create_playlist_async(
                    context.handle, handle, options, rows.baseAddress, rows.count, finishWrite, data,
                    &request)
            }
        }
        return value > 0 ? Playlist.ID(libraryID: id, value: value) : nil
    }

    /// Save this snapshot as a global manual playlist. Order and duplicate tracks are preserved.
    /// If an older server omits the ID, refresh with `playlists()`.
    @discardableResult
    public func createPlaylist(named name: String, tracks: TrackList) async throws -> Playlist.ID? {
        try requireLibrary(tracks.library.id)
        try validatePlaylistName(name)
        let value = try await writePlaylist { data, request in
            name.withCString { name in
                mc_library_save_playlist_from_tracks_async(
                    context.handle, handle, 0, name, tracks.handle, finishWrite, data, &request)
            }
        }
        return value > 0 ? Playlist.ID(libraryID: id, value: value) : nil
    }

    /// Replace the rows in a manual playlist without renaming it. An empty list clears the playlist.
    public func replaceTracks(in playlist: Playlist.ID, with tracks: [Track.ID]) async throws {
        try requireLibrary(playlist.libraryID)
        let ids = try trackIDs(tracks)
        try await writePlaylist { data, request in
            ids.withUnsafeBufferPointer { rows in
                mc_library_save_playlist_async(
                    context.handle, handle, playlist.value, nil, rows.baseAddress, rows.count,
                    finishWrite, data, &request)
            }
        }
    }

    /// Replace a manual playlist with an ordered snapshot. An empty snapshot clears it.
    public func replaceTracks(in playlist: Playlist.ID, with tracks: TrackList) async throws {
        try requireLibrary(playlist.libraryID)
        try requireLibrary(tracks.library.id)
        try await writePlaylist { data, request in
            mc_library_save_playlist_from_tracks_async(
                context.handle, handle, playlist.value, nil, tracks.handle, finishWrite, data, &request)
        }
    }

    /// Append an ordered snapshot from this library, preserving duplicate tracks.
    public func append(_ tracks: TrackList, to playlist: Playlist.ID) async throws {
        try requireLibrary(playlist.libraryID)
        try requireLibrary(tracks.library.id)
        try await writePlaylist { data, request in
            mc_library_append_tracks_to_playlist_async(
                context.handle, handle, playlist.value, tracks.handle, finishWrite, data, &request)
        }
    }

    /// Rename a saved playlist. Existing snapshots keep their original names.
    public func renamePlaylist(_ playlist: Playlist.ID, to name: String) async throws {
        try requireLibrary(playlist.libraryID)
        try validatePlaylistName(name)
        try await writePlaylist { data, request in
            name.withCString { name in
                mc_library_rename_playlist_async(
                    context.handle, handle, playlist.value, name, finishWrite, data, &request)
            }
        }
    }

    /// Delete a saved playlist without deleting its tracks from the library.
    public func deletePlaylist(_ playlist: Playlist.ID) async throws {
        try requireLibrary(playlist.libraryID)
        try await writePlaylist { data, request in
            mc_library_delete_playlist_async(
                context.handle, handle, playlist.value, finishWrite, data, &request)
        }
    }

    /// Append tracks from this library in order, including duplicates. Requires a manual playlist.
    public func append(_ tracks: [Track.ID], to playlist: Playlist.ID) async throws {
        try requireLibrary(playlist.libraryID)
        guard !tracks.isEmpty else {
            throw CoreError(MC_ERROR_INVALID_ARGUMENT, "Select at least one track to append.")
        }
        let ids = try trackIDs(tracks)
        try await writePlaylist { data, request in
            ids.withUnsafeBufferPointer { rows in
                mc_library_append_playlist_async(
                    context.handle, handle, playlist.value, rows.baseAddress, rows.count,
                    finishWrite, data, &request)
            }
        }
    }

    /// Remove distinct zero-based positions from a manual playlist. Refresh before editing
    /// if another client may have changed the visible order.
    public func removeRows(_ rows: IndexSet, from playlist: Playlist.ID) async throws {
        try requireLibrary(playlist.libraryID)
        guard !rows.isEmpty else {
            throw CoreError(MC_ERROR_INVALID_ARGUMENT, "Select at least one playlist row to remove.")
        }
        try await writePlaylist { data, request in
            Array(rows).withUnsafeBufferPointer { indices in
                mc_library_remove_playlist_rows_async(
                    context.handle, handle, playlist.value, indices.baseAddress, indices.count,
                    finishWrite, data, &request)
            }
        }
    }

    /// Move rows to a gap in the original playlist, keeping their relative order.
    /// A destination of zero moves to the beginning and the original count moves to the end.
    public func moveRows(_ rows: IndexSet, in playlist: Playlist.ID, to destination: Int) async throws {
        try requireLibrary(playlist.libraryID)
        guard !rows.isEmpty, destination >= 0 else {
            throw CoreError(MC_ERROR_INVALID_ARGUMENT, "Choose rows and a nonnegative destination.")
        }
        try await writePlaylist { data, request in
            Array(rows).withUnsafeBufferPointer { indices in
                mc_library_move_playlist_rows_async(
                    context.handle, handle, playlist.value, indices.baseAddress, indices.count,
                    destination, finishWrite, data, &request)
            }
        }
    }

    private func writePlaylist(
        named name: String, source: Playlist.SourceID?,
        _ submit: (
            UnsafePointer<mc_playlist_create_options>, UnsafeMutableRawPointer, inout mc_request_id
        ) -> mc_result
    ) async throws -> Int64 {
        try validatePlaylistName(name)
        if let source { try requireLibrary(source.libraryID) }
        return try await writePlaylist { data, request in
            name.withCString { name in
                var options = mc_swift_playlist_options()
                options.name = name
                if let source {
                    options.ownership = MC_PLAYLIST_SOURCE
                    options.source_id = source.value
                }
                return submit(&options, data, &request)
            }
        }
    }

    @discardableResult
    private func writePlaylist(
        _ submit: (UnsafeMutableRawPointer, inout mc_request_id) -> mc_result
    ) async throws -> Int64 {
        /* disconnecting the session before the server replies would obscure the outcome. */
        defer { withExtendedLifetime(self) {} }
        return try await context.mutation(submit)
    }

    private func trackIDs(_ tracks: [Track.ID]) throws -> [Int64] {
        try tracks.map { track in
            try requireLibrary(track.libraryID)
            return track.value
        }
    }
}

/// A saved smart playlist and the revision required to edit it. Change the name, source or
/// query on a copy, then pass it to `Library.updateSmartPlaylist(_:)`. Reread after saving.
public struct SmartPlaylistDefinition: Identifiable, Equatable, Sendable {
    public let id: Playlist.ID
    public let revision: UInt64
    public var name: String
    /// Nil matches the whole library, independently of the browsing filter.
    public var sourceID: Playlist.SourceID?
    public var query: TrackPredicateQuery
}

extension Library {
    /// Read the saved rules for editing, independent of the browsing filter.
    /// A manual playlist throws `CoreError.Reason.unsupported`.
    public func smartPlaylistDefinition(_ playlist: Playlist.ID) async throws -> SmartPlaylistDefinition {
        try requireLibrary(playlist.libraryID)
        let (row, query, revision): (PlaylistRow, TrackPredicateQuery, UInt64) = try await context.request {
            data, request in
            mc_library_read_smart_playlist_definition_async(
                context.handle, handle, playlist.value,
                { result, entry, query, revision, error, data in
                    Completion<(PlaylistRow, TrackPredicateQuery, UInt64)>.finish(data) {
                        try CoreError.check(result, error)
                        guard let entry, let query, revision > 0, entry.pointee.kind == MC_PLAYLIST_SMART
                        else {
                            throw CoreError(
                                MC_ERROR_INTERNAL, "Missing or invalid smart playlist definition.")
                        }
                        return (
                            try PlaylistRow(entry.pointee), try TrackPredicateQuery(copying: query.pointee),
                            revision
                        )
                    }
                }, data, &request)
        }
        guard row.id == playlist.value else {
            throw CoreError(MC_ERROR_INTERNAL, "Received another playlist's definition.")
        }
        return SmartPlaylistDefinition(
            id: playlist, revision: revision, name: row.name,
            sourceID: row.source.map { Playlist.SourceID(libraryID: id, value: $0) }, query: query)
    }

    /// Save a query that runs each time the playlist opens. A nil source matches the whole library.
    /// Inspect the library before retrying a write that reports `outcomeUnknown`.
    @discardableResult
    public func createSmartPlaylist(
        named name: String, query: TrackPredicateQuery, source: Playlist.SourceID? = nil
    ) async throws -> Playlist.ID {
        let tree = try NativePredicateQuery(query)
        let value = try await writePlaylist(named: name, source: source) { options, data, request in
            tree.withQuery { query in
                mc_library_create_smart_playlist_async(
                    context.handle, handle, options, query, finishWrite, data, &request)
            }
        }
        guard value > 0 else {
            throw CoreError(MC_ERROR_INTERNAL, "Missing new smart playlist ID.")
        }
        return Playlist.ID(libraryID: id, value: value)
    }

    /// Replace the name, source and query together. A newer revision leaves the playlist intact
    /// and throws `CoreError.Reason.staleSnapshot`. Reread before merging or retrying changes.
    public func updateSmartPlaylist(_ definition: SmartPlaylistDefinition) async throws {
        try requireLibrary(definition.id.libraryID)
        let tree = try NativePredicateQuery(definition.query)
        _ = try await writePlaylist(named: definition.name, source: definition.sourceID) {
            options, data, request in
            tree.withQuery { query in
                mc_library_update_smart_playlist_async(
                    context.handle, handle, definition.id.value, definition.revision, options, query,
                    finishWrite, data, &request)
            }
        }
    }
}
