import musikcore_c
import Foundation

/// An installed plugin. A disabled plugin can be identified by its filename even when
/// no metadata is available. Enablement changes take effect at the next launch.
public struct Plugin: Identifiable, Sendable, Equatable {
    public var id: String { filename }
    public let filename: String
    public let name: String
    public let version: String
    public let isEnabled: Bool
    /// The native plugin ID, unavailable when discovery skipped this binary.
    public let identifier: String?

    fileprivate init(_ info: mc_plugin_info) {
        filename = String(cString: info.filename)
        name = String(cString: info.name)
        version = String(cString: info.version)
        isEnabled = info.enabled
        let value = String(cString: info.id)
        identifier = value.isEmpty ? nil : value
    }

    fileprivate func loadedID() throws -> String {
        guard let identifier else { throw CoreError(MC_ERROR_UNSUPPORTED, "Plugin is not loaded.") }
        return identifier
    }
}

/// Current plugin setting and the editing constraints declared by its plugin.
public struct PluginSetting: Identifiable, Sendable, Equatable {
    public var id: String { key }
    public let key: String
    public let value: SettingValue
    public let minimum: Double
    public let maximum: Double
    public let precision: Int
    public let choices: [String]
    public let allowsEmpty: Bool

    fileprivate init?(_ setting: mc_plugin_setting) {
        guard let value = SettingValue(setting.value) else { return nil }
        self.value = value
        key = String(cString: setting.key)
        minimum = setting.minimum
        maximum = setting.maximum
        precision = Int(setting.precision)
        choices = UnsafeBufferPointer(start: setting.choices, count: setting.choice_count).map(copyString)
        allowsEmpty = setting.allow_empty
    }
}

extension Context {
    /// List plugins discovered by this context, including disabled entries.
    public func plugins() throws -> [Plugin] {
        var result: [Plugin] = []
        try withUnsafeMutablePointer(to: &result) { output in
            try CoreError.check(
                mc_plugins_list(
                    handle,
                    { data, info in
                        data!.assumingMemoryBound(to: [Plugin].self).pointee.append(Plugin(info!.pointee))
                    }, output))
        }
        return result
    }

    /// Save a plugin's enablement for the next launch. Running instances are unaffected.
    public func setEnabled(_ enabled: Bool, for plugin: Plugin) throws {
        try CoreError.check(mc_plugin_set_enabled(handle, plugin.filename, enabled))
    }

    /// Read the schema and current values. A plugin without a schema reports unsupported.
    public func settings(for plugin: Plugin) throws -> [PluginSetting] {
        let id = try plugin.loadedID()
        var result: [PluginSetting?] = []
        try withUnsafeMutablePointer(to: &result) { output in
            try CoreError.check(
                mc_plugin_read_settings(
                    handle, id,
                    { data, setting in
                        data!.assumingMemoryBound(to: [PluginSetting?].self).pointee.append(
                            PluginSetting(setting!.pointee))
                    }, output))
        }
        return try result.map { setting in
            guard let setting else { throw CoreError(MC_ERROR_UNSUPPORTED, "Unknown plugin setting type.") }
            return setting
        }
    }

    /// Validate and save a group of changes together. Call `applySettings(for:)`
    /// to restart a live integration with the saved settings.
    public func saveSettings(_ values: [String: SettingValue], for plugin: Plugin) throws {
        let id = try plugin.loadedID()
        try withSettings(values) { entries in
            try CoreError.check(mc_plugin_write_settings(handle, id, entries.baseAddress, entries.count))
        }
    }

    /// Apply saved changes to a running integration. Saved values survive a failed restart.
    public func applySettings(for plugin: Plugin) throws {
        try CoreError.check(mc_plugin_apply_settings(handle, plugin.loadedID()))
    }
}
