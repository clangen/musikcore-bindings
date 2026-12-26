import SwiftUI
import musikcore

extension View {
    @ViewBuilder
    fileprivate func playerGlass(radius: CGFloat) -> some View {
        let shape = RoundedRectangle(cornerRadius: radius, style: .continuous)
        if #available(iOS 26, *) {
            glassEffect(.regular, in: shape)
        } else {
            background(.regularMaterial, in: shape)
        }
    }
}

struct HomeView: View {
    let session: MusicSession
    let host: String
    let openQueue: () -> Void
    @Environment(\.verticalSizeClass) private var height

    var body: some View {
        GeometryReader { bounds in
            let available = bounds.size.height
            let compact = height == .compact
            let layout = compact ? AnyLayout(HStackLayout(spacing: 20)) : AnyLayout(VStackLayout(spacing: 22))
            let side =
                compact
                ? min(bounds.size.width * 0.35, available - 24)
                : min(bounds.size.width - 48, available - 222)
            ScrollView {
                layout {
                    Button(action: openQueue) {
                        CoverArt(library: session.library, id: activeTrack?.artworkID, size: max(130, side))
                            .shadow(color: .black.opacity(0.14), radius: 16, y: 9)
                    }
                    .buttonStyle(.plain)
                    .accessibilityLabel("Show queue")
                    .accessibilityIdentifier("artwork")

                    VStack(spacing: 24) {
                        VStack(spacing: 6) {
                            if session.isRemote || activeTrack == nil {
                                Label(host, systemImage: "server.rack").font(.caption)
                                    .foregroundStyle(.secondary).lineLimit(1)
                            }
                            TrackCaption(snapshot: session.snapshot, compact: false)
                        }
                        HStack(spacing: 0) {
                            ForEach(LibrarySection.allCases, id: \.self) { section in
                                NavigationLink(value: LibraryPage.browse(section)) {
                                    VStack(spacing: 7) {
                                        Image(systemName: section.icon).font(.title3).frame(height: 24)
                                            .foregroundStyle(.tint)
                                        Text(section.rawValue).font(.footnote.weight(.medium)).lineLimit(1)
                                            .minimumScaleFactor(0.8)
                                    }
                                    .frame(maxWidth: .infinity)
                                    .padding(.vertical, 12)
                                    .contentShape(Rectangle())
                                }
                                .buttonStyle(.plain)
                            }
                        }
                        .playerGlass(radius: 24)
                    }
                    .frame(maxWidth: 460)
                }
                .padding(.horizontal, 16)
                .padding(.vertical, 12)
                .frame(maxWidth: .infinity, minHeight: available)
            }
            .scrollBounceBehavior(.basedOnSize)
        }
        .background {
            LinearGradient(
                colors: [.indigo.opacity(0.16), .clear, .teal.opacity(0.09)],
                startPoint: .topLeading, endPoint: .bottomTrailing
            ).ignoresSafeArea()
        }
        .navigationTitle("musikcore")
        .navigationBarTitleDisplayMode(.inline)
    }

    private var activeTrack: Track? {
        session.snapshot?.transport == .stopped ? nil : session.snapshot?.currentTrack
    }
}

private struct TrackCaption: View {
    let snapshot: PlaybackSnapshot?
    let compact: Bool

    var body: some View {
        let track = snapshot?.transport == .stopped ? nil : snapshot?.currentTrack
        VStack(spacing: 2) {
            Text(title).font(compact ? .subheadline.bold() : .title2.bold())
            if let track {
                let byline = [track.artist, track.album].filter { !$0.isEmpty }.joined(separator: " · ")
                if !byline.isEmpty {
                    Text(byline).font(compact ? .caption : .subheadline).foregroundStyle(.secondary)
                }
            }
        }
        .lineLimit(1)
        .frame(maxWidth: .infinity)
        .contentShape(Rectangle())
    }

    private var title: String {
        guard let snapshot else { return "Connecting…" }
        switch snapshot.transport {
        case .stopped: return "Not Playing"
        case .openFailed: return "Unable to play"
        default:
            if let title = snapshot.currentTrack?.title, !title.isEmpty { return title }
            return snapshot.transport == .buffering ? "Buffering…" : "Untitled"
        }
    }
}

struct Transport: View {
    let session: MusicSession
    let expanded: Bool
    let openQueue: (() -> Void)?
    @Environment(\.verticalSizeClass) private var height

