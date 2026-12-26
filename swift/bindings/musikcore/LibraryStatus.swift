import musikcore_c

extension Library {
    /// Location of a library configured by the host.
    public enum Kind: Sendable {
        case local, remote
    }

    /// Features advertised by a library. Check the current connection separately.
    public struct Capabilities: OptionSet, Sendable {
        public let rawValue: UInt32
        public init(rawValue: UInt32) { self.rawValue = rawValue }

        public static let read = Self(rawValue: MC_LIBRARY_CAPABILITY_READ.rawValue)
        public static let write = Self(rawValue: MC_LIBRARY_CAPABILITY_WRITE.rawValue)
        public static let index = Self(rawValue: MC_LIBRARY_CAPABILITY_INDEX.rawValue)
        public static let playlistEvents = Self(rawValue: MC_LIBRARY_CAPABILITY_PLAYLIST_EVENTS.rawValue)
        public static let trackPredicates = Self(rawValue: MC_LIBRARY_CAPABILITY_TRACK_PREDICATES.rawValue)
        public static let smartPlaylists = Self(rawValue: MC_LIBRARY_CAPABILITY_SMART_PLAYLISTS.rawValue)
    }

    /// A copy of the library's availability and capabilities.
    public struct Status: Sendable, Equatable {
        public enum ConnectionError: Sendable {
            case failed, closed, invalidPassword, incompatibleVersion, unknown
        }

        /// Nil for a context without a selected library.
        public let kind: Kind?
        public let state: ConnectionState
        public let error: ConnectionError?
        /// Whether the host has scan paths or a server configuration. True for explicit libraries.
        public let isConfigured: Bool
        public let endpoint: String
        public let serverVersion: String
        public let capabilities: Capabilities
        /// Persistent database UUID, if known. Copies can share a UUID. Use `Library.isSame(as:)`
        /// when comparing open libraries.
        public let uuid: String?

        private init(_ value: mc_library_status) {
            kind =
                switch value.kind {
                case MC_LIBRARY_LOCAL: .local
                case MC_LIBRARY_REMOTE: .remote
                default: nil
                }
            state =
                switch value.state {
                case MC_LIBRARY_CONNECTED: .connected
                case MC_LIBRARY_CONNECTING: .connecting
                case MC_LIBRARY_AUTHENTICATION_FAILED: .authenticationFailed
                default: .disconnected
                }
            error =
                switch value.error {
                case MC_LIBRARY_CONNECTION_OK: nil
                case MC_LIBRARY_CONNECTION_FAILED: .failed
                case MC_LIBRARY_CONNECTION_CLOSED: .closed
                case MC_LIBRARY_CONNECTION_INVALID_PASSWORD: .invalidPassword
                case MC_LIBRARY_CONNECTION_INCOMPATIBLE_VERSION: .incompatibleVersion
                default: .unknown
                }
            isConfigured = value.configured
            endpoint = String(cString: value.endpoint)
            serverVersion = String(cString: value.server_version)
            capabilities = Capabilities(rawValue: value.capabilities)
            let identifier = String(cString: value.uuid)
            uuid = identifier.isEmpty ? nil : identifier
        }

        fileprivate static func read(
            _ body: (mc_library_status_fn, UnsafeMutableRawPointer) -> mc_result
        ) throws -> Status {
            var status: Status?
            try withUnsafeMutablePointer(to: &status) { destination in
                try CoreError.check(
                    body(
                        { data, value in
                            data!.assumingMemoryBound(to: Status?.self).pointee = Status(value!.pointee)
                        }, destination))
            }
            guard let status else { fatalError("Missing library status after successful read.") }
            return status
        }
    }

    /// The initial snapshot and subsequent events for a context's selected library.
    public enum Change: Sendable, Equatable {
        case initial(Status)
        case changed(Status, selectionChanged: Bool)
        case unavailable(CoreError)
    }

    /// Read this handle's own status, independently of the context's current selection.
    public func status() throws -> Status {
        try Status.read { mc_library_read_status(handle, $0, $1) }
    }
}

