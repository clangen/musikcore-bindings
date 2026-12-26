import musikcore_c
import Foundation

extension Duration {
    /* Duration.seconds traps on nonfinite or out-of-range input from a decoder. */
    init?(audioSeconds seconds: Double) {
        guard abs(seconds) < Double(Int64.max) else { return nil }
        self = .seconds(seconds)
    }

    var audioSeconds: Double {
        let (seconds, attoseconds) = components
        return Double(seconds) + Double(attoseconds) / 1e18
    }
}

/// An independent copy of one URI player's state.
public struct PlayerSnapshot: Sendable, Equatable {
    public enum State: Sendable {
        case stopped, buffering, playing, paused, finished, failed, unknown
    }

    public let state: State
    /// The current or pending seek position. Nil if the decoder reports an invalid time.
    public let position: Duration?
    /// Nil until a positive duration is known.
    public let duration: Duration?
    /// The player's volume from zero to one.
    public let volume: Double

    fileprivate init(_ value: mc_player_snapshot) {
        state =
            switch value.state {
            case MC_PLAYER_STOPPED: .stopped
            case MC_PLAYER_BUFFERING: .buffering
            case MC_PLAYER_PLAYING: .playing
            case MC_PLAYER_PAUSED: .paused
            case MC_PLAYER_FINISHED: .finished
            case MC_PLAYER_FAILED: .failed
            default: .unknown
            }
        position = Duration(audioSeconds: value.position)
        duration = value.duration > 0 ? Duration(audioSeconds: value.duration) : nil
        volume = value.volume
    }
}

/// Play a file or URI independently of a library or play queue. Each player has its own output
/// and retains its context. Mixing depends on the output driver. Releasing the player stops it.
@MainActor
public final class Player {
    private let context: Context
    private var player: OpaquePointer?
    private let observers = Observers<PlayerSnapshot>()

    /// The context must have plugin services enabled.
    public init(context: Context) throws {
        self.context = context
        try CoreError.check(mc_player_create(context.handle, &player))
    }

    isolated deinit {
        observers.finish()
        let result = mc_player_destroy(&player)
        guard result == MC_OK else { fatalError("musikcore player shutdown failed: \(result.rawValue)") }
    }

    /// Start opening a UTF-8 path or URI. A later decoder or output failure appears as `.failed`.
    public func play(_ uri: String) throws {
        try validateCString(uri)
        try CoreError.check(mc_player_play_uri(player, uri))
    }

    /// Start opening a URL, retaining its percent encoding.
    public func play(_ url: URL) throws {
        try play(url.absoluteString)
    }

    /// Pause playback. The output may report `.inFlight` while it writes or drains audio.
    public func pause() throws {
        try CoreError.check(mc_player_pause(player))
    }

    /// Resume paused playback. The output may report `.inFlight` while busy.
    public func resume() throws {
        try CoreError.check(mc_player_resume(player))
    }

    /// Stop the current URI. You can start another one with `play(_:)`.
    public func stop() throws {
        try CoreError.check(mc_player_stop(player))
    }

    /// Seek to a nonnegative position and resume if paused. Seeking while buffering throws `.busy`.
    public func seek(to position: Duration) throws {
        try CoreError.check(mc_player_seek(player, position.audioSeconds))
    }

    /// Set a finite volume from zero to one for this player alone.
    public func setVolume(_ volume: Double) throws {
        try CoreError.check(mc_player_set_volume(player, volume))
    }

    /// Sample progress between notifications.
    public func snapshot() throws -> PlayerSnapshot {
        var value = mc_swift_player_snapshot()
        try CoreError.check(mc_player_get_snapshot(player, &value))
        return PlayerSnapshot(value)
    }

    /// Each stream starts with a snapshot and buffers the latest change, copied on the main actor.
    /// Cancelling one observer leaves the others active. Releasing the player ends all streams.
    public func snapshots() throws -> AsyncStream<PlayerSnapshot> {
        try observers.listen(initial: snapshot()) { data, listener in
            mc_player_register_listener(
                player,
                { data, event in
                    guard let event, event.pointee.type == MC_PLAYER_STATE_CHANGED else { return }
                    let snapshot = PlayerSnapshot(event.pointee.payload.snapshot)
                    let observers = Unmanaged<Observers<PlayerSnapshot>>.fromOpaque(data!)
                        .takeUnretainedValue()
                    MainActor.assumeIsolated { observers.yield(snapshot) }
                }, data, &listener)
        }
    }
}
