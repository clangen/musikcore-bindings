import musikcore_c
import Dispatch
import Foundation

/// A failure reported by musikcore. The message is copied before the native callback returns.
public struct CoreError: LocalizedError, Sendable, Equatable, CustomStringConvertible {
    /// Distinguishes failures that a client can handle differently, including a rejected login.
    public enum Reason: Sendable {
        case invalidArgument, notFound, unsupported, busy, io, plugin, internalError
        case bufferTooSmall, queueFull, staleSnapshot, inFlight, outcomeUnknown
        case wrongThread, requestTooLarge, libraryMismatch
        case authenticationFailed, incompatibleVersion, unknown
    }

    /// The category to use for error handling. Task cancellation throws CancellationError separately.
    public let reason: Reason
    /// The underlying mc_result value, including codes added by newer SDKs.
    public let code: Int32
    /// A diagnostic when one was supplied by the SDK.
    public let message: String

    /// The native diagnostic, or the error category and code if no message was provided.
    public var errorDescription: String? { message.isEmpty ? description : message }

    public var description: String {
        message.isEmpty ? "musikcore \(reason) (\(code))" : "musikcore \(reason) (\(code)): \(message)"
    }

    init(_ result: mc_result, _ message: String = "", remoteState: mc_remote_state? = nil) {
        if remoteState == MC_REMOTE_AUTHENTICATION_FAILED {
            reason = .authenticationFailed
        } else if remoteState == MC_REMOTE_INCOMPATIBLE_VERSION {
            reason = .incompatibleVersion
        } else {
            reason =
                switch result {
                case MC_ERROR_INVALID_ARGUMENT: .invalidArgument
                case MC_ERROR_NOT_FOUND: .notFound
                case MC_ERROR_UNSUPPORTED: .unsupported
                case MC_ERROR_BUSY: .busy
                case MC_ERROR_IO: .io
                case MC_ERROR_PLUGIN: .plugin
                case MC_ERROR_INTERNAL: .internalError
                case MC_ERROR_BUFFER_TOO_SMALL: .bufferTooSmall
                case MC_ERROR_QUEUE_FULL: .queueFull
                case MC_ERROR_STALE_SNAPSHOT: .staleSnapshot
                case MC_ERROR_IN_FLIGHT: .inFlight
                case MC_ERROR_OUTCOME_UNKNOWN: .outcomeUnknown
                case MC_ERROR_WRONG_THREAD: .wrongThread
                case MC_ERROR_REQUEST_TOO_LARGE: .requestTooLarge
                case MC_ERROR_LIBRARY_MISMATCH: .libraryMismatch
                default: .unknown
                }
        }
        code = result.rawValue
        self.message = message
    }

    static func check(
        _ result: mc_result, _ error: OpaquePointer? = nil, remoteState: mc_remote_state? = nil
    ) throws {
        if result == MC_ERROR_CANCELLED {
            throw CancellationError()
        }
        guard result == MC_OK else {
            let message = error.map { copyString(mc_error_get_message($0)) } ?? ""
            throw CoreError(result, message, remoteState: remoteState)
        }
    }
}

func copyString(_ view: mc_string_view) -> String {
    guard let data = view.data else { return "" }
    let bytes = UnsafeRawBufferPointer(start: data, count: view.length)
    return String(decoding: bytes, as: UTF8.self)
}

func validateCString(_ value: String) throws {
    if value.utf8.contains(0) {
        throw CoreError(MC_ERROR_INVALID_ARGUMENT, "A string contains an embedded NUL.")
    }
}

private final class Wakeup {
    let source = DispatchSource.makeUserDataAddSource(queue: .main)
}

/* the native callback owns one retain until delivery, including on cancellation. */
final class Completion<Value: Sendable> {
    let continuation: CheckedContinuation<Value, any Error>

    init(_ continuation: CheckedContinuation<Value, any Error>) {
        self.continuation = continuation
    }

    static func finish(
        _ data: UnsafeMutableRawPointer?, _ value: () throws -> Value
    ) {
        let completion = Unmanaged<Completion>.fromOpaque(data!).takeRetainedValue()
        do {
            completion.continuation.resume(returning: try value())
        } catch {
            completion.continuation.resume(throwing: error)
        }
    }
}

/// The dispatcher for a group of musikcore operations. Each managed service reserves
/// the shared engine until the context and all of its consumers have been released.
@MainActor
public final class Context {
    let librarySelection = LibrarySelection()
    let equalizerObservers = Observers<Void>()
    weak var playbackServer: Library?

    private let wakeup: Wakeup
    private var context: OpaquePointer?
    var handle: OpaquePointer { context! }

    /// Local services to start. The SDK adds prerequisites automatically.
    public struct Services: OptionSet, Sendable {
        public let rawValue: UInt32

        public init(rawValue: UInt32) { self.rawValue = rawValue }

        public static let library = Self(rawValue: UInt32(MC_SERVICE_LIBRARY))
        public static let plugins = Self(rawValue: UInt32(MC_SERVICE_PLUGINS))
        public static let indexer = Self(rawValue: UInt32(MC_SERVICE_INDEXER))
        public static let playback = Self(rawValue: UInt32(MC_SERVICE_PLAYBACK))
        public static let all: Self = [.library, .plugins, .indexer, .playback]
    }

    /// Optional query limits. Leave any limit unspecified to use the SDK default.
    public struct QueryLimits: Sendable {
        public var defaultPageSize: Int32?
        public var maximumPageSize: Int32?
        public var maximumFields: Int32?

