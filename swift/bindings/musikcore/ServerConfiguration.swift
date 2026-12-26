import musikcore_c
import Foundation

/// Connection settings that can be shared without sharing the server password.
public struct ServerConfiguration: Sendable, Equatable {
    /// Encryption policy for a connection.
    public enum Security: Sendable {
        case tls
        /// Use only on a trusted network. The connection is unencrypted.
        case plaintext
    }

    /// Audio encoding requested from the server.
    public enum Encoding: Sendable {
        case mp3, opus, vorbis, flac, aac

        var native: mc_remote_transcoder_format {
            switch self {
            case .mp3: MC_REMOTE_TRANSCODER_MP3
            case .opus: MC_REMOTE_TRANSCODER_OPUS
            case .vorbis: MC_REMOTE_TRANSCODER_OGG
            case .flac: MC_REMOTE_TRANSCODER_FLAC
            case .aac: MC_REMOTE_TRANSCODER_AAC
            }
        }
    }

    /// Applies to streaming to this device. A matching encoder must be installed on the server.
    public enum Streaming: Sendable, Equatable {
        case original
        /// Transcode only when no installed decoder recognizes the extension.
        case whenUnrecognized(Encoding, kilobitsPerSecond: Int = 128)
        /// Transcode every track. FLAC determines its actual bitrate from the input.
        case transcode(Encoding, kilobitsPerSecond: Int = 128)
    }

    public let host: String
    public let webSocketPort: UInt16?
    public let audioPort: UInt16?
    /// Security of the WebSocket connection.
    public let security: Security
    public let audioSecurity: Security
    public let streaming: Streaming
    public let maximumPendingQueries: UInt64?
    public let allowUntrustedAudioCertificate: Bool

    /// Pass a hostname or bare IP address without a scheme, credentials, port or path.
    /// Omit a port for the server default. Audio uses the same encryption as commands unless
    /// overridden. Allowing an untrusted certificate weakens HTTPS for audio and artwork.
    /// The server hostname must still match. Transcoding accepts 1 through 9998 kbps.
    public init(
        host: String, webSocketPort: UInt16? = nil, audioPort: UInt16? = nil, security: Security = .tls,
        audioSecurity: Security? = nil, streaming: Streaming = .original,
        maximumPendingQueries: UInt64? = nil, allowUntrustedAudioCertificate: Bool = false
    ) throws {
        try validateCString(host)
        var address = in6_addr()
        guard !host.isEmpty, host.rangeOfCharacter(from: .whitespacesAndNewlines) == nil,
            host.rangeOfCharacter(from: CharacterSet(charactersIn: "/?#@[]\\%")) == nil,
            !host.contains(":") || inet_pton(AF_INET6, host, &address) == 1
        else {
            throw CoreError(MC_ERROR_INVALID_ARGUMENT, "Expected a hostname or IP address.")
        }
        guard webSocketPort != 0, audioPort != 0 else {
            throw CoreError(MC_ERROR_INVALID_ARGUMENT, "Omit a port to use its default.")
        }
        switch streaming {
        case .original: break
        case .whenUnrecognized(_, let rate), .transcode(_, let rate):
            guard (1...9998).contains(rate) else {
                throw CoreError(MC_ERROR_INVALID_ARGUMENT, "Expected a bitrate between 1 and 9998 kbps.")
            }
        }
        guard maximumPendingQueries != 0 else {
            throw CoreError(MC_ERROR_INVALID_ARGUMENT, "Omit the query limit to use its default.")
        }
        guard !allowUntrustedAudioCertificate || (audioSecurity ?? security) == .tls else {
            throw CoreError(MC_ERROR_INVALID_ARGUMENT, "Audio certificate settings require HTTPS.")
        }
        self.streaming = streaming
        self.audioSecurity = audioSecurity ?? security
        self.allowUntrustedAudioCertificate = allowUntrustedAudioCertificate
        self.maximumPendingQueries = maximumPendingQueries
        self.host = host
        self.webSocketPort = webSocketPort
        self.audioPort = audioPort
        self.security = security
    }
}

/// Connectivity of the remote session. Local libraries report connected.
public enum ConnectionState: Sendable, Equatable {
    case connected, connecting, disconnected, authenticationFailed, incompatibleVersion

    init(_ state: mc_remote_state) {
        self =
            switch state {
            case MC_REMOTE_CONNECTED: .connected
            case MC_REMOTE_CONNECTING: .connecting
            case MC_REMOTE_AUTHENTICATION_FAILED: .authenticationFailed
            case MC_REMOTE_INCOMPATIBLE_VERSION: .incompatibleVersion
            default: .disconnected
            }
    }
}
