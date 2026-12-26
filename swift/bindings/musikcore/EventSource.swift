import musikcore_c

/* Swift generic functions cannot supply a capturing C callback. keep the
typed value conversion in a closure owned by the subscription. */
private final class EventHandler {
    let invoke: (UnsafeRawPointer) -> Void

    init<Value: Sendable>(_ receive: @escaping @MainActor (Value) -> Void) {
        invoke = { pointer in
            let value = pointer.assumingMemoryBound(to: Value.self).pointee
            MainActor.assumeIsolated { receive(value) }
        }
    }
}

private func deliverEvent(_ data: UnsafeMutableRawPointer?, _ event: UnsafeRawPointer?) {
    /* retain the handler across a subscriber cancelling its own token. */
    let handler = Unmanaged<EventHandler>.fromOpaque(data!).takeUnretainedValue()
    withExtendedLifetime(handler) { handler.invoke(event!) }
}

/// A synchronous publisher for application-defined events. Use the subsystem's
/// async streams for playback, library and other native notifications.
@MainActor
public final class EventSource<Value: Sendable> {
    /// Keep the token alive to receive events. A token may outlive its source.
    @MainActor public final class Subscription {
        private var handle: OpaquePointer?
        private var handler: EventHandler?

        fileprivate init(source: OpaquePointer, receive: @escaping @MainActor (Value) -> Void) throws {
            let callback = EventHandler(receive)
            handler = callback
            try CoreError.check(
                mc_event_source_subscribe(
                    source, deliverEvent, Unmanaged.passUnretained(callback).toOpaque(), &handle))
        }

        /// Stop future deliveries. Safe to call from the callback or after cancellation.
        public func cancel() {
            mc_subscription_destroy(&handle)
            handler = nil
        }

        isolated deinit { cancel() }
    }

    private var source: OpaquePointer?

    /// Create an independent event source on the main actor.
    public init() throws {
        try CoreError.check(mc_event_source_create(&source))
    }

    isolated deinit { mc_event_source_destroy(&source) }

    /// Subscribe in delivery order. Avoid capturing the token's owner strongly.
    public func subscribe(_ receive: @escaping @MainActor (Value) -> Void) throws -> Subscription {
        try Subscription(source: source!, receive: receive)
    }

    /// Call subscribers on the main actor before returning. Nested publication is allowed.
    public func publish(_ value: Value) throws {
        try withExtendedLifetime(self) {
            try withUnsafePointer(to: value) { pointer in
                try CoreError.check(mc_event_source_publish(source, pointer))
            }
        }
    }
}
