import CMusikcore
import Dispatch
import Foundation

/// A failure reported by musikcore. The message is copied before the native callback returns.
public struct MusikcoreError: Error, Sendable, Equatable, CustomStringConvertible {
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
            throw MusikcoreError(result, message, remoteState: remoteState)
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
        throw MusikcoreError(MC_ERROR_INVALID_ARGUMENT, "A string contains an embedded NUL.")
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

@MainActor
final class Context {
    private let wakeup = Wakeup()
    private var context: OpaquePointer?
    var handle: OpaquePointer { context! }

    init(plugins: URL? = nil) throws {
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
        if let plugins {
            guard plugins.isFileURL else {
                throw MusikcoreError(MC_ERROR_INVALID_ARGUMENT, "Expected a local plugins directory.")
            }
            try validateCString(plugins.path)
            options.services = mc_services(MC_SERVICE_PLAYBACK)
            options.flags = UInt32(MC_CONTEXT_START_LOCAL)
            result = plugins.path.withCString { path in
                options.plugin_directory = path
                return mc_context_create(&options, &context, &details)
            }
        } else {
            result = mc_context_create(&options, &context, &details)
        }
        try MusikcoreError.check(result, details)
    }

    isolated deinit {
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
        let ticket = Ticket()
        defer { ticket.id = 0 }
        let value: Value = try await withTaskCancellationHandler {
            try Task.checkCancellation()
            return try await withCheckedThrowingContinuation { continuation in
                let completion = Unmanaged.passRetained(Completion(continuation))
                let result = submit(completion.toOpaque(), &ticket.id)
                if result != MC_OK {
                    completion.release()
                    continuation.resume(throwing: MusikcoreError(result))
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
        try Task.checkCancellation()
        return value
    }
}
