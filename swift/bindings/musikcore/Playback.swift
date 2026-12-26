import musikcore_c
import Foundation

/// Choose the local playback service or a connected server. A nil server uses the context's
/// attached library or configured server.
public enum PlaybackDestination: Sendable {
    case local
    case remote(server: Library? = nil)
}

extension Context {
    /// Switch existing and future playback handles without replacing either queue.
    /// Keep an explicitly supplied server open while using its connection.
    public func configurePlaybackDestination(_ destination: PlaybackDestination) throws {
        switch destination {
        case .local:
            try CoreError.check(
                mc_context_configure_playback_destination(handle, MC_PLAYBACK_DESTINATION_LOCAL, nil))
            playbackServer = nil
        case .remote(let server):
            guard server?.isRemote != false else {
                throw CoreError(MC_ERROR_INVALID_ARGUMENT, "Expected a remote library.")
            }
            try CoreError.check(
                mc_context_configure_playback_destination(
                    handle, MC_PLAYBACK_DESTINATION_REMOTE, server?.handle))
            playbackServer = server
        }
    }
}

/// Current destination and connectivity. A server can accept commands only when ready.
public struct PlaybackStatus: Sendable, Equatable {
    public enum Availability: Sendable {
        case unavailable, connecting, ready
    }

    public let isRemote: Bool
    public let availability: Availability
    /// Native reason for unavailability when reported, including while connecting.
    public let error: CoreError?

    fileprivate init(_ value: mc_playback_status) throws {
        isRemote = value.destination == MC_PLAYBACK_DESTINATION_REMOTE
        switch value.availability {
        case MC_PLAYBACK_CONNECTING: availability = .connecting
        case MC_PLAYBACK_READY: availability = .ready
        case MC_PLAYBACK_UNAVAILABLE: availability = .unavailable
        default: throw CoreError(MC_ERROR_UNSUPPORTED, "Unknown playback availability.")
        }
        error = value.result == MC_OK ? nil : CoreError(value.result)
    }
}

/// State reported by the selected playback service.
public enum PlaybackState: Sendable, Equatable {
    /// The server has not yet published its playback state.
    case connecting
    /// The destination cannot currently accept playback commands.
    case unavailable(CoreError)
    /// Commands are available. Read the snapshot to distinguish buffering from audible playback.
    case ready(PlaybackSnapshot)
}

/// A copy of the transport state, usable after the playback service is released.
public struct PlaybackSnapshot: Sendable, Equatable {
    /// A stream can be buffering or fail to open after the queue accepts it.
    public enum Transport: Sendable {
        case stopped, prepared, buffering, playing, paused, openFailed
    }

    public enum Stream: Sendable {
        case stopped, buffering, buffered, playing, almostDone, finished, destroyed, openFailed
    }

    public enum RepeatMode: Sendable {
        case off, track, queue
    }

    /// Transport with buffering and open failures surfaced for display.
    public let transport: Transport
    /// The transport before accounting for the stream state.
    public let transportState: Transport
    public let stream: Stream
    public let repeatMode: RepeatMode
    public let isShuffled: Bool
    /// True when the current track has non-default gain or peak data.
    public let hasReplayGain: Bool
    public let position: Duration
    /// Nil until the track's duration is known.
    public let duration: Duration?
    /// The output volume, from zero to one.
    public let volume: Double
    public let isMuted: Bool
    /// Loaded metadata for the playing or buffering track, if available.
    public let currentTrack: Track?

