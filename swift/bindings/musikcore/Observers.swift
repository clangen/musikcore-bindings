import musikcore_c
import Foundation

/* each task needs a fresh stream. cancelling an iterator permanently closes its stream,
so sharing one across views would silence future observers. */
@MainActor
final class Observers<Value: Sendable> {
    private var subscribers: [UUID: AsyncStream<Value>.Continuation] = [:]

    private var listener: OpaquePointer?

    /* keep one registration per owner. each Swift observer gets a separate
    buffer so cancelling one iterator cannot unsubscribe other clients. */
    func listen(
        initial: Value? = nil,
        bufferingPolicy: AsyncStream<Value>.Continuation.BufferingPolicy = .bufferingNewest(1),
        _ register: (UnsafeMutableRawPointer, inout OpaquePointer?) -> mc_result
    ) throws -> AsyncStream<Value> {
        if listener == nil {
            try CoreError.check(register(Unmanaged.passUnretained(self).toOpaque(), &listener))
        }
        return stream(initial: initial, bufferingPolicy: bufferingPolicy)
    }

    func stream(
        initial: Value? = nil,
        bufferingPolicy: AsyncStream<Value>.Continuation.BufferingPolicy = .bufferingNewest(1)
    ) -> AsyncStream<Value> {
        let id = UUID()
        let (stream, continuation) = AsyncStream<Value>.makeStream(bufferingPolicy: bufferingPolicy)
        continuation.onTermination = { [weak self] _ in
            Task { @MainActor in
                self?.subscribers.removeValue(forKey: id)
            }
        }
        subscribers[id] = continuation
        if let initial { continuation.yield(initial) }
        return stream
    }

    func yield(_ value: @autoclosure () -> Value) {
        guard !subscribers.isEmpty else { return }
        let snapshot = value()
        for continuation in subscribers.values {
            continuation.yield(snapshot)
        }
    }

    isolated deinit { finish() }

    func finish() {
        mc_unregister_listener(&listener)
        for continuation in subscribers.values {
            continuation.finish()
        }
        subscribers.removeAll()
    }
}
