import musikcore_c
import Foundation

/// A pending Last.fm authorization. Open the URL, then pass this same value to
/// `completeLastFMLink(_:)` after the listener approves the request.
public struct LastFMLink: Sendable, CustomStringConvertible {
    public let url: URL
    fileprivate let token: String
    public var description: String { "LastFMLink" }
}

extension Context {
    /// Look up lyrics using the configured providers. Cancelling the task cancels the request.
    public func lyrics(artist: String, title: String) async throws -> String {
        try validateCString(artist)
        try validateCString(title)
        return try await request { data, id in
            mc_lyrics_find_async(
                handle, artist, title,
                { result, text, data in
                    Completion<String>.finish(data) {
                        try CoreError.check(result)
                        return copyString(text)
                    }
                }, data, &id)
        }
    }

    /// Start linking a Last.fm account. Treat the authorization URL as private.
    public func requestLastFMLink() async throws -> LastFMLink {
        try await request { data, id in
            mc_lastfm_request_link_async(
                handle,
                { result, token, url, data in
                    Completion<LastFMLink>.finish(data) {
                        try CoreError.check(result)
                        guard let url = URL(string: copyString(url)) else {
                            throw CoreError(MC_ERROR_IO, "Invalid authorization URL.")
                        }
                        return LastFMLink(url: url, token: copyString(token))
                    }
                }, data, &id)
        }
    }

    /// Store credentials for an approved link and return the account name.
    public func completeLastFMLink(_ link: LastFMLink) async throws -> String {
        try validateCString(link.token)
        return try await mutation { data, id in
            mc_lastfm_complete_link_async(
                handle, link.token,
                { result, account, data in
                    Completion<String>.finish(data) {
                        try CoreError.check(result)
                        return copyString(account)
                    }
                }, data, &id)
        }
    }

    /// The account linked in the current profile, or nil when unlinked.
    public func lastFMAccount() throws -> String? {
        var account: String?
        let result = withUnsafeMutablePointer(to: &account) { output in
            mc_lastfm_read_account(
                { status, name, data in
                    if status == MC_OK {
                        data!.assumingMemoryBound(to: String?.self).pointee = copyString(name)
                    }
                }, output)
        }
        if result == MC_ERROR_NOT_FOUND { return nil }
        try CoreError.check(result)
        return account
    }

    /// Remove stored Last.fm credentials. Safe to call when already unlinked.
    public func unlinkLastFM() throws { try CoreError.check(mc_lastfm_unlink()) }
}