    fileprivate init(_ value: mc_playback_state, currentTrack: Track?) throws {
        switch value.transport_state {
        case MC_PLAYBACK_STOPPED: transportState = .stopped
        case MC_PLAYBACK_PREPARED: transportState = .prepared
        case MC_PLAYBACK_PAUSED: transportState = .paused
        case MC_PLAYBACK_PLAYING: transportState = .playing
        default: throw CoreError(MC_ERROR_UNSUPPORTED, "Unknown playback state.")
        }
        switch value.stream {
        case MC_PLAYBACK_STREAM_STOPPED: stream = .stopped
        case MC_PLAYBACK_STREAM_BUFFERING: stream = .buffering
        case MC_PLAYBACK_STREAM_BUFFERED: stream = .buffered
        case MC_PLAYBACK_STREAM_PLAYING: stream = .playing
        case MC_PLAYBACK_STREAM_ALMOST_DONE: stream = .almostDone
        case MC_PLAYBACK_STREAM_FINISHED: stream = .finished
        case MC_PLAYBACK_STREAM_DESTROYED: stream = .destroyed
        case MC_PLAYBACK_STREAM_OPEN_FAILED: stream = .openFailed
        default: throw CoreError(MC_ERROR_UNSUPPORTED, "Unknown playback stream state.")
        }
        if stream == .openFailed {
            transport = .openFailed
        } else if transportState == .playing && stream == .buffering {
            transport = .buffering
        } else {
            transport = transportState
        }

        switch value.repeat {
        case MC_PLAYBACK_REPEAT_OFF: repeatMode = .off
        case MC_PLAYBACK_REPEAT_TRACK: repeatMode = .track
        case MC_PLAYBACK_REPEAT_LIST: repeatMode = .queue
        default: throw CoreError(MC_ERROR_UNSUPPORTED, "Unknown playback repeat mode.")
        }
        isShuffled = value.shuffled
        hasReplayGain = value.has_replay_gain
        guard let position = Duration(audioSeconds: value.position),
            let duration = Duration(audioSeconds: value.duration)
        else {
            throw CoreError(MC_ERROR_INVALID_ARGUMENT, "Invalid playback timing.")
        }
        self.position = position
        self.duration = duration > .zero ? duration : nil
        volume = value.volume
        isMuted = value.muted
        self.currentTrack = currentTrack
    }
}

/// A playback service and its play queue. Keep this object alive while playing.
/// Call methods on the main actor. Audio decoding and output stay in native code.
@MainActor
public final class Playback {
    /// The part of playback to refresh. Changes arrive on the main actor.
    public enum Event: Sendable {
        case initial, track, state, stream, position, volume, mode, destination

        fileprivate init?(_ event: mc_playback_event_type) {
            switch event {
            case MC_PLAYBACK_CHANGED_TRACK: self = .track
            case MC_PLAYBACK_CHANGED_STATE: self = .state
            case MC_PLAYBACK_CHANGED_STREAM: self = .stream
            case MC_PLAYBACK_CHANGED_POSITION: self = .position
            case MC_PLAYBACK_CHANGED_VOLUME: self = .volume
            case MC_PLAYBACK_CHANGED_MODE: self = .mode
            case MC_PLAYBACK_CHANGED_TARGET: self = .destination
            default: return nil
            }
        }
    }

    private var playback: OpaquePointer?
    private let eventObservers = Observers<Event>()
    private var listener: OpaquePointer?
    private var queueListener: OpaquePointer?
    private let observers = Observers<PlaybackState>()
    private let queueObservers = Observers<Void>()
    private let events = Events()

    /* the dispatcher can run a callback while the last reference awaits isolated destruction.
    keep callback storage alive until unregistering, without retaining playback from a listener. */
    @MainActor
    private final class Events {
        weak var owner: Playback?
        private var scheduled = false

        /* the native listener holds a delivery lock and can signal several fields together.
        read the latest state once, after returning to the dispatcher. */
        func playbackChanged() {
            guard !scheduled else { return }
            scheduled = true
            Task { @MainActor [weak self] in
                guard let self, let owner = self.owner else { return }
                self.scheduled = false
                owner.observers.yield(owner.state())
            }
        }
    }

    var handle: OpaquePointer { playback! }

    /* native queue entries retain their library handles but not the remote connection. */
    private var sources: [Library.ID: Library] = [:]
    var libraries: [Library] { [context.playbackServer, library].compactMap { $0 } + sources.values }

    #if os(iOS)
        /// Play locally using the audio output and decoders bundled with the app.
        /// Only one managed playback context can be active at a time.
        public convenience init() throws {
            try self.init(context: Context(services: .playback, startLocal: true), server: nil)
        }
    #else
        /// Play locally using the supplied SDK plugins. Only one managed playback context can exist at a time.
        /// Its local library and search results also keep the managed context alive.
        public convenience init(plugins: URL) throws {
            try self.init(
                context: Context(services: .playback, plugins: plugins, startLocal: true), server: nil)
        }
    #endif

    /// Dispatcher used for this service, including after switching destinations.
    public let context: Context

    /// The library opened with this handle. Switching destinations leaves this library open.
    public let library: Library

    /// Open the selected playback service on an existing context. The context must have an
    /// accessible library or an explicit server selected for playback.
    public convenience init(context: Context) throws {
        try self.init(context: context, server: nil)
    }

