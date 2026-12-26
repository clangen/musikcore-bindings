import Foundation
import musikcore
import Testing

/* run on the fixture's only managed context. settings changes stay in the isolated profile. */
@MainActor
func checkAudioSettings(_ context: Context) async throws {
    let other = try Context()
    #expect(throws: CoreError.self) { try other.reloadOutput() }
    #expect(throws: CoreError.self) { try other.setSpectrumEnabled(true) }
    #expect(throws: CoreError.self) { try Player(context: other) }

    let output = try context.outputConfiguration()
    let driver = try #require(output.drivers.first)
    #expect(output.selectedDriver == driver)
    #expect(try context.outputConfiguration(for: driver) == output)
    #expect(throws: CoreError.self) { try context.selectOutputDriver(driver + "\0ignored") }
    #expect(throws: CoreError.self) { try context.selectOutputDevice(.systemDefault(driver: "missing")) }
    try context.selectOutputDriver(driver)
    try context.selectOutputDevice(.systemDefault(driver: driver))
    try context.configureOutput(.systemDefault(driver: driver))
    try context.setOutputTransport(.crossfade)
    #expect(try context.outputConfiguration().transport == .crossfade)
    try context.setOutputTransport(output.transport)
    try context.reloadOutput()
    #expect(try context.outputConfiguration() == output)

    let gain = try context.gainSettings()
    try context.setPreamp(decibels: -2)
    try context.setReplayGain(.album)
    #expect(throws: CoreError.self) { try context.setPreamp(decibels: .infinity) }
    #expect(try context.gainSettings().preampDB == -2)
    #expect(try context.gainSettings().replayGain == .album)
    try context.setPreamp(decibels: gain.preampDB)
    try context.setReplayGain(gain.replayGain)

    let state = try context.equalizer()
    let gains = state.bands.map(\.gainDB)
    try #require(gains.count == EqualizerState.bandCount)
    #expect(throws: CoreError.self) { try other.setEqualizerEnabled(!state.isEnabled) }
    #expect(throws: CoreError.self) { try context.setEqualizerGains(decibels: Array(gains.dropLast())) }
    var edit = gains
    edit[0] = .nan
    #expect(throws: CoreError.self) { try context.setEqualizerGains(decibels: edit) }
    #expect(try context.equalizer() == state)
    var changes = try context.equalizerChanges().makeAsyncIterator()
    #expect(await changes.next() != nil)
    try context.setEqualizerEnabled(!state.isEnabled)
    #expect(await changes.next() != nil)
    #expect(try context.equalizer().isEnabled != state.isEnabled)
    edit[0] = 1
    try context.setEqualizerGains(decibels: edit)
    #expect(try context.equalizer().bands.map(\.gainDB) == edit)
    try context.setEqualizerGains(decibels: gains)
    try context.setEqualizerEnabled(state.isEnabled)

    let names = try context.visualizers()
    #expect(throws: CoreError.self) { try context.showVisualizer(at: names.count) }
    #expect(try !context.isVisualizerVisible())
    #expect(throws: CoreError.self) { try context.hideVisualizer() }
    try context.setSpectrumEnabled(true)
    #expect(try context.spectrum() == nil)
    try context.setSpectrumEnabled(false)
}

/* two independent subscriptions observe the same player without extending its lifetime.
use native events to wait for a real decoder and a subsequent failure to open a missing file. */
@MainActor
func checkPlayer(_ context: Context) async throws {
    let path = try #require(ProcessInfo.processInfo.environment["MUSIKCORE_TEST_MUSIC"])
    let music = URL(fileURLWithPath: path)
    var owner: Player? = try Player(context: context)
    let isAlive = { [weak owner] in owner != nil }
    try await exercisePlayer(try #require(owner), music: music)
    var changes = try #require(owner).snapshots().makeAsyncIterator()
    owner = nil
    #expect(!isAlive())
    #expect(await changes.next()?.state == .failed)
    #expect(await changes.next() == nil)
}

@MainActor
private func exercisePlayer(_ player: Player, music: URL) async throws {
    var changes = try player.snapshots().makeAsyncIterator()
    var second = try player.snapshots().makeAsyncIterator()
    #expect(await changes.next()?.state == .stopped)
    #expect(await second.next()?.state == .stopped)
    #expect(throws: CoreError.self) { try player.play("bad\0uri") }
    #expect(throws: CoreError.self) { try player.setVolume(.nan) }
    #expect(throws: CoreError.self) { try player.seek(to: .seconds(-1)) }
    try player.setVolume(0.5)
    #expect(await changes.next()?.volume == 0.5)
    #expect(await second.next()?.volume == 0.5)

    try player.play(music.appendingPathComponent("01.wav"))
    while let snapshot = await changes.next() {
        try #require(snapshot.state != .failed && snapshot.state != .finished)
        if snapshot.state == .playing { break }
    }
    #expect(try player.snapshot().duration == .seconds(3))
    try player.pause()
    #expect(try player.snapshot().state == .paused)
    try player.resume()
    try player.seek(to: .milliseconds(100))
    try player.stop()
    #expect(try player.snapshot().state == .stopped)

    try player.play(music.appendingPathComponent("missing.wav"))
    while let snapshot = await changes.next() {
        if snapshot.state == .failed { break }
    }
    #expect(try player.snapshot().state == .failed)
}

/* duplicate occurrences keep distinct identities through a queue replacement.
validate every occurrence before committing the first edit in a group. */
@MainActor
func checkQueueOperations(on playback: Playback, tracks: TrackList) async throws {
    #expect(try !playback.status().isRemote)
    #expect(throws: CoreError.self) {
        try playback.context.configurePlaybackDestination(.remote(server: playback.library))
    }
    var changes = playback.changes.makeAsyncIterator()
    #expect(await changes.next() == .initial)
    try playback.control(.toggleMute)
    while let change = await changes.next() {
        if change == .volume { break }
    }
    try playback.control(.toggleMute)

    let first = try tracks.reference(at: 0)
    try playback.replaceQueue(with: tracks, retainingAt: 1)
    #expect(throws: CoreError.self) { try playback.replaceQueue(with: tracks, retainingAt: -1) }
    try playback.enqueue(first, at: .beginning)
    let queue = try playback.queue()
    let other = try playback.queue()
    #expect(queue.hasSameEntries(as: other))
    #expect(queue.revision == other.revision)
    #expect(try queue.ids == [first.id] + tracks.ids)
    #expect(try queue.tracks().ids == queue.ids)
    let rows = try await queue.read(fields: [.title])
    let different = try await other.read()
    try #require(rows.count == 3)
    #expect(try queue.reference(for: rows[0])?.id == first.id)
    #expect(throws: CoreError.self) { try queue.remove([rows[0], rows[0]]) }
    #expect(throws: CoreError.self) { try queue.remove([rows[0], different[1]]) }
    #expect(try queue.hasSameEntries(as: playback.queue()))
    try queue.remove([rows[2], rows[0]])
    #expect(try playback.queue().ids == [first.id])
    try playback.clearQueue()
    #expect(try playback.queue().ids == [])
}
