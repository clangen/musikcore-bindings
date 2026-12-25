import Foundation
import Musikcore
import Testing

@Test @MainActor
func rejectsInvalidHost() async {
    await #expect(throws: MusikcoreError.self) {
        try await Library.connect(host: "local\0host")
    }
}

private let environment = ProcessInfo.processInfo.environment

/* wait for native events, including a change of tracks, instead of assuming that accepting a command
means the decoder has started. the test runner bounds the process lifetime. */
@MainActor
private func waitFor(_ expected: PlaybackState.Transport, on playback: Playback, duration: Double? = nil)
    async throws
{
    for await _ in playback.changes {
        switch try playback.state() {
        case .ready(.openFailed, _, _, _, _):
            Issue.record("Failed to open the audio stream")
            return
        case .ready(let transport, _, let seconds, _, _) where transport == expected:
            if duration == nil || duration == seconds {
                return
            }
        case .unavailable(let error): throw error
        default: continue
        }
    }
    Issue.record("Playback listener closed unexpectedly")
}

@Test(.enabled(if: environment["MUSIKCORE_TEST_PLUGINS"] != nil))
@MainActor
func streamRemoteLibrary() async throws {
    let plugins = URL(fileURLWithPath: try #require(environment["MUSIKCORE_TEST_PLUGINS"]))
    let playback = try Playback(plugins: plugins)
    do {
        _ = try Playback(plugins: plugins)
        Issue.record("A second managed context unexpectedly opened")
    } catch let error as MusikcoreError {
        #expect(error.reason == .busy)
        #expect(!error.message.isEmpty)
    }

    let remote = try await Library.connect(
        host: "127.0.0.1", port: try #require(UInt16(environment["MUSIKCORE_TEST_PORT"] ?? "")),
        audioPort: try #require(UInt16(environment["MUSIKCORE_TEST_AUDIO_PORT"] ?? "")),
        password: try #require(environment["MUSIKCORE_TEST_PASSWORD"]))

    /* the main actor cannot dispatch the reply until the immediate task suspends. */
    if #available(macOS 26, iOS 26, *) {
        let pending = Task.immediate { try await remote.search() }
        pending.cancel()
        await #expect(throws: CancellationError.self) { try await pending.value }
    }
    let tracks = try await remote.search()
    try #require(tracks.count == 2)
    let page = try await tracks.read()
    #expect(Set(page.map(\.title)) == ["First", "Second"])
    #expect(page.first?.artist == "Artist")
    #expect(try await tracks.read(offset: 2).isEmpty)
    await #expect(throws: MusikcoreError.self) { try await tracks.read(offset: -1) }
    #expect(throws: MusikcoreError.self) { try playback.play(tracks, startingAt: 2) }
    #expect(throws: MusikcoreError.self) { try playback.seek(to: .nan) }
    #expect(throws: MusikcoreError.self) { try playback.setVolume(1.1) }

    #expect(try await playback.library.search().count == 0)
    #expect(throws: MusikcoreError.self) { try Playback(server: playback.library) }

    let firstDuration = page[0].title == "First" ? 3.0 : 5.0
    try playback.play(tracks)
    try await waitFor(.playing, on: playback, duration: firstDuration)
    try playback.control(.pause)
    try await waitFor(.paused, on: playback)
    try playback.control(.resume)
    try await waitFor(.playing, on: playback)
    try await waitFor(.playing, on: playback, duration: firstDuration == 3 ? 5 : 3)
    try playback.control(.stop)
    try await waitFor(.stopped, on: playback)

    let controller = try Playback(server: remote)
    try await waitFor(.stopped, on: controller)
    try controller.play(tracks)
    try await waitFor(.playing, on: controller)
    try controller.control(.stop)
    try await waitFor(.stopped, on: controller)
}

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
