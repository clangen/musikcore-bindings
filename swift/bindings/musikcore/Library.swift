import musikcore_c
import Foundation

/// An independent library. Keep it or a search result alive while using its remote connection.
/// Native events run on the main actor. Awaiting a search leaves the main thread available.
@MainActor
public final class Library {
    /// Identity of this open library. Independently opened libraries have separate IDs.
    public struct ID: Hashable, Sendable {
        private let value = UUID()
    }

    public nonisolated let id: ID
    /// Dispatcher used for library requests and notifications.
    public let context: Context
    var playlistObservers: PlaylistObservers?
    let scopeObservers = ScopeObservers()
    /// The owning connection for an independently opened remote library.
    public internal(set) var remoteSession: RemoteSession?
    private let localStates = Observers<ConnectionState>()
    let storage: Storage
    var handle: OpaquePointer { storage.handle }
    var isRemote: Bool { remoteSession != nil || (try? status().kind) == .remote }

    /* the selection keeps an alias for identity checks without retaining its own context. */
    @MainActor final class Storage {
        let id = ID()
        private var library: OpaquePointer?
        var handle: OpaquePointer { library! }
        init(_ handle: OpaquePointer) { library = handle }
        isolated deinit { mc_library_destroy(&library) }
    }

    init(context: Context, adopting handle: OpaquePointer) {
        storage = Storage(handle)
        id = storage.id
        self.context = context
    }

    init(context: Context) throws {
        self.context = context
        storage = try context.librarySelection.current(in: context)
        id = storage.id
        remoteSession = context.librarySelection.session
    }

    /// Whether the local library can be created and edited.
    public enum Access: Sendable {
        case readOnly, readWrite
    }

    /// Inspect an existing library by default. File access errors can surface on the first search.
    /// A read-only library supports track search, projections and category browsing. Operations
    /// that need a library service, including source listing and artwork, can throw `unsupported`.
    /// Opening for writing can create or migrate the database synchronously. Keep it in place while open.
    public static func open(directory: URL, access: Access = .readOnly) throws -> Library {
        guard directory.isFileURL else {
            throw CoreError(MC_ERROR_INVALID_ARGUMENT, "Expected a local library directory.")
        }
        let path = directory.path
        try validateCString(path)
        let context = try Context()
        let mode = access == .readOnly ? MC_LIBRARY_READ_ONLY : MC_LIBRARY_READ_WRITE
        var handle: OpaquePointer?
        try CoreError.check(mc_library_open_local(path, mode, &handle))
        return Library(context: context, adopting: handle!)
    }

    /// Current session state. A successful reconnect to a different database requires a new library.
    public var connectionState: ConnectionState {
        remoteSession?.state ?? (try? status().state) ?? .disconnected
    }

    /// For independent remote sessions each observer receives the current state and changes.
    /// For host-configured servers use `Context.libraryChanges()` to follow the selected server.
    /// The stream ends when the session is released. Cancelling an observer leaves the session connected.
    public var connectionStates: AsyncStream<ConnectionState> {
        remoteSession?.states ?? localStates.stream(initial: connectionState)
    }

    /// Connect to a musikcube server. Cancelling the task abandons the initial connection.
    /// Once connected, the session retries network failures automatically. Rejected credentials
    /// or an incompatible server version stop retries. Use `connectionStates` to observe changes.
    public static func connect(to server: ServerConfiguration, password: String = "") async throws -> Library
    {
        try Task.checkCancellation()
        let session = try RemoteSession(server: server, password: password)
        try await session.connect()
        return try session.openLibrary()
    }

    /// Whether both native handles address the same library. Independent opens may still
    /// use distinct browsing filters and Swift IDs. Use the originating library for selections.
    public func isSame(as other: Library) -> Bool {
        mc_library_is_same(handle, other.handle)
    }

    func requireLibrary(_ other: ID) throws {
        guard other == id else {
            throw CoreError(MC_ERROR_LIBRARY_MISMATCH, "This selection belongs to another library.")
        }
    }

    isolated deinit {
        localStates.finish()
        scopeObservers.finish()
        playlistObservers?.changes.finish()
    }
}
