import Foundation
import musikcore
import Testing

@Test @MainActor
func synchronousSubscriptions() throws {
    var source: EventSource<String>? = try EventSource()
    var order: [String] = []
    var first: EventSource<String>.Subscription?
    first = try source!.subscribe { value in
        first?.cancel()
        first = nil
        order.append("first " + value)
    }
    let second = try source!.subscribe { order.append("second " + $0) }
    try source!.publish("one")
    try source!.publish("two")
    #expect(order == ["first one", "second one", "second two"])
    source = nil
    second.cancel()
    second.cancel()
}

@Test @MainActor
func contextValidation() throws {
    #expect(throws: CoreError.self) {
        try Context(limits: .init(maximumPageSize: -1))
    }
    let context = try Context()
    #expect(context.enabledServices.isEmpty)
    #expect(Context.abiVersion > 0)
    #expect(throws: CoreError.self) { try context.log("no\0suffix") }
    #expect(throws: CoreError.self) { try context.addMusicFolder(URL(string: "https://example.org")!) }
}

@Test(.enabled(if: ProcessInfo.processInfo.environment["MUSIKCORE_TEST_PLUGINS"] != nil))
@MainActor
func typedSettings() throws {
    #expect(throws: CoreError.self) { try SettingsStore(.named("../bad")) }
    #expect(throws: CoreError.self) { try SettingKey<Bool>("bad\0name") }
    let key = try SettingKey<String>("title")
    let store = try SettingsStore(.named("swift-test"))
    let other = try SettingsStore(.named("swift-test"))
    #expect(try store.value(for: key, default: "fallback") == "fallback")
    try store.set("Björk", for: key)
    #expect(try other.value(for: key, default: "") == "Björk")
    #expect(try other.value(for: SettingKey<Bool>("title"), default: false) == false)
    #expect(throws: CoreError.self) {
        try store.setCustomValues(["title": .text("rejected"), "invalid": .number(.infinity)])
    }
    #expect(try store.value(for: key, default: "") == "Björk")
    try store.setCustomValues(["enabled": .boolean(true), "count": .integer(7), "gain": .number(-3.25)])
    try store.save()
    #expect(try other.value(for: SettingKey<Bool>("enabled"), default: false))
    #expect(try other.value(for: SettingKey<Int32>("count"), default: 0) == 7)
    #expect(try other.value(for: SettingKey<Double>("gain"), default: 0) == -3.25)
    #expect(try Set(store.keys()) == ["title", "enabled", "count", "gain"])
}

/* run in the existing exclusive managed context with isolated client settings. */
@MainActor
func checkRuntimeServices(_ context: Context) async throws {
    #expect(context.enabledServices == .all)

    let key = try SettingKey<Bool>("swift_test_flag")
    let application = try SettingsStore(.application)
    let session = try SettingsStore(.session)
    try application.set(true, for: key)
    #expect(try application.value(for: key, default: false))
    #expect(try !session.value(for: key, default: false))

    #expect(try context.directory(.data).isFileURL)
    #expect(try context.translation(for: "swift.unknown") == "swift.unknown")
    #expect(try context.localeInteger(for: "swift.unknown") == nil)
    #expect(try context.lastFMAccount() == nil)
    await #expect(throws: CoreError.self) { try await context.lyrics(artist: "a\0b", title: "test") }

    let server = try #require(context.plugins().first { $0.filename.contains("libserver") })
    let settings = try context.settings(for: server)
    #expect(settings.contains { $0.key == "http_server_port" })
    var configuration = try context.localServerConfiguration()
    try #require(!configuration.audioEnabled && !configuration.metadataEnabled)
    configuration.cacheCount = 17
    try context.configureLocalServer(configuration)
    #expect(try context.localServerConfiguration() == configuration)
    #expect(throws: CoreError.self) {
        try context.saveSettings(
            ["http_server_port": .integer(-1), "transcoder_cache_count": .integer(19)], for: server)
    }
    #expect(try context.localServerConfiguration().cacheCount == 17)

    let messages = context.logEntries
    try context.log("test entry", level: .warning, tag: "swift.fixture")
    for await message in messages where message.tag == "swift.fixture" {
        #expect(message.level == .warning && message.message == "test entry")
        break
    }

    let music = try #require(ProcessInfo.processInfo.environment["MUSIKCORE_TEST_MUSIC"])
    let folder = URL(fileURLWithPath: music, isDirectory: true)
    try context.addMusicFolder(folder)
    #expect(try context.musicFolders().contains(folder))
    /* before the first scan the native indexer can still be stopped. */
    let initial = try context.indexerState()
    var events = try context.indexEvents().makeAsyncIterator()
    #expect(await events.next() == .current(initial))
    try context.scheduleScan()
    #expect(await events.next() == .started)
    while let event = await events.next() {
        if case .progress = event { continue }
        #expect(event == .finished)
        break
    }
    #expect(try await context.library().search().count == 2)
    try context.removeMusicFolder(folder)
    #expect(try context.musicFolders().isEmpty)
}
