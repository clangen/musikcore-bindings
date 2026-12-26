import Foundation
import musikcore

@main
struct Example {
    private enum ExampleError: Error {
        case invalidPort(String)
        case streamOpenFailed
    }

    @MainActor
    static func main() async {
        do {
            try await run()
        } catch {
            FileHandle.standardError.write(Data("musikcore-swift: \(error)\n".utf8))
            exit(EXIT_FAILURE)
        }
    }

    @MainActor
    private static func run() async throws {
        let args = Array(CommandLine.arguments.dropFirst())
        guard (2...3).contains(args.count), ["inspect", "remote", "play"].contains(args[0]) else {
            print(
                """
                musikcore-swift inspect <library-directory> [search]
                musikcore-swift remote <host> [search]
                musikcore-swift play <plugins-directory> [search]
                Set MUSIKCORE_HOST to stream a remote library with play.
                """)
            return
        }
        let env = ProcessInfo.processInfo.environment
        func connect(_ host: String) async throws -> Library {
            func port(_ key: String) throws -> UInt16? {
                guard let text = env[key] else { return nil }
                guard let value = UInt16(text) else { throw ExampleError.invalidPort(key) }
                return value
            }
            let server = try ServerConfiguration(
                host: host, webSocketPort: port("MUSIKCORE_PORT"), audioPort: port("MUSIKCORE_AUDIO_PORT"),
                security: env["MUSIKCORE_TLS"] == "1" ? .tls : .plaintext)
            return try await Library.connect(to: server, password: env["MUSIKCORE_PASSWORD"] ?? "")
        }

        #if os(iOS)
            let playback = args[0] == "play" ? try Playback() : nil
        #else
            let playback = args[0] == "play" ? try Playback(plugins: URL(fileURLWithPath: args[1])) : nil
        #endif
        let library: Library
        if let playback {
            if let host = env["MUSIKCORE_HOST"] {
                library = try await connect(host)
            } else {
                library = playback.library
            }
        } else if args[0] == "remote" {
            library = try await connect(args[1])
        } else {
            library = try Library.open(directory: URL(fileURLWithPath: args[1]))
        }

        let results = try await library.search(args.count == 3 ? args[2] : "")
        print("\(results.count) tracks")
        for track in try await results.read(limit: 20) {
            print("\(track.artist) — \(track.title) (\(track.album))")
        }
        guard let playback, results.count > 0 else { return }
        /* observing a stream does not retain its playback service. */
        defer { withExtendedLifetime(playback) {} }
        try playback.play(results)
        var started = false
        for await state in playback.states {
            switch state {
            case .ready(let snapshot) where snapshot.transport == .playing: started = true
            case .ready(let snapshot) where snapshot.transport == .stopped && started: return
            case .ready(let snapshot) where snapshot.transport == .openFailed:
                throw ExampleError.streamOpenFailed
            case .unavailable(let error): throw error
            default: continue
            }
        }
    }
}
