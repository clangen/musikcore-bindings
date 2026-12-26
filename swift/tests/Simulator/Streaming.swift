import AVFAudio
import Foundation
import musikcore

@main
struct Streaming {
    private enum Failure: Error {
        case missingFixture, invalidTracks, streamOpenFailed, incorrectTrack, inactiveOutput, listenerClosed
    }

    @MainActor
    static func main() async {
        do {
            try await stream()
            print("Simulator streamed both tracks through CoreAudio and drained the queue.")
        } catch {
            FileHandle.standardError.write(Data("Simulator streaming failed: \(error)\n".utf8))
            exit(EXIT_FAILURE)
        }
    }

    @MainActor
    private static func stream() async throws {
        let env = ProcessInfo.processInfo.environment
        guard let port = UInt16(env["MUSIKCORE_TEST_PORT"] ?? ""),
            let audioPort = UInt16(env["MUSIKCORE_TEST_AUDIO_PORT"] ?? ""),
            let password = env["MUSIKCORE_TEST_PASSWORD"]
        else { throw Failure.missingFixture }

        let server = try ServerConfiguration(
            host: "127.0.0.1", webSocketPort: port, audioPort: audioPort, security: .plaintext)
        let playback = try Playback()
        defer { withExtendedLifetime(playback) {} }
        let library = try await Library.connect(to: server, password: password)
        let tracks = try await library.search()
        let page = try await tracks.read()
        guard page.count == 2, Set(page.map(\.title)) == ["First", "Second"] else {
            throw Failure.invalidTracks
        }

        /* the bundled iOS output uses RemoteIO. require an active playback session and
        automatic advancement through the silent fixtures without sending transport commands. */
        try playback.play(tracks)
        var played = 0
        for await state in playback.states {
            switch state {
            case .connecting: continue
            case .unavailable(let error): throw error
            case .ready(let snapshot):
                if snapshot.transport == .openFailed { throw Failure.streamOpenFailed }
                if snapshot.transport == .stopped && played == page.count { return }
                guard snapshot.transport == .playing, let track = snapshot.currentTrack else { continue }
                if played > 0 && track.id == page[played - 1].id { continue }
                guard played < page.count, track.id != nil, track.id == page[played].id,
                    track.title == page[played].title
                else { throw Failure.incorrectTrack }
                let session = AVAudioSession.sharedInstance()
                guard session.category == .playback, session.sampleRate > 0 else {
                    throw Failure.inactiveOutput
                }
                print("Playing \(track.title) at \(session.sampleRate) Hz")
                played += 1
            }
        }
        throw Failure.listenerClosed
    }
}
