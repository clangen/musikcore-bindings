import musikcore_c
import Foundation
@testable import musikcore
import Testing

@Test
func foundationPreservesDiagnostics() throws {
    do {
        _ = try ServerConfiguration(host: "host\0name")
        Issue.record("Invalid server name accepted")
    } catch let error as CoreError {
        #expect(error.reason == .invalidArgument)
        #expect(!error.message.isEmpty)
        #expect(error.localizedDescription.contains(error.message))
    }
}

/* unsupported operations and a rejected server version share one native code.
the connection callback supplies the additional reason. */
@Test
func incompatibleServerPreservesCodeAndReason() {
    let failure = CoreError(
        MC_ERROR_UNSUPPORTED, "Version mismatch", remoteState: MC_REMOTE_INCOMPATIBLE_VERSION)
    #expect(failure.reason == .incompatibleVersion)
    #expect(failure.code == MC_ERROR_UNSUPPORTED.rawValue)
    #expect(failure.localizedDescription == "Version mismatch")
    #expect(CoreError(MC_ERROR_UNSUPPORTED).reason == .unsupported)
}

private let environment = ProcessInfo.processInfo.environment

private func port(_ name: String) throws -> UInt16 {
    try #require(UInt16(environment[name] ?? ""))
}

func testServerConfiguration() throws -> ServerConfiguration {
    try ServerConfiguration(
        host: "127.0.0.1",
        webSocketPort: port("MUSIKCORE_TEST_PORT"),
        audioPort: port("MUSIKCORE_TEST_AUDIO_PORT"),
        security: .plaintext)
}

@Test(.enabled(if: environment["MUSIKCORE_TEST_PORT"] != nil))
@MainActor
func rejectedLoginPreservesFailureCategory() async throws {
    let server = try testServerConfiguration()
    do {
        _ = try await Library.connect(to: server, password: "wrong password")
        Issue.record("Server accepted the wrong password")
    } catch let error as CoreError {
        #expect(error.reason == .authenticationFailed)
    }
}

/* gate the handshake before cancelling. then interrupt one authenticated socket and
check that the retained result is readable once the same server comes back. */
@Test(.enabled(if: environment["MUSIKCORE_TEST_PROXY"] != nil))
@MainActor
func cancellationAndReconnection() async throws {
    let controlPort = try #require(environment["MUSIKCORE_TEST_CONTROL"])
    func control(_ command: String) async throws {
        let url = try #require(URL(string: "http://127.0.0.1:\(controlPort)/\(command)"))
        let (_, response) = try await URLSession.shared.data(from: url)
        try #require((response as? HTTPURLResponse)?.statusCode == 200)
    }
    let proxy = try ServerConfiguration(
        host: "127.0.0.1",
        webSocketPort: port("MUSIKCORE_TEST_PROXY"),
        security: .plaintext)
    let password = try #require(environment["MUSIKCORE_TEST_PASSWORD"])
    try await control("hold")
    let pending = Task { try await Library.connect(to: proxy, password: password) }
    try await control("waiting")
    pending.cancel()
    await #expect(throws: CancellationError.self) { try await pending.value }
    try await control("resume")

    let library = try await Library.connect(to: proxy, password: password)
    let result = try await library.search()
    var events = library.connectionStates.makeAsyncIterator()
    #expect(await events.next() == .connected)
    try await control("disconnect")
    var interrupted = false
    while let event = await events.next() {
        if event == .disconnected || event == .connecting {
            interrupted = true
        } else if interrupted && event == .connected {
            #expect(try await result.read().count == 2)
            return
        }
    }
    Issue.record("Connection stream ended before reconnect")
}
