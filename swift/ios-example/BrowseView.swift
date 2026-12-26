import SwiftUI
import musikcore

enum LibrarySection: String, CaseIterable {
    case artists = "Artists"
    case albums = "Albums"
    case tracks = "Tracks"
    case playlists = "Playlists"

    var icon: String {
        switch self {
        case .artists: "music.mic"
        case .albums: "square.stack"
        case .tracks: "music.note"
        case .playlists: "music.note.list"
        }
    }
}

enum LibraryPage: Hashable {
    case browse(LibrarySection)
    case artist(CategoryValue.ID, String)
    case album(CategoryValue.ID, String)
    case playlist(Playlist.ID, String)
}

struct BrowseView: View {
    let session: MusicSession
    let page: LibraryPage

    var body: some View {
        switch page {
        case .browse(let initial):
            LibraryPager(session: session, section: initial)
        case .artist(let artist, let name):
            List {
                PagedRows { offset in
                    let page = try await session.library.categories(
                        .album, filteredBy: [artist], offset: offset)
                    return (page.values, page.total)
                } row: { _, album in
                    let name = album.name.isEmpty ? "Unknown Album" : album.name
                    NavigationLink(value: LibraryPage.album(album.id, name)) {
                        Label(name, systemImage: "opticaldisc")
                    }
                }
            }
            .listStyle(.plain)
            .navigationTitle(name)
        case .album(let id, let name):
            List {
                SongRows(session: session, album: true) { try await session.library.tracks(in: id) }
            }
            .listStyle(.plain)
            .navigationTitle(name)
        case .playlist(let id, let name):
            List {
                SongRows(session: session) { try await session.library.tracks(in: id) }
            }
            .listStyle(.plain)
            .navigationTitle(name)
        }
    }
}

private struct LibraryPager: View {
    let session: MusicSession
    @State var section: LibrarySection
    @State private var sort = TrackSort.title
    @State private var search = ""
    @State private var query = ""

    var body: some View {
        VStack(spacing: 0) {
            Picker("Browse", selection: $section) {
                ForEach(LibrarySection.allCases, id: \.self) { item in
                    Text(item.rawValue).tag(item)
                }
            }
            .pickerStyle(.segmented)
            .padding(.horizontal)
            .padding(.vertical, 8)

            TabView(selection: $section) {
                ForEach(LibrarySection.allCases, id: \.self) { item in
                    CollectionView(session: session, section: item, search: query, sort: sort)
                        .tag(item)
                }
            }
            .tabViewStyle(.page(indexDisplayMode: .never))
        }
        .navigationTitle("Library")
        .searchable(text: $search, placement: .navigationBarDrawer(displayMode: .always), prompt: "Search...")
        .autocorrectionDisabled()
        .task(id: search) {
            let text = search.trimmingCharacters(in: .whitespacesAndNewlines)
            if !text.isEmpty {
                try? await Task.sleep(for: .milliseconds(200))
            }
            if !Task.isCancelled { query = text }
        }
        .toolbar {
            if section == .tracks {
                Menu("Sort tracks", systemImage: "arrow.up.arrow.down") {
                    Picker("Sort tracks", selection: $sort) {
                        Text("Title").tag(TrackSort.title)
                        Text("Artist").tag(TrackSort.artist)
                        Text("Album").tag(TrackSort.album)
                        Text("Recently Added").tag(TrackSort.dateAddedDescending)
                        Text("Most Played").tag(TrackSort.playCountDescending)
                        Text("Top Rated").tag(TrackSort.ratingDescending)
                    }
                }
            }
        }
    }
}

private struct CollectionView: View {
    let session: MusicSession
    let section: LibrarySection
    let search: String
    let sort: TrackSort
    @State private var revision = 0

    var body: some View {
        List {
            results.id(search).id(revision)
        }
        .refreshable { revision += 1 }
        .scrollDismissesKeyboard(.immediately)
        .listStyle(.plain)
    }

    @ViewBuilder
    private var results: some View {
        switch section {
        case .tracks:
            SongRows(session: session) { try await session.library.search(search, sort: sort) }
                .id(sort)
        case .artists:
            PagedRows { offset in
                let page = try await session.library.categories(.artist, matching: search, offset: offset)
                return (page.values, page.total)
            } row: { _, artist in
                let name = artist.name.isEmpty ? "Unknown Artist" : artist.name
                NavigationLink(value: LibraryPage.artist(artist.id, name)) {
                    Label(name, systemImage: "person.crop.circle")
                }
            }
        case .albums:
            PagedRows { _ in
                let albums = try await session.library.albums(matching: search)
                return (albums, albums.count)
            } row: { _, album in
                let title = album.title.isEmpty ? "Unknown Album" : album.title
                NavigationLink(value: LibraryPage.album(album.id, title)) {
                    HStack(spacing: 12) {
                        CoverArt(library: session.library, id: album.artworkID, size: 56)
                        VStack(alignment: .leading, spacing: 3) {
                            Text(title).font(.headline)
                            Text(album.artist).font(.subheadline).foregroundStyle(.secondary)
                        }
                        .lineLimit(2)
                    }
                }
            }
        case .playlists:
            PagedRows { _ in
                let playlists = try await session.library.playlists()
                    .filter { search.isEmpty || $0.name.localizedStandardContains(search) }
                    .sorted { $0.name.localizedStandardCompare($1.name) == .orderedAscending }
                return (playlists, playlists.count)
            } row: { _, playlist in
                NavigationLink(value: LibraryPage.playlist(playlist.id, playlist.name)) {
                    Label(
                        playlist.name, systemImage: playlist.kind == .smart ? "lightbulb" : "music.note.list")
                }
            }
        }
    }
}

