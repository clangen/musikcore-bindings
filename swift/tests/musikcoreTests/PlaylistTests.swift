import Foundation
import musikcore
import Testing

private let environment = ProcessInfo.processInfo.environment

/* independent streams must preserve the order of changes, finish on release and
carry the same library-scoped IDs as the writes that caused the events. */
@Test
@MainActor
func playlistObservers() async throws {
    let directory = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
    try FileManager.default.createDirectory(at: directory, withIntermediateDirectories: true)
    defer { try? FileManager.default.removeItem(at: directory) }

    var library: Library? = try Library.open(directory: directory, access: .readWrite)
    var first = try library!.playlistChanges().makeAsyncIterator()
    var second = try library!.playlistChanges().makeAsyncIterator()
    let id = try #require(try await library!.createPlaylist(named: "Original"))
    #expect(await first.next() == .created(id))
    try await library!.renamePlaylist(id, to: "Replacement")
    try await library!.replaceTracks(in: id, with: [])
    try await library!.deletePlaylist(id)
    #expect(await first.next() == .renamed(id))
    #expect(await first.next() == .contentsChanged(id))
    #expect(await first.next() == .deleted(id))
    #expect(await second.next() == .created(id))
    #expect(await second.next() == .renamed(id))
    #expect(await second.next() == .contentsChanged(id))
    #expect(await second.next() == .deleted(id))
    library = nil
    #expect(await first.next() == nil)
    #expect(await second.next() == nil)
}

/* reject invalid operand units and limits before a failed save can create a playlist. */
@Test
@MainActor
func invalidSmartPlaylist() async throws {
    let directory = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
    try FileManager.default.createDirectory(at: directory, withIntermediateDirectories: true)
    defer { try? FileManager.default.removeItem(at: directory) }
    let library = try Library.open(directory: directory, access: .readWrite)

    let invalid: [TrackPredicateQuery] = [
        .init(.matchAll, maxTracks: 0),
        .init(.matchAll, maxTracks: Int.max),
        .init(.all([])),
        .init(.text(.title, .contains, "Jazz\0hidden")),
        .init(.duration(.atLeast, .milliseconds(1500))),
    ]
    for query in invalid {
        do {
            try await library.createSmartPlaylist(named: "Invalid", query: query)
            Issue.record("Saved an invalid query.")
        } catch let error as CoreError {
            #expect(error.reason == .invalidArgument)
        }
    }
    var shared = TrackPredicate.matchAll
    for _ in 0..<10 {
        shared = .any([shared, shared])
    }
    do {
        try await library.createSmartPlaylist(named: "Oversized", query: .init(shared))
        Issue.record("Saved an oversized predicate tree.")
    } catch let error as CoreError {
        #expect(error.reason == .requestTooLarge)
    }
    #expect(try await library.playlists().isEmpty)
}

@MainActor
private func remotePlaylistLibrary() async throws -> Library {
    try await Library.connect(
        to: testServerConfiguration(), password: try #require(environment["MUSIKCORE_TEST_PASSWORD"]))
}

/* saved rules must round-trip across the ABI, including sibling order, UTF-8,
custom tags and typed numeric values. stale updates must leave newer edits intact. */
@Test(.enabled(if: environment["MUSIKCORE_TEST_PORT"] != nil))
@MainActor
func smartPlaylists() async throws {
    let library = try await remotePlaylistLibrary()
    let other = try await remotePlaylistLibrary()
    let files = try #require(try await library.sources().first { $0.id.isFiles }?.id)
    let schema = try await library.trackPredicateQuerySchema(in: .source(files))
    #expect(schema.orders.first == .album)
    #expect(
        schema.tests(for: .rating).contains {
            $0.comparison == .number(.atLeast) && $0.operand == .rating && $0.minimum == 0 && $0.maximum == 5
        })
    let absent = try TrackField.custom("tag:Météo")
    #expect(schema.tests(for: absent).contains { $0.comparison == .text(.contains) })
    #expect(schema.tests(for: .albumID).isEmpty)
    let query = TrackPredicateQuery(
        .all([
            .any([.rating(.atLeast, .unrated), .text(.title, .contains, "Été")]),
            .not(.text(absent, .equal, "sunny")),
            .missing(absent),
            .playCount(.atLeast, 0),
            .duration(.greater, .seconds(0)),
            .any([
                .matchAll, .before(.lastPlayed, utcSeconds: 42), .onOrAfter(.dateAdded, utcSeconds: 20),
                .inLast(.dateAdded, days: 10), .olderThan(.lastPlayed, days: 2),
            ]),
        ]), order: .title, maxTracks: 1)
    do {
        _ = try await other.search(query, in: .source(files))
        Issue.record("Accepted a source from another session.")
    } catch let error as CoreError {
        #expect(error.reason == .libraryMismatch)
    }
    /* a global preview evaluates the saved owner's scope even when the
    browser currently hides every source. */
    try library.setScope(.only([]))
    #expect(try await library.search(query).count == 0)
    let preview = try await library.search(query, in: .global)
    try library.setScope(.all)
    #expect(try await preview.read().map(\.title) == ["First"])
    let id = try await library.createSmartPlaylist(named: "Écouter", query: query)
    var saved = try await library.smartPlaylistDefinition(id)
    #expect(saved.id == id && saved.revision == 1)
    #expect(saved.query == query)
    #expect(saved.name == "Écouter" && saved.sourceID == nil)
    #expect(try await library.tracks(in: id).ids == preview.ids)

    saved.name = "Edited"
    saved.query = TrackPredicateQuery(.not(.matchAll))
    saved.sourceID = files
    try await library.updateSmartPlaylist(saved)
    saved.name = "Obsolete"
    do {
        try await library.updateSmartPlaylist(saved)
        Issue.record("Overwrote a newer revision.")
    } catch let error as CoreError {
        #expect(error.reason == .staleSnapshot)
    }
    let latest = try await library.smartPlaylistDefinition(id)
    #expect(latest.name == "Edited" && latest.revision > saved.revision)
    #expect(latest.sourceID == files && latest.query == saved.query)
    #expect(try await library.tracks(in: id).count == 0)
    try await library.deletePlaylist(id)
}

/* saving an ordered snapshot must preserve duplicates and reject foreign lists
even when the other connection references the same server. */
@Test(.enabled(if: environment["MUSIKCORE_TEST_PORT"] != nil))
@MainActor
func manualPlaylistSnapshots() async throws {
    let library = try await remotePlaylistLibrary()
    let other = try await remotePlaylistLibrary()
    let snapshot = try await library.search().copy(rows: [1, 0, 1])
    let id = try #require(try await library.createPlaylist(named: "Fixed", tracks: snapshot))
    let ids = try snapshot.ids
    #expect(try await library.tracks(in: id).ids == ids)
    try await library.append(snapshot, to: id)
    #expect(try await library.tracks(in: id).ids == ids + ids)
    let foreign = try await other.search()
    do {
        try await library.replaceTracks(in: id, with: foreign)
        Issue.record("Replaced tracks with a snapshot from another session.")
    } catch let error as CoreError {
        #expect(error.reason == .libraryMismatch)
    }
    #expect(try await library.tracks(in: id).ids == ids + ids)
    try await library.replaceTracks(in: id, with: [])
    #expect(try await library.tracks(in: id).count == 0)
    try await library.replaceTracks(in: id, with: snapshot)
    #expect(try await library.tracks(in: id).ids == ids)
    #expect(try await library.playlists().first { $0.id == id }?.name == "Fixed")
    try await library.deletePlaylist(id)
}
