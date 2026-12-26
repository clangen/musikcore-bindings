import SwiftUI
import musikcore

@MainActor
@Observable
final class MusicSession {
    let library: Library
    private(set) var playback: Playback
    private(set) var isRemote: Bool
    private var otherOutput: Playback?
    private var controls: MediaControls?
    private(set) var starting = false
    private(set) var hasQueue = false

    private(set) var snapshot: PlaybackSnapshot?
    private(set) var connection = ConnectionState.connected
    var problem: String?

    init(library: Library, remoteControl: Bool) throws {
        self.library = library
        isRemote = remoteControl
        let playback = try remoteControl ? Playback(server: library) : Playback()
        self.playback = playback
        controls = remoteControl ? nil : MediaControls(playback: playback)
    }

    /* keep each output's queue alive across switches. the server may have other
    listeners, so only the phone pauses when switching away. */
    func selectOutput(_ remote: Bool) {
        guard remote != isRemote else { return }
        perform {
            let next = try otherOutput ?? (remote ? Playback(server: library) : Playback())
            if remote, let snapshot, snapshot.transport == .playing || snapshot.transport == .buffering {
                try playback.control(.pause)
            }
            controls?.stop()
            controls = remote ? nil : MediaControls(playback: next)
            otherOutput = playback
            playback = next
            snapshot = nil
            hasQueue = false
            isRemote = remote
            if var saved = try Login.load() {
                saved.remoteControl = remote
                try saved.save()
            }
        }
    }

    func observeQueue() async {
        let output = playback
        for await _ in output.queueChanges {
            guard !Task.isCancelled, playback === output else { return }
            hasQueue = (try? output.queue().count) ?? 0 > 0
        }
    }

    func playOrPause() async {
        guard !starting, let snapshot else { return }
        let output = playback
        starting = true
        defer { starting = false }
        do {
            switch snapshot.transport {
            case .paused: try output.control(.resume)
            case .playing, .buffering: try output.control(.pause)
            default:
                let queue = try output.queue()
                if queue.count > 0 {
                    let index = queue.retainedIndex ?? 0
                    let entry = try await queue.read(offset: index, limit: 1).first
                    if let entry, playback === output, !Task.isCancelled { try queue.play(entry) }
                } else {
                    let tracks = try await library.search()
                    guard playback === output, !Task.isCancelled, self.snapshot == snapshot,
                        try output.queue().count == 0
                    else { return }
                    if tracks.count == 0 {
                        problem = "The library has no tracks to play."
                    } else {
                        try output.play(tracks)
                    }
                }
            }
        } catch {
            if !Task.isCancelled, playback === output { problem = error.localizedDescription }
        }
    }

    func observePlayback() async {
        let output = playback
        for await state in output.states {
            guard !Task.isCancelled, playback === output else { return }
            switch state {
            case .connecting:
                snapshot = nil
            case .unavailable(let error):
                snapshot = nil
                problem = error.localizedDescription
            case .ready(let value):
                if value.transport == .openFailed && snapshot?.transport != .openFailed {
                    problem = "Could not open the audio stream. Check the server’s audio port and format."
                }
                snapshot = value
            }
            controls?.update(snapshot)
        }
    }

    func observeConnection() async {
        for await state in library.connectionStates {
            guard !Task.isCancelled else { return }
            connection = state
        }
    }

    func perform(_ action: () throws -> Void) {
        do {
            try action()
        } catch {
            problem = error.localizedDescription
        }
    }

    /* after an interruption or headphones disconnecting, let the listener
    choose when it is appropriate to resume. */
    func pauseLocalPlayback() {
        guard controls != nil, let snapshot,
            snapshot.transport == .playing || snapshot.transport == .buffering
        else { return }
        perform { try playback.control(.pause) }
    }

    func disconnect() throws {
        /* leaving remote control must never interrupt playback on the server. */
        controls?.stop()
        defer { snapshot = nil }
        if let phone = isRemote ? otherOutput : playback {
            try phone.control(.stop)
            try phone.clearQueue()
        }
        try library.remoteSession?.disconnect()
    }
}

struct CoverArt: View {
    let library: Library
    let id: ArtworkID?
    let size: CGFloat

    @State private var art: UIImage?

    var body: some View {
        ZStack {
            if let art {
                Image(uiImage: art).resizable().scaledToFill()
            } else if size > 100 {
                LinearGradient(
                    colors: [.indigo, .purple.opacity(0.65), .teal], startPoint: .topLeading,
                    endPoint: .bottomTrailing)
                ZStack {
                    Circle().fill(
                        AngularGradient(colors: [.black, .indigo, .black, .indigo, .black], center: .center))
                    ForEach(0..<9) { groove in
                        Circle().stroke(.white.opacity(0.12), lineWidth: 1)
                            .padding(size * (0.02 + CGFloat(groove) * 0.028))
                    }
                    Circle().fill(.white.opacity(0.88)).frame(width: size * 0.28)
                    Image(systemName: "music.note").font(.system(size: size * 0.13, weight: .semibold))
                        .foregroundStyle(.indigo)
                }
                .padding(size * 0.10)
            } else {
                Rectangle().fill(.tint.opacity(0.12))
                Image(systemName: "music.note")
                    .font(.system(size: size * 0.4, weight: .medium))
                    .foregroundStyle(.tint)
            }
        }
        .frame(width: size, height: size)
        .clipShape(RoundedRectangle(cornerRadius: min(16, size * 0.17)))
        .accessibilityHidden(true)
        .task(id: id) {
            art = nil
            guard let id, let data = try? await library.artwork(for: id), !Task.isCancelled else { return }
            art = UIImage(data: data)
        }
    }
}