private struct SongRows: View {
    let session: MusicSession
    var album = false
    let open: @MainActor () async throws -> TrackList

    @State private var tracks: TrackList?

    var body: some View {
        if let tracks {
            PagedRows { offset in
                let fields: [TrackField] = album ? [.title, .artist, .track] : [.title, .artist]
                return (try await tracks.read(offset: offset, fields: fields), tracks.count)
            } row: { index, song in
                SongButton(session: session, tracks: tracks, index: index, song: song)
            }
        } else {
            LoadRow {
                let result = try await open()
                try Task.checkCancellation()
                tracks = result
            }
        }
    }
}

struct SongLabel: View {
    let session: MusicSession
    let song: Track
    let playing: Bool
    let index: Int

    var body: some View {
        HStack(spacing: 12) {
            Text(String(song[.track].flatMap(Int.init).flatMap { $0 > 0 ? $0 : nil } ?? index + 1))
                .font(.subheadline.monospacedDigit())
                .foregroundStyle(playing ? Color.accentColor : .secondary)
                .frame(minWidth: 32)
                .accessibilityHidden(true)
            VStack(alignment: .leading, spacing: 3) {
                Text(song.title.isEmpty ? "Untitled" : song.title)
                    .fontWeight(playing ? .bold : .regular)
                    .foregroundStyle(playing ? Color.accentColor : .primary)
                Text(song.artist.isEmpty ? "Unknown Artist" : song.artist)
                    .font(.subheadline)
                    .foregroundStyle(.secondary)
            }
            .lineLimit(2)
            Spacer(minLength: 0)
            if playing {
                Image(systemName: session.snapshot?.transport == .paused ? "pause.fill" : "waveform")
                    .foregroundStyle(.tint)
            }
        }
        .contentShape(Rectangle())
    }
}

private struct SongButton: View {
    let session: MusicSession
    let tracks: TrackList
    let index: Int
    let song: Track

    var body: some View {
        let playing =
            song.id != nil && session.snapshot?.currentTrack?.id == song.id
            && session.snapshot?.transport != .stopped

        Button {
            session.perform { try session.playback.play(tracks, startingAt: index) }
        } label: {
            SongLabel(session: session, song: song, playing: playing, index: index)
        }
        .buttonStyle(.plain)
        .accessibilityAddTraits(playing ? .isSelected : [])
        .contextMenu {
            Button("Play Next", systemImage: "text.insert") { enqueue(.next) }
            Button("Add to Queue", systemImage: "text.append") { enqueue(.end) }
        }
    }

    private func enqueue(_ placement: Playback.Placement) {
        session.perform {
            try session.playback.enqueue(tracks.reference(at: index), at: placement)
        }
    }
}

/* the trailing row requests one page when it becomes visible. use positions for
identity so that repeated songs in a playlist remain independent buttons. */
private struct PagedRows<Item, Row: View>: View {
    let load: @MainActor (Int) async throws -> ([Item], Int)
    @ViewBuilder let row: (Int, Item) -> Row

    @State private var items = [Item]()
    @State private var hasMore = true

    var body: some View {
        ForEach(items.indices, id: \.self) { index in
            row(index, items[index])
        }
        if hasMore {
            let offset = items.count
            LoadRow {
                let (page, count) = try await load(offset)
                try Task.checkCancellation()
                items.append(contentsOf: page)
                hasMore = !page.isEmpty && items.count < count
            }
            .id(offset)
        } else if items.isEmpty {
            ContentUnavailableView("No Results", systemImage: "music.note")
        }
    }
}

private struct LoadRow: View {
    let load: @MainActor () async throws -> Void

    @State private var errorMessage: String?

    var body: some View {
        if let errorMessage {
            VStack(alignment: .leading, spacing: 8) {
                Text(errorMessage).foregroundStyle(.secondary)
                Button("Try Again") { self.errorMessage = nil }
            }
        } else {
            ProgressView()
                .frame(maxWidth: .infinity)
                .task {
                    do {
                        try await load()
                    } catch {
                        if !Task.isCancelled { errorMessage = error.localizedDescription }
                    }
                }
        }
    }
}