    /// Control playback on a connected server. No local audio plugins are needed.
    public convenience init(server: Library) throws {
        try self.init(context: server.context, server: server)
    }

    private init(context: Context, server: Library?) throws {
        self.context = context
        if let server {
            try context.configurePlaybackDestination(.remote(server: server))
        }
        library = try context.playbackServer ?? Library(context: context)
        try CoreError.check(mc_context_get_playback(context.handle, &playback))
        events.owner = self
        let data = Unmanaged.passUnretained(events).toOpaque()
        try CoreError.check(
            mc_playback_register_listener(
                playback,
                { data, event in
                    guard let type = event?.pointee.type, let change = Event(type) else { return }
                    let events = Unmanaged<Events>.fromOpaque(data!).takeUnretainedValue()
                    MainActor.assumeIsolated {
                        events.owner?.eventObservers.yield(change)
                        events.playbackChanged()
                    }
                }, data, nil, 0, &listener))
        try CoreError.check(
            mc_play_queue_register_listener(
                playback,
                { data, event in
                    guard event?.pointee.type == MC_PLAY_QUEUE_CHANGED else { return }
                    let events = Unmanaged<Events>.fromOpaque(data!).takeUnretainedValue()
                    MainActor.assumeIsolated { events.owner?.queueObservers.yield(()) }
                }, data, &queueListener))
    }

    isolated deinit {
        mc_unregister_listener(&queueListener)
        mc_unregister_listener(&listener)
        queueObservers.finish()
        eventObservers.finish()
        observers.finish()
        mc_playback_destroy(&playback)
    }

    /// Each access subscribes independently. The stream starts with the current state, coalesces
    /// changes to the latest snapshot and finishes when you cancel or release this playback service.
    /// For a continuously moving progress bar, sample `state()` while playing.
    public var states: AsyncStream<PlaybackState> { observers.stream(initial: state()) }

    /// Independent change hints, starting with `.initial`. Each stream retains the newest 64
    /// events. Read `state()` for a complete snapshot after falling behind.
    public var changes: AsyncStream<Event> {
        eventObservers.stream(initial: .initial, bufferingPolicy: .bufferingNewest(64))
    }

    /// Read a fresh queue snapshot with `queue()` on the initial signal and after each change.
    /// Each observer can cancel independently. Re-read metadata even if the row count did not change.
    public var queueChanges: AsyncStream<Void> { queueObservers.stream(initial: ()) }

    /// Inspect the active destination and connectivity without a network round trip.
    public func status() throws -> PlaybackStatus {
        var value = mc_swift_playback_status()
        try CoreError.check(mc_playback_get_status(playback, &value))
        return try PlaybackStatus(value)
    }

    /// Read the latest state without waiting for a network round trip.
    public func state() -> PlaybackState {
        do {
            let status = try status()
            switch status.availability {
            case .connecting: return .connecting
            case .ready: break
            case .unavailable: return .unavailable(status.error ?? CoreError(MC_ERROR_NOT_FOUND))
            }
            var value = mc_swift_playback_state()
            try CoreError.check(mc_playback_get_state(playback, &value))
            return .ready(try PlaybackSnapshot(value, currentTrack: currentTrack()))
        } catch let error as CoreError {
            return .unavailable(error)
        } catch is CancellationError {
            return .unavailable(CoreError(MC_ERROR_CANCELLED))
        } catch {
            return .unavailable(CoreError(MC_ERROR_INTERNAL, String(describing: error)))
        }
    }

    /// Resolve the playing or buffering track, retaining its library. Nil when no track or
    /// originating library is available, including a server's display-only track.
    public func currentTrackReference() throws -> TrackReference? {
        var ref: OpaquePointer?
        let result = mc_playback_get_current_track(playback, &ref)
        if result == MC_ERROR_NOT_FOUND { return nil }
        try CoreError.check(result)
        return try adoptReference(ref!, in: libraries)
    }

