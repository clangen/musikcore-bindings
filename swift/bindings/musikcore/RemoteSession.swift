import musikcore_c
import Foundation

/// One server connection shared by independently filtered libraries. Use
/// `Library.connect(to:password:)` when a single library is enough.
@MainActor
public final class RemoteSession {
    public let context: Context
    private var session: OpaquePointer?
    private var listener: OpaquePointer?
    private let connection = Connection()

    /* the native callback may run while isolated destruction is queued. its
    storage must remain alive without retaining the session itself. */
    @MainActor private final class Connection {
        let observers = Observers<ConnectionState>()
        var state: ConnectionState = .disconnected {
            didSet {
                if oldValue != state { observers.yield(state) }
            }
        }
    }

    /// Prepare a disconnected session. The native connection copies the password.
    public init(server: ServerConfiguration, password: String = "") throws {
        try validateCString(password)
        context = try Context()
        context.librarySelection.isSessionDispatcher = true
        var options = mc_swift_remote_options()
        options.websocket_port = server.webSocketPort ?? 0
        options.http_port = server.audioPort ?? 0
        options.websocket_tls = server.security == .tls
        options.http_tls = server.audioSecurity == .tls
        options.http_tls_allow_untrusted_certificate = server.allowUntrustedAudioCertificate ? 1 : 0
        options.max_pending_queries = server.maximumPendingQueries ?? 0
        switch server.streaming {
        case .original: break
        case .whenUnrecognized(let encoding, let rate), .transcode(let encoding, let rate):
            if case .whenUnrecognized = server.streaming {
                options.transcode_mode = MC_REMOTE_TRANSCODE_UNRECOGNIZED
            } else {
                options.transcode_mode = MC_REMOTE_TRANSCODE_ALWAYS
            }
            options.transcoder_format = encoding.native
            options.transcoder_bitrate_kbps = UInt32(rate)
        }
        try server.host.withCString { address in
            try password.withCString { secret in
                options.host = address
                options.password = secret
                try CoreError.check(mc_remote_session_create(&options, &session))
            }
        }
        try CoreError.check(
            mc_remote_session_register_listener(
                context.handle, session,
                { data, event in
                    guard let event, event.pointee.type == MC_REMOTE_SESSION_STATE_CHANGED else { return }
                    let state = ConnectionState(event.pointee.payload.state)
                    let connection = Unmanaged<Connection>.fromOpaque(data!).takeUnretainedValue()
                    MainActor.assumeIsolated { connection.state = state }
                }, Unmanaged.passUnretained(connection).toOpaque(), &listener))
    }

    isolated deinit {
        mc_unregister_listener(&listener)
        connection.observers.finish()
        mc_remote_session_destroy(&session)
    }

    /// Latest connection state, including automatic retries.
    public var state: ConnectionState { ConnectionState(mc_remote_session_state(session)) }

    /// Each subscriber receives the current state and subsequent changes independently.
    /// The stream coalesces updates and ends when the session is released.
    public var states: AsyncStream<ConnectionState> { connection.observers.stream(initial: state) }

    /// Connect or resume after disconnecting. Only one attempt can be active.
    /// Cancelling the wait leaves the session available for other clients. Call
    /// `disconnect()` to stop network retries for all libraries on this session.
    public func connect() async throws {
        try await context.request { data, id in
            mc_remote_session_connect_async(
                context.handle, session,
                { result, state, error, data in
                    Completion<Void>.finish(data) {
                        try CoreError.check(result, error, remoteState: state)
                    }
                }, data, &id)
        } as Void
    }

    /// Stop retrying. Reconnecting to the same database restores existing library handles.
    public func disconnect() throws {
        try CoreError.check(mc_remote_session_disconnect(session))
    }

    /// Open another library with independent filters. It retains this session.
    /// If the server changes databases, open a new library after reconnecting.
    public func openLibrary() throws -> Library {
        var handle: OpaquePointer?
        try CoreError.check(mc_remote_session_open_library(session, &handle))
        let library = Library(context: context, adopting: handle!)
        library.remoteSession = self
        return library
    }
}
