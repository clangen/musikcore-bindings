import Foundation
import musikcore
import Testing

/* a cancelled view task must not silence another view or a later subscription. */
@MainActor
func checkPlaybackObservers(on playback: Playback) async throws {
    var other = playback.states.makeAsyncIterator()
    #expect(await other.next() == playback.state())
    let (started, signal) = AsyncStream<Void>.makeStream()
    let first = Task {
        for await _ in playback.states {
            signal.yield()
        }
    }
    for await _ in started { break }
    first.cancel()
    await first.value

    var next = playback.states.makeAsyncIterator()
    #expect(await next.next() == playback.state())
    try playback.setVolume(0.25)
    for var observer in [other, next] {
        while true {
            let state = try #require(await observer.next(), "Observer ended after a different task cancelled")
            if case .ready(let snapshot) = state, snapshot.volume == 0.25 {
                break
            }
        }
    }
}

/* a stream must not keep the playback service alive. */
@MainActor
func checkPlaybackRelease(server: Library) async throws {
    var controller: Playback? = try Playback(server: server)
    let isAlive = { [weak controller] in controller != nil }
    var iterator = controller!.states.makeAsyncIterator()
    /* release before suspending so no additional callbacks can race the initial snapshot.
    AsyncStream delivers its buffered value before reporting the end of the stream. */
    controller = nil
    #expect(!isAlive())
    #expect(await iterator.next() != nil)
    #expect(await iterator.next() == nil)
}

/* identical track IDs from different libraries must never be sent to the wrong server. */
@MainActor
func checkCrossLibraryRejection(localPlayback: Playback, controller: Playback) async throws {
    let path = try #require(ProcessInfo.processInfo.environment["MUSIKCORE_TEST_LIBRARY"])
    let local = try Library.open(directory: URL(fileURLWithPath: path))
    let localTracks = try await local.search()
    try #require(localTracks.count > 0)
    do {
        try localPlayback.enqueue(localTracks)
        Issue.record("A read-only database has no playback service")
    } catch let error as CoreError {
        #expect(error.reason == .unsupported)
    }
    do {
        try controller.enqueue(localTracks)
        Issue.record("Server accepted tracks from an unrelated library")
    } catch let error as CoreError {
        #expect(error.reason == .staleSnapshot)
    }
}

/* edits refer to an occurrence in the captured order, including when track IDs repeat. */
@MainActor
func checkQueue(on playback: Playback, tracks: TrackList, page: [Track]) async throws {
    var changes = playback.queueChanges.makeAsyncIterator()
    #expect(await changes.next() != nil)
    try playback.replaceQueue(with: tracks)
    #expect(await changes.next() != nil)
    try playback.enqueue(tracks)
    let queue = try playback.queue()
    #expect(queue.currentIndex == nil)
    let entries = try await queue.read()
    try #require(entries.count == 4)
    #expect(entries.map(\.track.id) == (page + page).map(\.id))
    #expect(entries[0].id != entries[2].id)
    let partial = try await queue.read(offset: 2, limit: 1)
    #expect(partial == [entries[2]])
    #expect(throws: CoreError.self) { try queue.move(entries[0], to: 4) }
    try queue.move(entries[2], to: 1)
    do {
        try queue.remove(entries[0])
        Issue.record("A stale queue edit should fail")
    } catch let error as CoreError {
        #expect(error.reason == .staleSnapshot)
    }

    let reordered = try playback.queue()
    let moved = try await reordered.read()
    #expect(moved.map(\.track.id) == [page[0].id, page[0].id, page[1].id, page[1].id])
    #expect(throws: CoreError.self) { try reordered.remove(entries[0]) }
    try reordered.remove(moved[0])
    #expect(try playback.queue().count == 3)
    try playback.clearQueue()
    let empty = try playback.queue()
    #expect(try await empty.read().isEmpty)

    /* opening the same server twice produces distinct session-scoped IDs. */
    var second: Library? = try await Library.connect(
        to: testServerConfiguration(),
        password: #require(ProcessInfo.processInfo.environment["MUSIKCORE_TEST_PASSWORD"]))
    let isAlive = { [weak second] in second != nil }
    let secondID = second!.id
    try playback.enqueue(tracks)
    try await playback.enqueue(second!.search("First"))
    second = nil
    #expect(isAlive())
    let mixed = try await playback.queue().read()
    try #require(mixed.count == 3)
    #expect(mixed[0].track.id == page[0].id)
    #expect(mixed[2].track.id?.libraryID == secondID)
    try playback.clearQueue()
    #expect(!isAlive())
}