    var body: some View {
        VStack(spacing: 0) {
            if !expanded {
                if let openQueue {
                    Button(action: openQueue) {
                        TrackCaption(snapshot: session.snapshot, compact: true)
                            .frame(minHeight: 40)
                    }
                    .buttonStyle(.plain)
                    .accessibilityHint("Show queue")
                    .accessibilityIdentifier("nowPlaying")
                } else {
                    TrackCaption(snapshot: session.snapshot, compact: true)
                }
            }
            HStack(spacing: 24) {
                Button("Previous", systemImage: "backward.fill") { send(.previous) }
                    .disabled(!session.hasQueue)
                let playing = session.snapshot?.transportState == .playing
                Button(
                    playing ? "Pause" : "Play",
                    systemImage: playing ? "pause.circle.fill" : "play.circle.fill"
                ) {
                    Task { await session.playOrPause() }
                }
                .font(.system(size: expanded && height != .compact ? 56 : 40))
                .foregroundStyle(.tint)
                .disabled(session.starting)
                Button("Next", systemImage: "forward.fill") { send(.next) }
                    .disabled(!session.hasQueue)
            }
            .font(.title2)
            .labelStyle(.iconOnly)
            .buttonStyle(TransportButtonStyle())
            if expanded, let snapshot = session.snapshot {
                Scrubber(session: session, snapshot: snapshot)
                    .id(snapshot.currentTrack?.id)
                HStack(spacing: 0) {
                    mode("Shuffle", "shuffle", snapshot.isShuffled, .toggleShuffle)
                    mode(
                        "Mute", snapshot.isMuted ? "speaker.slash.fill" : "speaker.wave.2",
                        snapshot.isMuted, .toggleMute)
                    mode(
                        snapshot.repeatMode == .track ? "Repeat One" : "Repeat",
                        snapshot.repeatMode == .track ? "repeat.1" : "repeat",
                        snapshot.repeatMode != .off, .toggleRepeat)
                }
            }
        }
        .disabled(session.snapshot == nil)
        .frame(maxWidth: 480)
        .padding(.horizontal, 16)
        .padding(.top, expanded ? 12 : 6)
        .padding(.bottom, 6)
        .playerGlass(radius: 30)
        .padding(.horizontal, 12)
        .padding(.bottom, 4)
    }

    private func mode(_ title: String, _ symbol: String, _ enabled: Bool, _ command: Playback.Command)
        -> some View
    {
        Button {
            send(command)
        } label: {
            Label(title, systemImage: symbol)
                .font(.footnote.weight(.medium))
                .lineLimit(1)
                .minimumScaleFactor(0.75)
                .frame(maxWidth: .infinity, minHeight: 44)
                .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .foregroundStyle(enabled ? Color.accentColor : .secondary)
        .accessibilityValue(enabled ? "On" : "Off")
    }

    private func send(_ command: Playback.Command) {
        session.perform { try session.playback.control(command) }
    }
}

private struct TransportButtonStyle: ButtonStyle {
    @Environment(\.isEnabled) private var enabled

    func makeBody(configuration: Configuration) -> some View {
        configuration.label
            .frame(minWidth: 44, minHeight: 44)
            .contentShape(Rectangle())
            .opacity(enabled ? (configuration.isPressed ? 0.5 : 1) : 0.35)
    }
}

private struct Scrubber: View {
    let session: MusicSession
    let snapshot: PlaybackSnapshot

    @State private var target: Double?

    var body: some View {
        /* the playback service publishes changes, not clock ticks. sample only while
        the track is playing and the listener isn't dragging the thumb. */
        TimelineView(
            .animation(minimumInterval: 0.5, paused: snapshot.transport != .playing || target != nil)
        ) { _ in
            let duration = snapshot.duration.map { $0 / .seconds(1) } ?? 0
            let seconds = target ?? elapsed
            let value = Binding(
                get: { min(max(0, seconds), duration) },
                set: { target = $0 }
            )
            HStack(spacing: 10) {
                Text(time(seconds))
                Slider(
                    value: value, in: 0...max(duration, 1),
                    onEditingChanged: { dragging in
                        if !dragging, let target {
                            session.perform { try session.playback.seek(to: .seconds(target)) }
                            self.target = nil
                        }
                    }
                ) {
                    Text("Playback position")
                }
                .disabled(duration <= 0)
                .accessibilityValue(time(seconds))
                Text(duration > 0 ? time(duration) : "–:––")
            }
            .font(.caption.monospacedDigit())
            .foregroundStyle(.secondary)
        }
    }

