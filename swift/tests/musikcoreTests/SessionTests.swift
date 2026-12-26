import Foundation
import musikcore
import Testing

/* a new session can be observed before dispatching its first request. */
@Test @MainActor
func observeBeforeConnecting() async throws {
    var session: RemoteSession? = try RemoteSession(server: ServerConfiguration(host: "localhost"))
    var states = session!.states.makeAsyncIterator()
    #expect(await states.next() == .disconnected)
    session = nil
    #expect(await states.next() == nil)
}

@Test
func streamingPreferences() throws {
    let server = try ServerConfiguration(
        host: "localhost", security: .plaintext, audioSecurity: .tls,
        streaming: .whenUnrecognized(.opus, kilobitsPerSecond: 96))
    #expect(server.audioSecurity == .tls)
    #expect(server.streaming == .whenUnrecognized(.opus, kilobitsPerSecond: 96))
    for rate in [-1, 0, 9999, .max] {
        #expect(throws: CoreError.self) {
            try ServerConfiguration(host: "localhost", streaming: .transcode(.aac, kilobitsPerSecond: rate))
        }
    }
    #expect(throws: CoreError.self) { try ServerConfiguration(host: "localhost", maximumPendingQueries: 0) }
    #expect(throws: CoreError.self) {
        try ServerConfiguration(host: "localhost", security: .plaintext, allowUntrustedAudioCertificate: true)
    }
}

/* two library handles share the connection, retain separate selection identities and
remain usable when the same database is reconnected explicitly. */
@Test(.enabled(if: ProcessInfo.processInfo.environment["MUSIKCORE_TEST_PORT"] != nil))
@MainActor
func reconnectSharedSession() async throws {
    let password = try #require(ProcessInfo.processInfo.environment["MUSIKCORE_TEST_PASSWORD"])
    var session: RemoteSession? = try RemoteSession(server: testServerConfiguration(), password: password)
    try await session!.connect()
    let first = try session!.openLibrary()
    let second = try session!.openLibrary()
    #expect(first.id != second.id)
    let results = try await first.search()
    try session!.disconnect()
    #expect(second.connectionState == .disconnected)
    try await session!.connect()
    session = nil
    #expect(try await results.read().count == 2)
    #expect(try await second.search().count == 2)
}
