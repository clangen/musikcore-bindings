import musikcore_c
import Foundation

/* these callbacks are synchronous. copy each borrowed string before returning. */
func readStrings(_ read: (mc_locale_text_fn, UnsafeMutableRawPointer) -> mc_result) throws -> [String] {
    var values: [String] = []
    try withUnsafeMutablePointer(to: &values) { output in
        try CoreError.check(
            read(
                { data, text in
                    data!.assumingMemoryBound(to: [String].self).pointee.append(String(cString: text!))
                }, output))
    }
    return values
}

extension Context {
    /// A runtime directory selected by the native host.
    public enum Directory: Sendable {
        case application, home, data, plugins

        var native: mc_path_kind {
            switch self {
            case .application: MC_PATH_APPLICATION
            case .home: MC_PATH_HOME
            case .data: MC_PATH_DATA
            case .plugins: MC_PATH_PLUGINS
            }
        }
    }

    /// Resolve a directory using the current host's path configuration.
    public func directory(_ kind: Directory) throws -> URL {
        var path = ""
        try withUnsafeMutablePointer(to: &path) { output in
            try CoreError.check(
                mc_path_read(
                    kind.native,
                    { data, text in
                        data!.assumingMemoryBound(to: String.self).pointee = copyString(text)
                    }, output))
        }
        return URL(fileURLWithPath: path, isDirectory: true)
    }

    /// Load the process-wide musikcore translations from a local folder.
    public func loadLocales(from directory: URL) throws {
        try CoreError.check(mc_locale_load(localPath(directory)))
    }

    /// List the names of loaded locales.
    public func locales() throws -> [String] { try readStrings { mc_locale_list($0, $1) } }

    /// Read the current process-wide selection.
    public func selectedLocale() throws -> String {
        try readStrings { mc_locale_read_selected($0, $1) }.first ?? ""
    }

    /// Select a loaded locale by name. Unknown names throw a not-found error.
    public func selectLocale(_ name: String) throws {
        try validateCString(name)
        try CoreError.check(mc_locale_select(name))
    }

    /// Translate a key using the current locale, then the default. Unknown keys return themselves.
    public func translation(for key: String) throws -> String {
        try validateCString(key)
        return try readStrings { mc_locale_translate(key, $0, $1) }.first ?? key
    }

    /// Return nil when neither the selected nor the default locale has an integer for this key.
    public func localeInteger(for key: String) throws -> Int? {
        try validateCString(key)
        var value: Int32 = 0
        let status = mc_locale_read_integer(key, &value)
        if status == MC_ERROR_NOT_FOUND { return nil }
        try CoreError.check(status)
        return Int(value)
    }
}

func localPath(_ url: URL) throws -> String {
    guard url.isFileURL else { throw CoreError(MC_ERROR_INVALID_ARGUMENT, "Expected a local file URL.") }
    try validateCString(url.path)
    return url.path
}
