import musikcore_c

/// A runtime diagnostic copied on the context dispatcher.
public struct LogEntry: Sendable, Equatable {
    /// Severity of a diagnostic.
    public enum Level: Sendable {
        case verbose, info, warning, error

        init(_ value: mc_log_level) {
            self =
                switch value {
                case MC_LOG_VERBOSE: .verbose
                case MC_LOG_WARNING: .warning
                case MC_LOG_ERROR: .error
                default: .info
                }
        }

        var native: mc_log_level {
            switch self {
            case .verbose: MC_LOG_VERBOSE
            case .info: MC_LOG_INFO
            case .warning: MC_LOG_WARNING
            case .error: MC_LOG_ERROR
            }
        }
    }

    public let level: Level
    public let tag: String
    public let message: String
}

extension Context {
    /// Send an application diagnostic to the runtime log. Avoid including credentials.
    public func log(_ message: String, level: LogEntry.Level = .info, tag: String = "app") throws {
        try validateCString(tag)
        try validateCString(message)
        try CoreError.check(mc_log_write(level.native, tag, message))
    }
}
