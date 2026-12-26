import musikcore_c

/// A metadata key for projections, category browsing and selection rules.
/// Choose a built-in key or explicitly opt into a tag from the library.
public struct TrackField: Sendable, Hashable {
    /// The exact field name understood by the library.
    public let name: String

    init(_ name: String) { self.name = name }

    /// Use a library-specific key. Empty names and embedded NUL bytes are invalid.
    public static func custom(_ name: String) throws -> Self {
        guard !name.isEmpty else {
            throw CoreError(MC_ERROR_INVALID_ARGUMENT, "Expected a metadata field name.")
        }
        try validateCString(name)
        return Self(name)
    }

    public static let id = Self(MC_TRACK_FIELD_ID)
    public static let title = Self(MC_TRACK_FIELD_TITLE)
    public static let track = Self(MC_TRACK_FIELD_TRACK)
    public static let disc = Self(MC_TRACK_FIELD_DISC)
    public static let bpm = Self(MC_TRACK_FIELD_BPM)
    public static let duration = Self(MC_TRACK_FIELD_DURATION)
    public static let fileSize = Self(MC_TRACK_FIELD_FILESIZE)
    public static let filename = Self(MC_TRACK_FIELD_FILENAME)
    public static let fileTime = Self(MC_TRACK_FIELD_FILETIME)
    public static let thumbnailID = Self(MC_TRACK_FIELD_THUMBNAIL_ID)
    public static let visualGenreID = Self(MC_TRACK_FIELD_VISUAL_GENRE_ID)
    public static let visualArtistID = Self(MC_TRACK_FIELD_VISUAL_ARTIST_ID)
    public static let albumArtistID = Self(MC_TRACK_FIELD_ALBUM_ARTIST_ID)
    public static let albumID = Self(MC_TRACK_FIELD_ALBUM_ID)
    public static let pathID = Self(MC_TRACK_FIELD_PATH_ID)
    public static let sourceID = Self(MC_TRACK_FIELD_SOURCE_ID)
    public static let externalID = Self(MC_TRACK_FIELD_EXTERNAL_ID)
    public static let rating = Self(MC_TRACK_FIELD_RATING)
    public static let lyrics = Self(MC_TRACK_FIELD_LYRICS)
    public static let lastPlayed = Self(MC_TRACK_FIELD_LAST_PLAYED)
    public static let playCount = Self(MC_TRACK_FIELD_PLAY_COUNT)
    public static let dateAdded = Self(MC_TRACK_FIELD_DATE_ADDED)
    public static let dateUpdated = Self(MC_TRACK_FIELD_DATE_UPDATED)
    public static let album = Self(MC_TRACK_FIELD_ALBUM)
    public static let artist = Self(MC_TRACK_FIELD_ARTIST)
    public static let albumArtist = Self(MC_TRACK_FIELD_ALBUM_ARTIST)
    public static let genre = Self(MC_TRACK_FIELD_GENRE)
    public static let directory = Self(MC_TRACK_FIELD_DIRECTORY)
}

extension Array where Element == TrackField {
    /* the SDK borrows all keys at once. keep their bytes together until submission returns. */
    func withFieldNames<Result>(
        _ body: (UnsafeBufferPointer<UnsafePointer<CChar>?>) throws -> Result
    ) rethrows -> Result {
        var bytes = [CChar]()
        let offsets = map { field in
            let offset = bytes.count
            bytes.append(contentsOf: field.name.utf8CString)
            return offset
        }
        return try bytes.withUnsafeBufferPointer { buffer in
            let names = offsets.map { buffer.baseAddress?.advanced(by: $0) }
            return try names.withUnsafeBufferPointer(body)
        }
    }
}

/// A track rating in stars. Use `.unrated` to clear the rating.
public enum TrackRating: UInt32, Sendable, CaseIterable {
    case unrated, one, two, three, four, five
}

/// How to match track text or a category name.
public enum SearchMode: Sendable {
    case substring, regularExpression

    var native: mc_track_search_mode {
        switch self {
        case .substring: MC_TRACK_SEARCH_SUBSTRING
        case .regularExpression: MC_TRACK_SEARCH_REGEX
        }
    }
}

/// Ordering of a stable track list. Equal sort keys use the track ID as a tie-breaker.
public enum TrackSort: Sendable, Hashable, CaseIterable {
    case album, title, artist, genre, duration
    case dateAddedAscending, dateAddedDescending
    case dateUpdatedAscending, dateUpdatedDescending
    case lastPlayedAscending, lastPlayedDescending
    case ratingAscending, ratingDescending
    case playCountAscending, playCountDescending

    var native: mc_track_search_order {
        switch self {
        case .album: MC_TRACK_SEARCH_ALBUM
        case .title: MC_TRACK_SEARCH_TITLE
        case .artist: MC_TRACK_SEARCH_ARTIST
        case .genre: MC_TRACK_SEARCH_GENRE
        case .duration: MC_TRACK_SEARCH_DURATION
        case .dateAddedAscending: MC_TRACK_SEARCH_DATE_ADDED_ASC
        case .dateAddedDescending: MC_TRACK_SEARCH_DATE_ADDED_DESC
        case .dateUpdatedAscending: MC_TRACK_SEARCH_DATE_UPDATED_ASC
        case .dateUpdatedDescending: MC_TRACK_SEARCH_DATE_UPDATED_DESC
        case .lastPlayedAscending: MC_TRACK_SEARCH_LAST_PLAYED_ASC
        case .lastPlayedDescending: MC_TRACK_SEARCH_LAST_PLAYED_DESC
        case .ratingAscending: MC_TRACK_SEARCH_RATING_ASC
        case .ratingDescending: MC_TRACK_SEARCH_RATING_DESC
        case .playCountAscending: MC_TRACK_SEARCH_PLAY_COUNT_ASC
        case .playCountDescending: MC_TRACK_SEARCH_PLAY_COUNT_DESC
        }
    }

    init(_ order: mc_track_search_order) throws {
        guard let sort = Self.allCases.first(where: { $0.native == order }) else {
            throw CoreError(MC_ERROR_UNSUPPORTED, "Unrecognized track sort order.")
        }
        self = sort
    }
}