        public init(defaultPageSize: Int32? = nil, maximumPageSize: Int32? = nil, maximumFields: Int32? = nil)
        {
            self.defaultPageSize = defaultPageSize
            self.maximumPageSize = maximumPageSize
            self.maximumFields = maximumFields
        }
    }

    /// Services actually available, including prerequisites.
    public private(set) var enabledServices: Services = []

    /// The ABI implemented by the linked native library.
    public static var abiVersion: UInt32 { mc_abi_version() }

    let indexObservers = Observers<IndexEvent>()
    private let diagnostics = Observers<LogEntry>()

    /// Start selected local services. Only one context can own managed services at a time.
    /// Plugin discovery fixes the plugin directory for the process. Set `startLocal` to
    /// ignore a saved remote library selection at startup. Logging needs a managed service.
    public init(
        services: Services = [], plugins: URL? = nil, startLocal: Bool = false,
        logging: Bool = false, limits: QueryLimits = .init()
    ) throws {
        guard
            [limits.defaultPageSize, limits.maximumPageSize, limits.maximumFields]
                .compactMap({ $0 }).allSatisfy({ $0 > 0 })
        else {
            throw CoreError(MC_ERROR_INVALID_ARGUMENT, "Query limits must be positive.")
        }
        wakeup = Wakeup()
        wakeup.source.setEventHandler { [weak self] in
            guard let self else { return }
            let status = mc_context_dispatch(self.handle)
            guard status == MC_OK else { fatalError("musikcore dispatch failed: \(status.rawValue)") }
        }
        wakeup.source.activate()

        var options = mc_swift_context_options()
        options.wakeup_user_data = Unmanaged.passUnretained(wakeup).toOpaque()
        options.wakeup = { data in
            Unmanaged<Wakeup>.fromOpaque(data!).takeUnretainedValue().source.add(data: 1)
        }
        var details: OpaquePointer?
        defer { mc_error_destroy(&details) }
        let result: mc_result
        options.services = services.rawValue
        options.track_query_default_limit = limits.defaultPageSize ?? 0
        options.track_query_max_limit = limits.maximumPageSize ?? 0
        options.track_query_max_fields = limits.maximumFields ?? 0
        if startLocal { options.flags |= UInt32(MC_CONTEXT_START_LOCAL) }
        if logging {
            options.flags |= UInt32(MC_CONTEXT_ENABLE_LOGGING)
            options.log_user_data = Unmanaged.passUnretained(diagnostics).toOpaque()
            options.log = { data, level, tag, text in
                let log = Unmanaged<Observers<LogEntry>>.fromOpaque(data!).takeUnretainedValue()
                MainActor.assumeIsolated {
                    log.yield(LogEntry(level: .init(level), tag: copyString(tag), message: copyString(text)))
                }
            }
        }
        if let plugins {
            guard plugins.isFileURL else {
                throw CoreError(MC_ERROR_INVALID_ARGUMENT, "Expected a local plugins directory.")
            }
            try validateCString(plugins.path)
            result = plugins.path.withCString { path in
                options.plugin_directory = path
                return mc_context_create(&options, &context, &details)
            }
        } else {
            result = mc_context_create(&options, &context, &details)
        }
        try CoreError.check(result, details)
        /* a listener can be registered before the first wakeup. bind now
        without delivering callbacks from a partially initialized context. */
        try CoreError.check(mc_context_bind_dispatcher(handle))
        var enabled: mc_services = 0
        try CoreError.check(mc_context_get_services(handle, &enabled))
        enabledServices = Services(rawValue: enabled)
    }

    /// Diagnostics emitted after subscription when logging was enabled at startup.
    /// Each observer keeps at most 256 unread entries and drops the oldest on overflow.
    public var logEntries: AsyncStream<LogEntry> {
        diagnostics.stream(bufferingPolicy: .bufferingNewest(256))
    }

    isolated deinit {
        indexObservers.finish()
        diagnostics.finish()
        librarySelection.finish()
        equalizerObservers.finish()
        /* destruction waits for any worker using the unretained wakeup pointer. */
        let result = mc_context_destroy(&context)
        guard result == MC_OK else { fatalError("musikcore shutdown failed: \(result.rawValue)") }
        wakeup.source.cancel()
    }

    @MainActor private final class Ticket {
        var id: mc_request_id = 0
    }

    func request<Value: Sendable>(_ submit: (UnsafeMutableRawPointer, inout mc_request_id) -> mc_result)
        async throws
        -> Value
    {
        let value: Value = try await perform(submit)
        try Task.checkCancellation()
        return value
    }

    /* a submitted write may have committed even if the task was cancelled. only the
    terminal callback can tell the caller whether it is safe to retry. */
    func mutation<Value: Sendable>(_ submit: (UnsafeMutableRawPointer, inout mc_request_id) -> mc_result)
        async throws -> Value
    {
        try await perform(submit)
    }

    private func perform<Value: Sendable>(
        _ submit: (UnsafeMutableRawPointer, inout mc_request_id) -> mc_result
    ) async throws -> Value {
        let ticket = Ticket()
        defer { ticket.id = 0 }
        return try await withTaskCancellationHandler {
            try Task.checkCancellation()
            return try await withCheckedThrowingContinuation { continuation in
                let completion = Unmanaged.passRetained(Completion(continuation))
                let result = submit(completion.toOpaque(), &ticket.id)
                if result != MC_OK {
                    completion.release()
                    continuation.resume(throwing: CoreError(result))
                }
            }
        } onCancel: {
            Task { @MainActor in
                if ticket.id != 0 {
                    /* only the native terminal callback can release the completion. */
                    _ = mc_request_cancel(self.handle, ticket.id)
                }
            }
        }
    }
}