    private var elapsed: Double {
        if snapshot.transport == .playing, case .ready(let current) = session.playback.state() {
            return current.position / .seconds(1)
        }
        return snapshot.position / .seconds(1)
    }

    private func time(_ seconds: Double) -> String {
        Duration.seconds(max(0, seconds)).formatted(
            .time(pattern: seconds >= 3600 ? .hourMinuteSecond : .minuteSecond))
    }
}

struct QueueView: View {
    let session: MusicSession

    @State private var queue: QueueSnapshot?
    @State private var problem: String?

    var body: some View {
        Group {
            if let problem {
                ContentUnavailableView {
                    Label("Couldn’t load queue", systemImage: "exclamationmark.triangle")
                } description: {
                    Text(problem)
                } actions: {
                    Button("Retry", action: refresh)
                }
            } else if let queue {
                if queue.count == 0 {
                    ContentUnavailableView(
                        "Queue is empty", systemImage: "music.note.list",
                        description: Text("Play a song or add one from your library."))
                } else {
                    QueueRows(session: session, queue: queue) { problem = $0.localizedDescription }
                }
            } else {
                ProgressView("Loading queue…")
            }
        }
        .navigationTitle("Queue")
        .task {
            for await _ in session.playback.queueChanges {
                refresh()
            }
        }
    }

    private func refresh() {
        do {
            queue = try session.playback.queue()
            problem = nil
        } catch {
            problem = error.localizedDescription
        }
    }
}

private struct QueueRows: View {
    let session: MusicSession
    let queue: QueueSnapshot
    let onFailure: (Error) -> Void

    private let pageSize = 40
    @State private var visible: Set<Int> = []
    @State private var loaded: QueueSnapshot?
    @State private var entries: [Int: QueueSnapshot.Entry] = [:]

    private struct Request: Equatable {
        let snapshot: ObjectIdentifier
        let pages: Set<Int>
    }

    var body: some View {
        let request = Request(snapshot: ObjectIdentifier(queue), pages: Set(visible.map { $0 / pageSize }))

        ScrollViewReader { scroller in
            List(0..<queue.count, id: \.self) { index in
                HStack {
                    if let loaded, let entry = entries[index] {
                        row(entry, from: loaded)
                    } else {
                        HStack {
                            Image(systemName: "music.note").frame(width: 44, height: 44)
                            Text("Loading song…").redacted(reason: .placeholder)
                        }
                        .foregroundStyle(.secondary)
                    }
                }
                .onAppear { visible.insert(index) }
                .onDisappear { visible.remove(index) }
            }
            .listStyle(.plain)
            .onAppear {
                if let index = queue.currentIndex { scroller.scrollTo(index, anchor: .center) }
            }
            .toolbar {
                if let index = queue.currentIndex {
                    Button("Show current song", systemImage: "scope") {
                        scroller.scrollTo(index, anchor: .center)
                    }
                }
            }
            .task(id: request) {
                /* keep visible metadata until its replacement arrives. the action on
                each row must use the snapshot that supplied that occurrence. */
                let snapshot = queue
                do {
                    var updated =
                        loaded === snapshot
                        ? entries.filter { request.pages.contains($0.key / pageSize) }
                        : [:]
                    for page in request.pages {
                        let offset = page * pageSize
                        guard offset < snapshot.count, updated[offset] == nil else { continue }
                        for entry in try await snapshot.read(offset: offset, limit: pageSize) {
                            updated[entry.index] = entry
                        }
                    }
                    try Task.checkCancellation()
                    entries = updated
                    loaded = snapshot
                } catch {
                    if !Task.isCancelled { onFailure(error) }
                }
            }
        }
    }

    private func row(_ entry: QueueSnapshot.Entry, from snapshot: QueueSnapshot) -> some View {
        let current = snapshot.currentIndex == entry.index
        return Button {
            session.perform { try snapshot.play(entry) }
        } label: {
            SongLabel(session: session, song: entry.track, playing: current, index: entry.index)
        }
        .buttonStyle(.plain)
        .accessibilityAddTraits(current ? .isSelected : [])
        .swipeActions {
            Button("Remove", systemImage: "minus.circle", role: .destructive) {
                session.perform { try snapshot.remove(entry) }
            }
        }
    }
}