    /// Copy the active track's loaded metadata without disk or network I/O.
    public func currentTrack() throws -> Track? {
        var page: OpaquePointer?
        let status = mc_playback_get_current_track_metadata(playback, &page)
        if status == MC_ERROR_NOT_FOUND { return nil }
        try CoreError.check(status)
        defer { mc_track_page_destroy(&page) }
        var ref: OpaquePointer?
        defer { mc_track_ref_destroy(&ref) }
        let result = mc_playback_get_current_track(playback, &ref)
        if result != MC_ERROR_NOT_FOUND {
            try CoreError.check(result)
        }
        /* a remote track can change between the two reads. never attach a new
        track's library identity to metadata for the previous track. */
        if let ref, mc_track_ref_get_id(ref) != mc_track_page_get_id(page, 0) { return nil }
        let id = try originatingLibrary(of: ref, in: libraries)?.id
        return Track(page: page!, row: 0, libraryID: id)
    }

    /// Replace the play queue with the whole result and start at the zero-based index.
    /// Use the playback service's library or a connected server. Read-only database results
    /// cannot play locally. For remote control, success means the command was accepted for sending.
    public func play(_ tracks: TrackList, startingAt index: Int = 0) throws {
        guard tracks.count > index, index >= 0 else {
            throw CoreError(MC_ERROR_INVALID_ARGUMENT, "Index outside this track list.")
        }
        try CoreError.check(mc_playback_play_result(playback, tracks.handle, index))
        updateSources(afterPlaying: tracks.library)
    }

    /// Replace the queue with a single track and start playback.
    public func play(_ track: TrackReference) throws {
        try CoreError.check(mc_playback_use_track(playback, track.handle, MC_PLAYBACK_TRACK_PLAY_NOW))
        updateSources(afterPlaying: track.library)
    }

    private func updateSources(afterPlaying source: Library) {
        /* a remote command leaves the local queue and its connections intact. */
        if (try? status().isRemote) == false { sources.removeAll() }
        retainSource(source)
    }

    func retainSource(_ source: Library) {
        if source !== library { sources[source.id] = source }
    }

    /* clearing or replacing the queue can leave the active track playing outside it.
    keep its connection until playback switches to another selection. */
    func releaseQueueSources() {
        guard !sources.isEmpty, (try? status().isRemote) == false, case .ready(let snapshot) = state() else {
            return
        }
        if let active = snapshot.currentTrack?.id?.libraryID {
            sources = sources.filter { $0.key == active }
        } else if snapshot.transport == .stopped || snapshot.transport == .openFailed {
            sources.removeAll()
        }
    }

    /// A transport action applied to the queue.
    public enum Command: Sendable {
        case pause, resume, togglePause, stop, next, previous
        case seekBack, seekForward, seekBackProportional, seekForwardProportional
        case volumeUp, volumeDown, toggleMute, toggleRepeat, toggleShuffle
    }

    /// Remote success means accepted for sending. Observe `states` to confirm the result.
    /// A busy local output can reject pause or resume with `inFlight` without changing playback.
    public func control(_ command: Command) throws {
        let native: mc_playback_command =
            switch command {
            case .togglePause: MC_PLAYBACK_TOGGLE_PAUSE
            case .seekBack: MC_PLAYBACK_SEEK_BACK
            case .seekForward: MC_PLAYBACK_SEEK_FORWARD
            case .seekBackProportional: MC_PLAYBACK_SEEK_BACK_PROPORTIONAL
            case .seekForwardProportional: MC_PLAYBACK_SEEK_FORWARD_PROPORTIONAL
            case .volumeUp: MC_PLAYBACK_VOLUME_UP
            case .volumeDown: MC_PLAYBACK_VOLUME_DOWN
            case .toggleMute: MC_PLAYBACK_TOGGLE_MUTE
            case .toggleRepeat: MC_PLAYBACK_TOGGLE_REPEAT
            case .toggleShuffle: MC_PLAYBACK_TOGGLE_SHUFFLE
            case .pause: MC_PLAYBACK_PAUSE
            case .resume: MC_PLAYBACK_RESUME
            case .stop: MC_PLAYBACK_STOP
            case .next: MC_PLAYBACK_NEXT
            case .previous: MC_PLAYBACK_PREVIOUS
            }
        try CoreError.check(mc_playback_control(playback, native))
    }

    /// Seek to a nonnegative position, for example `try playback.seek(to: .seconds(30))`.
    public func seek(to position: Duration) throws {
        try CoreError.check(mc_playback_seek(playback, position.audioSeconds))
    }

    /// Set a finite volume between zero and one.
    public func setVolume(_ volume: Double) throws {
        try CoreError.check(mc_playback_set_volume(playback, volume))
    }
}
