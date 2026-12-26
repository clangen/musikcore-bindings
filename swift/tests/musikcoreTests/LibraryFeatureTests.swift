import Foundation
import musikcore
import Testing

/* validate settings before a malformed endpoint can start a native connection. */
@Test
func serverConfiguration() throws {
    let server = try ServerConfiguration(host: "music.example.org")
    #expect(server.security == .tls)
    #expect(server.webSocketPort == nil && server.audioPort == nil)
    #expect(try ServerConfiguration(host: "::1", security: .plaintext).host == "::1")
    for host in ["", "host:7888", "ws://host", "user@host", "host/path", "music host"] {
        #expect(throws: CoreError.self) { try ServerConfiguration(host: host) }
    }
    #expect(throws: CoreError.self) { try ServerConfiguration(host: "localhost", audioPort: 0) }
    #expect(throws: CoreError.self) { try ServerConfiguration(host: "localhost", webSocketPort: 0) }
}

private let environment = ProcessInfo.processInfo.environment

@MainActor
private func remoteLibrary() async throws -> Library {
    try await Library.connect(
        to: testServerConfiguration(), password: try #require(environment["MUSIKCORE_TEST_PASSWORD"]))
}

/* each stream must get an initial value and end when the owning library goes away. */
@Test(.enabled(if: environment["MUSIKCORE_TEST_PORT"] != nil))
@MainActor
func connectionObservers() async throws {
    var library: Library? = try await remoteLibrary()
    var first = library!.connectionStates.makeAsyncIterator()
    var second = library!.connectionStates.makeAsyncIterator()
    #expect(await first.next() == .connected)
    #expect(await second.next() == .connected)
    library = nil
    #expect(await first.next() == nil)
    #expect(await second.next() == nil)
}

/* two handles for the same server cannot exchange IDs. A cancelled page read must
leave the original result usable for subsequent reads. */
@Test(.enabled(if: environment["MUSIKCORE_TEST_PORT"] != nil))
@MainActor
func browseCategoriesAndArtwork() async throws {
    let library = try await remoteLibrary()
    let other = try await remoteLibrary()
    let genres = try await library.categories(.genre, matching: "azz", limit: 1)
    #expect(genres.total == 1)
    let genre = try #require(genres.values.first)
    #expect(genre.name == "Jazz")
    #expect(try await library.categories(.genre, offset: 1).values.isEmpty)
    let artists = try await library.categories(.artist, filteredBy: [genre.id])
    let artist = try #require(artists.values.first)
    #expect(artist.name == "Artist")
    let albums = try await library.categories(.album, filteredBy: [artist.id])
    #expect(albums.values.first?.name == "Album")
    let selection = [genre.id, artist.id]
    let tracks = try await library.search("First", filteredBy: selection)
    #expect(tracks.count == 1)
    if #available(macOS 26, iOS 26, *) {
        let pending = Task.immediate { try await tracks.read() }
        pending.cancel()
        await #expect(throws: CancellationError.self) { try await pending.value }
    }
    let track = try #require(try await tracks.read().first)
    let duplicate = try #require(try await other.search("First").read().first)
    #expect(track.id != duplicate.id)
    #expect(track.id?.libraryID == library.id)
    let art = try #require(try await library.artwork(for: track))
    #expect(!art.isEmpty)

    await #expect(throws: CoreError.self) { try await library.categories(.album, limit: 0) }
    await #expect(throws: CoreError.self) { try await library.categories(.album, offset: -1) }
    await #expect(throws: CoreError.self) { try await other.artwork(for: track) }
    do {
        _ = try await other.search(filteredBy: selection)
        Issue.record("Accepted a category from another session")
    } catch let error as CoreError {
        #expect(error.reason == .libraryMismatch)
    }
}

/* round-trip a playlist across the server, editing occurrences rather than track IDs. */
@Test(.enabled(if: environment["MUSIKCORE_TEST_PORT"] != nil))
@MainActor
func savedPlaylists() async throws {
    let library = try await remoteLibrary()
    let other = try await remoteLibrary()
    let tracks = try await library.search().read()
    let first = try #require(tracks.first?.id)
    let last = try #require(tracks.last?.id)
    await #expect(throws: CoreError.self) { try await library.createPlaylist(named: "  ") }
    await #expect(throws: CoreError.self) {
        try await other.createPlaylist(named: "Wrong", tracks: [first])
    }

    let id = try #require(try await library.createPlaylist(named: "Original", tracks: [first, last]))
    await #expect(throws: CoreError.self) { try await other.deletePlaylist(id) }
    try await library.renamePlaylist(id, to: "Renamed")
    let playlists = try await library.playlists()
    let playlist = try #require(playlists.first { $0.id == id })
    #expect(playlist.name == "Renamed")
    #expect(playlist.kind == .manual && playlist.sourceID == nil)
    try await library.append([first], to: id)
    let added = try await library.tracks(in: id).read()
    #expect(added.compactMap(\.id) == [first, last, first])
    try await library.removeRows([0], from: id)
    let removed = try await library.tracks(in: id).read()
    #expect(removed.compactMap(\.id) == [last, first])
    try await library.moveRows([1], in: id, to: 0)
    let moved = try await library.tracks(in: id).read()
    #expect(moved.compactMap(\.id) == [first, last])
    try await library.deletePlaylist(id)
    #expect(try await library.playlists().allSatisfy { $0.id != id })
}
