import Foundation
import musikcore
import Testing

private let environment = ProcessInfo.processInfo.environment

/* wait for native events, including a change of tracks, instead of assuming that accepting a command
means the decoder has started. the test runner bounds the process lifetime. */
@MainActor
@discardableResult
private func waitFor(_ expected: PlaybackSnapshot.Transport, on playback: Playback, track: Track? = nil)
    async throws -> PlaybackSnapshot
{
    for await state in playback.states {
        switch state {
        case .ready(let snapshot):
            try #require(snapshot.transport != .openFailed, "Failed to open the audio stream")
            if snapshot.transport == expected, track == nil || snapshot.currentTrack?.id == track?.id {
                return snapshot
            }
        case .unavailable(let error): throw error
        case .connecting: continue
        }
    }
    return try #require(nil as PlaybackSnapshot?, "Playback listener closed unexpectedly")
}

#if os(macOS)
    @Test(.enabled(if: environment["MUSIKCORE_TEST_PLUGINS"] != nil))
    @MainActor
    func streamRemoteLibrary() async throws {
        let plugins = URL(fileURLWithPath: try #require(environment["MUSIKCORE_TEST_PLUGINS"]))
        let context = try Context(
            services: .all, plugins: plugins, startLocal: true, logging: true,
            limits: .init(defaultPageSize: 4, maximumPageSize: 32))
        let playback = try Playback(context: context)
        do {
            _ = try Playback(plugins: plugins)
            Issue.record("A second managed context unexpectedly opened")
        } catch let error as CoreError {
            #expect(error.reason == .busy)
            #expect(!error.message.isEmpty)
        }

        try await checkAudioSettings(context)
        try await checkPlayer(context)
        let remote = try await Library.connect(
            to: testServerConfiguration(), password: try #require(environment["MUSIKCORE_TEST_PASSWORD"]))

        /* the main actor cannot dispatch the reply until the immediate task suspends. */
        if #available(macOS 26, *) {
            let pending = Task.immediate { try await remote.search() }
            pending.cancel()
            await #expect(throws: CancellationError.self) { try await pending.value }
        }
        let tracks = try await remote.search()
        try #require(tracks.count == 2)
        let page = try await tracks.read()
        try #require(Set(page.map(\.title)) == ["First", "Second"])
        #expect(page.first?.artist == "Artist")
        #expect(try await tracks.read(offset: 2).isEmpty)
        await #expect(throws: CoreError.self) { try await tracks.read(offset: -1) }
        #expect(throws: CoreError.self) { try playback.play(tracks, startingAt: 2) }
        #expect(throws: CoreError.self) { try playback.seek(to: .milliseconds(-1)) }
        #expect(throws: CoreError.self) { try playback.setVolume(1.1) }

        #expect(try await playback.library.search().count == 0)
        #expect(throws: CoreError.self) { try Playback(server: playback.library) }

        try await checkPlaybackObservers(on: playback)
        try await checkQueueOperations(on: playback, tracks: tracks)
        try await checkQueue(on: playback, tracks: tracks, page: page)

        try context.setSpectrumEnabled(true)
        try playback.play(tracks)
        let first = try await waitFor(.playing, on: playback, track: page[0])
        #expect(first.duration == .seconds(page[0].title == "First" ? 3 : 5))
        #expect(first.currentTrack?.title == page[0].title)
        #expect(first.position >= .zero)
        #expect(first.transportState == .playing)
        #expect(try playback.currentTrackReference()?.id == page[0].id)
        #expect(try playback.queue().currentIndex == 0)
        try playback.control(.pause)
        try await waitFor(.paused, on: playback)
        try playback.seek(to: .milliseconds(250))
        try playback.control(.resume)
        try await waitFor(.playing, on: playback)
        let second = try await waitFor(.playing, on: playback, track: page[1])
        #expect(second.currentTrack?.title == page[1].title)
        try playback.control(.stop)
        try await waitFor(.stopped, on: playback)
        let frame = try #require(try context.spectrum())
        #expect(frame.bins.count == Spectrum.binCount)
        #expect(frame.sampleRateHz > 0)
        #expect(frame.bins.allSatisfy { (0...80).contains($0) })
        try context.setSpectrumEnabled(false)

        /* the same handle follows the selected destination. an edit captured before the
        switch must never reach the server, even when both libraries use the same IDs. */
        let before = try playback.queue()
        let row = try #require(try await before.read(limit: 1).first)
        try context.configurePlaybackDestination(.remote(server: remote))
        try await waitFor(.stopped, on: playback)
        #expect(try playback.status().isRemote)
        #expect(throws: CoreError.self) { try before.remove(row) }
        try context.configurePlaybackDestination(.local)
        #expect(try !playback.status().isRemote)
        #expect(try playback.queue().ids == before.ids)

        let controller = try Playback(server: remote)
        try await waitFor(.stopped, on: controller)
        #expect(try controller.status().isRemote)
        try await checkCrossLibraryRejection(localPlayback: playback, controller: controller)
        try controller.play(tracks)
        let serverTrack = try await waitFor(.playing, on: controller, track: page[0])
        #expect(serverTrack.currentTrack?.title == page[0].title)
        try controller.control(.stop)
        try await waitFor(.stopped, on: controller)
        try await checkPlaybackRelease(server: remote)
        try await checkRuntimeServices(context)
    }
#endif

/* a result owns its library, but copied track metadata must not keep native handles alive. */
@Test(.enabled(if: environment["MUSIKCORE_TEST_LIBRARY"] != nil))
@MainActor
func readOnlyLibraryLifetime() async throws {
    let path = try #require(environment["MUSIKCORE_TEST_LIBRARY"])
    var library: Library? = try Library.open(directory: URL(fileURLWithPath: path))
    let isAlive = { [weak library] in library != nil }
    var result = try await library?.search("First")
    library = nil
    #expect(isAlive())
    let page = try await result?.read()
    result = nil
    #expect(!isAlive())
    #expect(page?.map(\.title) == ["First"])
}
