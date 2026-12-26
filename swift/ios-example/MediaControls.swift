import MediaPlayer
import UIKit
import musikcore

@MainActor
final class MediaControls {
    private weak var playback: Playback?
    private var targets: [(MPRemoteCommand, Any)] = []
    private var published: PlaybackSnapshot?
    private var publishedAt = ContinuousClock.now
    private var artwork: MPMediaItemArtwork?
    private var artworkTask: Task<Void, Never>?

    init(playback: Playback) {
        self.playback = playback
    }

    isolated deinit { stop() }

    func stop() {
        playback = nil
        clear()
    }

    private func clear() {
        guard published != nil else { return }
        for (command, target) in targets {
            command.removeTarget(target)
        }
        targets.removeAll()
        artworkTask?.cancel()
        artworkTask = nil
        artwork = nil
        published = nil
        MPNowPlayingInfoCenter.default().nowPlayingInfo = nil
    }

    func update(_ snapshot: PlaybackSnapshot?) {
        guard let playback else { return }
        guard let snapshot, snapshot.transport != .stopped, snapshot.transport != .openFailed else {
            clear()
            return
        }

        if let published {
            /* iOS advances elapsed time from the playback rate. only resync the clock
            after a seek or drift, even if position events arrive much more often. */
            let elapsed = snapshot.transport == .playing ? publishedAt.duration(to: .now) : .zero
            let drift = snapshot.position - published.position - elapsed
            if published.transport == snapshot.transport, published.duration == snapshot.duration,
                published.currentTrack == snapshot.currentTrack, abs(drift / .seconds(1)) < 0.5
            {
                return
            }
        } else {
            registerCommands()
        }

        let cover = snapshot.currentTrack?.artworkID
        if cover != published?.currentTrack?.artworkID {
            artworkTask?.cancel()
            artwork = nil
            if let cover, let library = try? playback.currentTrackReference()?.library {
                artworkTask = Task { [weak self] in
                    guard let data = try? await library.artwork(for: cover), !Task.isCancelled,
                        let image = UIImage(data: data), let self,
                        case .ready(let latest) = self.playback?.state(),
                        latest.transport != .stopped, latest.transport != .openFailed,
                        latest.currentTrack?.artworkID == cover
                    else { return }
                    self.artwork = MPMediaItemArtwork(boundsSize: image.size) { @Sendable _ in image }
                    self.publish(latest)
                }
            }
        }
        publish(snapshot)
    }

    private func publish(_ snapshot: PlaybackSnapshot) {
        let track = snapshot.currentTrack
        var info: [String: Any] = [
            MPMediaItemPropertyTitle: track?.title ?? "musikcube",
            MPMediaItemPropertyArtist: track?.artist ?? "",
            MPMediaItemPropertyAlbumTitle: track?.album ?? "",
            MPNowPlayingInfoPropertyElapsedPlaybackTime: snapshot.position / .seconds(1),
            MPNowPlayingInfoPropertyPlaybackRate: snapshot.transport == .playing ? 1.0 : 0.0,
        ]
        info[MPMediaItemPropertyPlaybackDuration] = snapshot.duration.map { $0 / .seconds(1) }
        info[MPMediaItemPropertyArtwork] = artwork
        MPRemoteCommandCenter.shared().changePlaybackPositionCommand.isEnabled = snapshot.duration != nil
        MPNowPlayingInfoCenter.default().nowPlayingInfo = info
        publishedAt = .now
        published = snapshot
    }

    private func registerCommands() {
        let center = MPRemoteCommandCenter.shared()
        let commands: [(MPRemoteCommand, Playback.Command)] = [
            (center.playCommand, .resume), (center.pauseCommand, .pause),
            (center.togglePlayPauseCommand, .togglePause), (center.stopCommand, .stop),
            (center.previousTrackCommand, .previous), (center.nextTrackCommand, .next),
        ]
        for (command, action) in commands {
            let target = command.addTarget { @Sendable [weak self] _ in
                self?.perform { try $0.control(action) } ?? .noSuchContent
            }
            targets.append((command, target))
        }

        let seek = center.changePlaybackPositionCommand
        let target = seek.addTarget { @Sendable [weak self] event in
            guard let position = (event as? MPChangePlaybackPositionCommandEvent)?.positionTime,
                position >= 0, position < Double(Int64.max)
            else { return .commandFailed }
            return self?.perform { try $0.seek(to: .seconds(position)) } ?? .noSuchContent
        }
        targets.append((seek, target))
    }

    /* MediaPlayer asks for a synchronous result. only access the playback service
    on its owning dispatcher. */
    private nonisolated func perform(_ action: @MainActor @Sendable (Playback) throws -> Void)
        -> MPRemoteCommandHandlerStatus
    {
        @MainActor func execute() -> MPRemoteCommandHandlerStatus {
            guard let playback, published != nil else { return .noSuchContent }
            do {
                try action(playback)
                return .success
            } catch {
                return .commandFailed
            }
        }
        if Thread.isMainThread {
            return MainActor.assumeIsolated { execute() }
        }
        return DispatchQueue.main.sync { execute() }
    }
}
