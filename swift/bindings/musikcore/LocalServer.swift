import musikcore_c

/// Configuration of the local server plugin, when installed. Keep its password private.
/// Use `ServerConfiguration` to connect to another host instead.
public struct LocalServerConfiguration: Sendable, Equatable, CustomStringConvertible {
    public var metadataEnabled = false
    public var audioEnabled = false
    public var metadataPort: UInt16 = 7905
    public var audioPort: UInt16 = 7906
    public var useIPv6 = false
    public var synchronousTranscoding = false
    /// Maximum cached transcodes. Zero disables caching.
    public var cacheCount: Int32 = 50
    /// Maximum simultaneous transcodes. Zero disables transcoding.
    public var activeTranscodeLimit: Int32 = 4
    public var password = ""

    /// Begin with both listeners disabled.
    public init() {}

    public var description: String { "LocalServerConfiguration(\(metadataPort), \(audioPort))" }

    fileprivate init(_ settings: [PluginSetting]) throws {
        let values = Dictionary(uniqueKeysWithValues: settings.map { ($0.key, $0.value) })
        guard case .boolean(let metadata) = values["websocket_server_enabled"],
            case .boolean(let audio) = values["http_server_enabled"],
            case .integer(let ws) = values["websocket_server_port"], let metadataPort = UInt16(exactly: ws),
            case .integer(let http) = values["http_server_port"], let audioPort = UInt16(exactly: http),
            case .boolean(let ipv6) = values["use_ipv6"],
            case .boolean(let sync) = values["transcoder_synchronous"],
            case .integer(let count) = values["transcoder_cache_count"],
            case .integer(let limit) = values["transcoder_max_active_count"],
            case .text(let password) = values["password"]
        else { throw CoreError(MC_ERROR_UNSUPPORTED, "Incompatible server plugin settings.") }
        self.metadataEnabled = metadata
        self.audioEnabled = audio
        self.metadataPort = metadataPort
        self.audioPort = audioPort
        self.useIPv6 = ipv6
        self.synchronousTranscoding = sync
        self.cacheCount = count
        self.activeTranscodeLimit = limit
        self.password = password
    }

    fileprivate var settings: [String: SettingValue] {
        [
            "websocket_server_enabled": .boolean(metadataEnabled),
            "http_server_enabled": .boolean(audioEnabled),
            "websocket_server_port": .integer(Int32(metadataPort)),
            "http_server_port": .integer(Int32(audioPort)),
            "use_ipv6": .boolean(useIPv6),
            "transcoder_synchronous": .boolean(synchronousTranscoding),
            "transcoder_cache_count": .integer(cacheCount),
            "transcoder_max_active_count": .integer(activeTranscodeLimit),
            "password": .text(password),
        ]
    }
}

extension Context {
    private func serverPlugin() throws -> Plugin {
        guard
            let plugin = try plugins().first(where: {
                $0.identifier == "9fc897a3-dfd5-4524-a0fc-b02f46aea4a9"
            })
        else {
            throw CoreError(MC_ERROR_NOT_FOUND, "Local server plugin is unavailable.")
        }
        return plugin
    }

    /// Read the local plugin's configuration, including the password. Throws if unavailable.
    public func localServerConfiguration() throws -> LocalServerConfiguration {
        try LocalServerConfiguration(settings(for: serverPlugin()))
    }

    /// Validate and persist the listener configuration, then restart the local server.
    /// A restart failure leaves the new configuration saved.
    public func configureLocalServer(_ configuration: LocalServerConfiguration) throws {
        let plugin = try serverPlugin()
        try saveSettings(configuration.settings, for: plugin)
        try applySettings(for: plugin)
    }
}
