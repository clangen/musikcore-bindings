import musikcore_c
import Foundation

/// A scalar in a settings store or a plugin configuration.
public enum SettingValue: Sendable, Equatable {
    case boolean(Bool)
    case integer(Int32)
    case number(Double)
    case text(String)

    init?(_ value: mc_setting_value) {
        switch value.type {
        case MC_SETTING_BOOLEAN: self = .boolean(value.data.boolean)
        case MC_SETTING_INTEGER: self = .integer(value.data.integer)
        case MC_SETTING_NUMBER: self = .number(value.data.number)
        case MC_SETTING_TEXT: self = .text(copyString(value.data.text))
        default: return nil
        }
    }

    fileprivate func native(text: UnsafePointer<CChar>?) throws -> mc_setting_value {
        var value = mc_setting_value()
        switch self {
        case .boolean(let flag):
            value.type = MC_SETTING_BOOLEAN
            value.data.boolean = flag
        case .integer(let integer):
            value.type = MC_SETTING_INTEGER
            value.data.integer = integer
        case .number(let number):
            guard number.isFinite else {
                throw CoreError(MC_ERROR_INVALID_ARGUMENT, "Settings require finite numbers.")
            }
            value.type = MC_SETTING_NUMBER
            value.data.number = number
        case .text(let string):
            value.type = MC_SETTING_TEXT
            value.data.text = mc_string_view(data: text, length: string.utf8.count)
        }
        return value
    }
}

/// A key paired with its value type. Define once and use for both reading and writing.
/// For example, `let showArtwork = try SettingKey<Bool>("show_artwork")`.
public struct SettingKey<Value: Sendable>: Sendable {
    public let name: String
    fileprivate let encode: @Sendable (Value) -> SettingValue
    fileprivate let decode: @Sendable (SettingValue) -> Value?

    private init(
        _ name: String, encode: @escaping @Sendable (Value) -> SettingValue,
        decode: @escaping @Sendable (SettingValue) -> Value?
    ) throws {
        try validateSettingKey(name)
        self.name = name
        self.encode = encode
        self.decode = decode
    }

    public init(_ name: String) throws where Value == Bool {
        try self.init(name, encode: SettingValue.boolean) {
            if case .boolean(let v) = $0 { return v }
            return nil
        }
    }

    public init(_ name: String) throws where Value == Int32 {
        try self.init(name, encode: SettingValue.integer) {
            if case .integer(let v) = $0 { return v }
            return nil
        }
    }

    public init(_ name: String) throws where Value == Double {
        try self.init(name, encode: SettingValue.number) {
            if case .number(let v) = $0 { return v }
            return nil
        }
    }

    public init(_ name: String) throws where Value == String {
        try self.init(name, encode: SettingValue.text) {
            if case .text(let v) = $0 { return v }
            return nil
        }
    }
}

private func validateSettingKey(_ key: String) throws {
    try validateCString(key)
    guard !key.isEmpty else {
        throw CoreError(MC_ERROR_INVALID_ARGUMENT, "A setting key cannot be empty.")
    }
}

/* the SDK borrows keys and text until the whole batch has been copied. use one
buffer so adding more entries cannot invalidate pointers to earlier entries. */
func withSettings<Result>(
    _ values: [String: SettingValue],
    _ body: (UnsafeBufferPointer<mc_setting_entry>) throws -> Result
) throws -> Result {
    var bytes: [CChar] = []
    let offsets = try values.map { key, value in
        try validateSettingKey(key)
        let start = bytes.count
        bytes.append(contentsOf: key.utf8CString)
        let text = bytes.count
        if case .text(let string) = value {
            bytes.append(contentsOf: string.utf8CString)
        }
        return (start, text, value)
    }
    return try bytes.withUnsafeBufferPointer { buffer in
        let entries = try offsets.map { start, text, value in
            mc_setting_entry(
                key: buffer.baseAddress?.advanced(by: start),
                value: try value.native(text: buffer.baseAddress?.advanced(by: text)))
        }
        return try entries.withUnsafeBufferPointer(body)
    }
}

/// Shared preferences. Writes change the in-memory store. Call `save()` to persist them.
@MainActor
public final class SettingsStore {
    /// Use an app-specific name to keep a frontend's preferences separate from core settings.
    public enum Scope: Sendable {
        case application, session
        /// Use 1–96 lowercase letters, digits, dots, underscores or hyphens.
        /// Begin and end with a letter or digit. Reserved device names are rejected.
        case named(String)
    }

    private var store: OpaquePointer?

    /// Open an existing store or create an empty one. Concurrent handles share edits.
    public init(_ scope: Scope) throws {
        switch scope {
        case .application: try CoreError.check(mc_settings_open(MC_SETTINGS_APPLICATION, &store))
        case .session: try CoreError.check(mc_settings_open(MC_SETTINGS_SESSION, &store))
        case .named(let name):
            try validateCString(name)
            try CoreError.check(mc_settings_open_named(name, &store))
        }
    }

    isolated deinit { mc_settings_close(&store) }

    /// Missing keys, incompatible values and empty strings return the supplied fallback.
    public func value<T>(for key: SettingKey<T>, default fallback: T) throws -> T {
        let value = try customValue(for: key.name, default: key.encode(fallback))
        guard let decoded = key.decode(value) else {
            throw CoreError(MC_ERROR_UNSUPPORTED, "Unexpected setting type.")
        }
        return decoded
    }

    /// Update one typed preference in memory.
    public func set<T>(_ value: T, for key: SettingKey<T>) throws {
        try setCustomValues([key.name: key.encode(value)])
    }

    /// Read a dynamically named preference using the fallback to select the expected type.
    public func customValue(for key: String, default fallback: SettingValue) throws -> SettingValue {
        try withSettings([key: fallback]) { entries in
            var input = entries[0].value
            var output: SettingValue?
            try withUnsafeMutablePointer(to: &output) { pointer in
                try CoreError.check(
                    mc_settings_store_read(
                        store, entries[0].key, &input,
                        { data, value in
                            data!.assumingMemoryBound(to: SettingValue?.self).pointee = SettingValue(
                                value!.pointee)
                        }, pointer))
            }
            guard let output else { throw CoreError(MC_ERROR_UNSUPPORTED, "Unknown setting type.") }
            return output
        }
    }

    /// Update several keys together. Invalid entries leave all keys unchanged.
    public func setCustomValues(_ values: [String: SettingValue]) throws {
        try withSettings(values) { entries in
            try CoreError.check(mc_settings_store_write(store, entries.baseAddress, entries.count))
        }
    }

    /// Take a snapshot of the keys in this store.
    public func keys() throws -> [String] {
        try readStrings { read, data in mc_settings_store_list_keys(store, read, data) }
    }

    /// Write pending changes to disk. Throws if the write fails.
    public func save() throws { try CoreError.check(mc_settings_store_save(store)) }
}
