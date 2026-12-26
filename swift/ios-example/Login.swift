import Foundation
import Security
import musikcore

struct Login: Codable {
    var host: String
    var password: String
    var port: UInt16?
    var audioPort: UInt16?

    /* the original Keychain entry only stored a host and password and used plaintext. */
    var tls: Bool?
    var remoteControl: Bool?

    func configuration() throws -> ServerConfiguration {
        try ServerConfiguration(
            host: host, webSocketPort: port, audioPort: audioPort,
            security: tls == true ? .tls : .plaintext)
    }

    private static var item: [String: Any] {
        [
            kSecClass as String: kSecClassGenericPassword,
            kSecAttrService as String: "musikcoreDemo",
            kSecAttrAccount as String: "server",
        ]
    }

    static func load() throws -> Login? {
        let environment = ProcessInfo.processInfo.environment
        if let host = environment["MUSIKCORE_HOST"] {
            return Login(
                host: host, password: environment["MUSIKCORE_PASSWORD"] ?? "",
                port: environment["MUSIKCORE_PORT"].flatMap(UInt16.init),
                audioPort: environment["MUSIKCORE_AUDIO_PORT"].flatMap(UInt16.init),
                tls: environment["MUSIKCORE_TLS"] == "1",
                remoteControl: environment["MUSIKCORE_REMOTE"] == "1")
        }

        var query = item
        query[kSecReturnData as String] = true
        var result: CFTypeRef?
        let status = SecItemCopyMatching(query as CFDictionary, &result)
        if status == errSecItemNotFound { return nil }
        guard status == errSecSuccess, let data = result as? Data else {
            throw NSError(domain: NSOSStatusErrorDomain, code: Int(status))
        }
        return try JSONDecoder().decode(Login.self, from: data)
    }

    func save() throws {
        let values: [String: Any] = [
            kSecAttrAccessible as String: kSecAttrAccessibleWhenUnlockedThisDeviceOnly,
            kSecValueData as String: try JSONEncoder().encode(self),
        ]
        let item = Self.item
        var status = SecItemUpdate(item as CFDictionary, values as CFDictionary)
        if status == errSecItemNotFound {
            status = SecItemAdd(item.merging(values) { _, new in new } as CFDictionary, nil)
        }
        if status != errSecSuccess {
            throw NSError(domain: NSOSStatusErrorDomain, code: Int(status))
        }
    }

    static func forget() throws {
        let status = SecItemDelete(item as CFDictionary)
        if status != errSecSuccess && status != errSecItemNotFound {
            throw NSError(domain: NSOSStatusErrorDomain, code: Int(status))
        }
    }
}
