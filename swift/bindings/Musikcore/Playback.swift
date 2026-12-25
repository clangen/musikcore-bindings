import CMusikcore
import Foundation

/// State reported by the selected playback service.
public enum PlaybackState: Sendable, Equatable {
    /// The server has not yet published its playback state.
    case connecting
    /// The destination cannot currently accept playback commands.
    case unavailable(MusikcoreError)
    /// Commands are available. Position and duration are expressed in seconds.
    case ready(Transport, position: Double, duration: Double?, volume: Double, muted: Bool)

    /// A stream can be buffering or fail to open after the queue accepts it.
    public enum Transport: Sendable {
        case stopped, prepared, buffering, playing, paused, openFailed
    }
}

private final class Changes {
    let (stream, continuation) = AsyncStream<Void>.makeStream(bufferingPolicy: .bufferingNewest(1))
}

/// A queue managed by musikcore. Keep this object alive while playing.
/// Call methods on the main actor. Audio decoding and output stay in native code.
@MainActor
public final class Playback {
    private var streamingSource: Library?
    private var playback: OpaquePointer?
    private var listener: OpaquePointer?
    private let notifications = Changes()

    /// Play locally using the supplied SDK plugins. Only one managed playback context can exist at a time.
    /// The configured output and gapless or crossfade transport are selected by musikcore.
    /// Its local library and search results also keep the managed context alive.
    public convenience init(plugins: URL) throws {
        try self.init(context: Context(plugins: plugins), server: nil)
    }

    /// Access the native library for the current destination. Its results can be queued directly.
    public let library: Library

    /// Control playback on a connected server. No local audio plugins are needed.
    public convenience init(server: Library) throws {
        guard server.isRemote else {
            throw MusikcoreError(MC_ERROR_INVALID_ARGUMENT, "Expected a remote library.")
        }
        try self.init(context: server.context, server: server)
    }

    private init(context: Context, server: Library?) throws {
        library = try server ?? Library(context: context)
        if let server {
            try MusikcoreError.check(
                mc_context_configure_playback_destination(
                    context.handle, MC_PLAYBACK_DESTINATION_REMOTE, server.handle))
        }
        try MusikcoreError.check(mc_context_get_playback(context.handle, &playback))
        try MusikcoreError.check(
            mc_playback_register_listener(
                playback,
                { data, _ in
                    let signal = Unmanaged<Changes>.fromOpaque(data!).takeUnretainedValue()
                    signal.continuation.yield()
                }, Unmanaged.passUnretained(notifications).toOpaque(), nil, 0, &listener))
        notifications.continuation.yield()
    }

    isolated deinit {
        mc_unregister_listener(&listener)
        notifications.continuation.finish()
        mc_playback_destroy(&playback)
    }

    /// A single-consumer stream. Read state on the initial signal and after each coalesced change.
    /// The stream ends on cancellation or when this playback handle is released.
    /// For a continuously moving progress bar, sample state while playing.
    public var changes: AsyncStream<Void> { notifications.stream }

    /// Read the current state without waiting for a network round trip.
    public func state() throws -> PlaybackState {
        var status = mc_swift_playback_status()
        try MusikcoreError.check(mc_playback_get_status(playback, &status))
        switch status.availability {
        case MC_PLAYBACK_CONNECTING: return .connecting
        case MC_PLAYBACK_READY: break
        default: return .unavailable(MusikcoreError(status.result))
        }
        var value = mc_swift_playback_state()
        try MusikcoreError.check(mc_playback_get_state(playback, &value))
        let transport: PlaybackState.Transport
        if value.stream == MC_PLAYBACK_STREAM_OPEN_FAILED {
            transport = .openFailed
        } else if value.transport_state == MC_PLAYBACK_PLAYING && value.stream == MC_PLAYBACK_STREAM_BUFFERING
        {
            transport = .buffering
        } else {
            switch value.transport_state {
            case MC_PLAYBACK_STOPPED: transport = .stopped
            case MC_PLAYBACK_PREPARED: transport = .prepared
            case MC_PLAYBACK_PAUSED: transport = .paused
            case MC_PLAYBACK_PLAYING: transport = .playing
            default: throw MusikcoreError(MC_ERROR_UNSUPPORTED, "Unknown playback state.")
            }
        }
        return .ready(
            transport, position: value.position, duration: value.duration > 0 ? value.duration : nil,
            volume: value.volume, muted: value.muted)
    }

    /// Replace the play queue with the whole result and start at the zero-based index.
    /// For remote control, success means the command was accepted for sending.
    public func play(_ tracks: TrackList, startingAt index: Int = 0) throws {
        guard tracks.count > index, index >= 0 else {
            throw MusikcoreError(MC_ERROR_INVALID_ARGUMENT, "Index outside this track list.")
        }
        try MusikcoreError.check(mc_playback_play_result(playback, tracks.handle, index))
        /* the queue retains track identities. keep their remote session connected as well. */
        streamingSource = tracks.library.isRemote && tracks.library !== library ? tracks.library : nil
    }

    /// A transport action applied to the queue.
    public enum Command: Sendable {
        case pause, resume, stop, next, previous
    }

    /// Send a command. Observe changes to confirm the resulting state.
    public func control(_ command: Command) throws {
        let native: mc_playback_command =
            switch command {
            case .pause: MC_PLAYBACK_PAUSE
            case .resume: MC_PLAYBACK_RESUME
            case .stop: MC_PLAYBACK_STOP
            case .next: MC_PLAYBACK_NEXT
            case .previous: MC_PLAYBACK_PREVIOUS
            }
        try MusikcoreError.check(mc_playback_control(playback, native))
    }

    /// Seek to a nonnegative position in seconds.
    public func seek(to seconds: Double) throws {
        try MusikcoreError.check(mc_playback_seek(playback, seconds))
    }

    /// Set a volume between zero and one.
    public func setVolume(_ volume: Double) throws {
        try MusikcoreError.check(mc_playback_set_volume(playback, volume))
    }
}
