import CMusikcore
import Foundation

/// An independent library. Keep it or a search result alive while using its remote connection.
/// Native events run on the main actor. Awaiting a search leaves the main thread available.
@MainActor
public final class Library {
    let context: Context
    private var session: OpaquePointer?
    private var library: OpaquePointer?
    var handle: OpaquePointer { library! }
    var isRemote: Bool { session != nil }

    private init() throws {
        context = try Context()
    }

    init(context: Context) throws {
        self.context = context
        try MusikcoreError.check(mc_context_get_library(context.handle, &library))
    }

    /// Inspect an existing directory containing musik.db without migrating or indexing it.
    /// File access errors can surface on the first search. For local playback, use Playback.library.
    public static func open(directory: URL) throws -> Library {
        guard directory.isFileURL else {
            throw MusikcoreError(MC_ERROR_INVALID_ARGUMENT, "Expected a local library directory.")
        }
        let path = directory.path
        try validateCString(path)
        let owner = try Library()
        try MusikcoreError.check(mc_library_open_local(path, MC_LIBRARY_READ_ONLY, &owner.library))
        return owner
    }

    /// Connect to a musikcube server. Supply a host without a scheme. Zero selects the standard port.
    /// Cancelling the task cancels the initial connection. After success, musikcore manages reconnection.
    public static func connect(
        host: String, port: UInt16 = 0, audioPort: UInt16 = 0, password: String = "", tls: Bool = false
    )
        async throws -> Library
    {
        try Task.checkCancellation()
        try validateCString(host)
        try validateCString(password)
        guard !host.isEmpty else { throw MusikcoreError(MC_ERROR_INVALID_ARGUMENT, "Missing host.") }
        let owner = try Library()
        var options = mc_swift_remote_options()
        options.websocket_port = port
        options.http_port = audioPort
        options.websocket_tls = tls
        options.http_tls = tls
        try host.withCString { address in
            try password.withCString { secret in
                options.host = address
                options.password = secret
                try MusikcoreError.check(mc_remote_session_create(&options, &owner.session))
            }
        }
        try await owner.context.request { data, id in
            mc_remote_session_connect_async(
                owner.context.handle, owner.session,
                { result, state, error, data in
                    Completion<Void>.finish(data) {
                        try MusikcoreError.check(result, error, remoteState: state)
                    }
                }, data, &id)
        } as Void
        try MusikcoreError.check(mc_remote_session_open_library(owner.session, &owner.library))
        return owner
    }

    /// Search the library in album order. Empty text selects the entire library.
    /// The result keeps its membership and order even when another search starts.
    public func search(_ text: String = "") async throws -> TrackList {
        try validateCString(text)
        let storage: ListStorage = try await context.request { data, id in
            text.withCString { filter in
                var search = mc_swift_track_search()
                search.filter.track_filter = filter
                return mc_library_open_track_search_async(
                    context.handle, library, &search,
                    { result, list, error, data in
                        Completion<ListStorage>.finish(data) {
                            try MusikcoreError.check(result, error)
                            return ListStorage(list!)
                        }
                    }, data, &id)
            }
        }
        return TrackList(library: self, storage: storage)
    }

    isolated deinit {
        mc_library_destroy(&library)
        mc_remote_session_destroy(&session)
    }
}

@MainActor
final class ListStorage {
    private var list: OpaquePointer?
    var handle: OpaquePointer { list! }
    init(_ handle: OpaquePointer) { list = handle }
    isolated deinit { mc_track_list_destroy(&list) }
}

/// Copied metadata, usable after releasing the result and its library.
public struct Track: Sendable, Equatable {
    /// A library-scoped identifier. It can repeat in a playlist.
    public let id: Int64
    /// Missing metadata is represented by an empty string.
    public let title: String
    public let artist: String
    public let album: String

    fileprivate init(page: OpaquePointer, row: Int) {
        id = mc_track_page_get_id(page, row)
        title = copyString(mc_track_page_get_string(page, row, 0))
        artist = copyString(mc_track_page_get_string(page, row, 1))
        album = copyString(mc_track_page_get_string(page, row, 2))
    }
}

/// A stable selection of tracks. Read metadata in pages, or play the entire result.
@MainActor
public final class TrackList {
    let library: Library
    private let storage: ListStorage
    var handle: OpaquePointer { storage.handle }

    fileprivate init(library: Library, storage: ListStorage) {
        self.library = library
        self.storage = storage
    }

    /// Total number of tracks across all pages.
    public var count: Int { mc_track_list_get_count(handle) }

    /// Read at most 1,000 rows from the zero-based offset. Reading at the end returns an empty page.
    public func read(offset: Int = 0, limit: Int = 100) async throws -> [Track] {
        guard (0...count).contains(offset), (1...Int(MC_TRACK_QUERY_MAX_LIMIT)).contains(limit) else {
            throw MusikcoreError(MC_ERROR_INVALID_ARGUMENT, "Invalid track offset or page size.")
        }
        try Task.checkCancellation()
        if offset == count { return [] }
        /* a native request retains its rows, but releasing the remote session disconnects it. */
        defer { withExtendedLifetime(library) {} }
        return try await library.context.request { data, id in
            var range = mc_swift_track_range(offset, limit)
            return mc_track_list_read_async(
                library.context.handle, handle, &range,
                { result, page, error, data in
                    var owned = page
                    defer { mc_track_page_destroy(&owned) }
                    Completion<[Track]>.finish(data) {
                        try MusikcoreError.check(result, error)
                        return (0..<mc_track_page_get_count(page)).map { Track(page: page!, row: $0) }
                    }
                }, data, &id)
        }
    }
}