extension Context {
    /// Open the current selection for queries on this dispatcher. The alias shares browsing filters
    /// and IDs. A context with no selection throws `CoreError.Reason.notFound`.
    public func library() throws -> Library {
        try Library(context: self)
    }

    /// Select a library without invalidating earlier results. A browsing-only context also accepts
    /// nil to clear the selection. Managed contexts require a writable local or connected remote library.
    /// When selecting on a context owned by any remote session, keep the selected connection alive
    /// separately. Other contexts retain the selected session until the next selection.
    public func setLibrary(_ library: Library?) throws {
        try CoreError.check(mc_context_set_library(handle, library?.handle))
        librarySelection.update(library)
    }

    /// Return to a configured library on a managed context.
    public func selectLibrary(_ kind: Library.Kind) throws {
        try CoreError.check(
            mc_context_select_library(handle, kind == .local ? MC_LIBRARY_LOCAL : MC_LIBRARY_REMOTE))
        librarySelection.update(nil)
    }

    /// Retry the configured remote server using the host's current settings.
    public func reconnectRemoteLibrary() throws {
        try CoreError.check(mc_context_reconnect_remote_library(handle))
    }

    /// Read the current selection's status, including configured servers before they connect.
    public func libraryStatus() throws -> Library.Status {
        try Library.Status.read { mc_context_read_library_status(handle, $0, $1) }
    }

    /// Each observer gets an initial snapshot and independent updates on selection and connectivity.
    /// Events are buffered in order until consumed or cancelled. The stream ends with this context.
    /// On a browsing-only dispatcher, use `RemoteSession.states` for connection updates.
    public func libraryChanges() throws -> AsyncStream<Library.Change> {
        try librarySelection.stream(for: self)
    }
}

@MainActor
final class LibrarySelection {
    private var selected: Library.Storage?
    private var retainedSession: RemoteSession?
    private(set) weak var session: RemoteSession?
    var isSessionDispatcher = false
    private weak var context: Context?
    private var listener: OpaquePointer?
    private let observers = Observers<Library.Change>()

    func current(in context: Context) throws -> Library.Storage {
        var handle: OpaquePointer?
        try CoreError.check(mc_context_get_library(context.handle, &handle))
        if let selected, mc_library_is_same(selected.handle, handle) {
            mc_library_destroy(&handle)
            return selected
        }
        let storage = Library.Storage(handle!)
        selected = storage
        return storage
    }

    func update(_ library: Library?) {
        selected = library?.storage
        session = library?.remoteSession
        /* a remote session owns its dispatcher. avoid cycles even when two sessions
        are selected on each other's contexts. */
        retainedSession = isSessionDispatcher ? nil : session
    }

    func stream(for context: Context) throws -> AsyncStream<Library.Change> {
        if listener == nil {
            self.context = context
            try CoreError.check(
                mc_library_register_listener(
                    context.handle,
                    { data, event in
                        guard let event, event.pointee.type == MC_LIBRARY_CHANGED else { return }
                        let selection = Unmanaged<LibrarySelection>.fromOpaque(data!).takeUnretainedValue()
                        let changed = event.pointee.payload.selection_changed
                        MainActor.assumeIsolated { selection.refresh(selectionChanged: changed) }
                    }, Unmanaged.passUnretained(self).toOpaque(), &listener))
        }
        return observers.stream(initial: .initial(try context.libraryStatus()), bufferingPolicy: .unbounded)
    }

    private func refresh(selectionChanged: Bool) {
        guard let context else { return }
        do {
            let status = try context.libraryStatus()
            observers.yield(.changed(status, selectionChanged: selectionChanged))
        } catch let error as CoreError {
            observers.yield(.unavailable(error))
        } catch {
            fatalError("Unexpected library status failure: \(error)")
        }
    }

    func finish() {
        mc_unregister_listener(&listener)
        observers.finish()
        selected = nil
        retainedSession = nil
    }
}
