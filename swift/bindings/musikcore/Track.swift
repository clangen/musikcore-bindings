import musikcore_c
import Foundation

/// A library-scoped key for encoded cover artwork.
public struct ArtworkID: Hashable, Sendable {
    public let libraryID: Library.ID
    let value: Int64

    init?(libraryID: Library.ID, value: Int64) {
        guard value > 0 else { return nil }
        self.libraryID = libraryID
        self.value = value
    }
}

/// ReplayGain tags. Missing values are nil. Gains are in decibels and peaks are linear amplitudes.
public struct ReplayGainValues: Sendable, Equatable {
    public let trackGainDB: Float?
    public let albumGainDB: Float?
    public let trackPeak: Float?
    public let albumPeak: Float?

    init(_ values: mc_replay_gain_values) {
        trackGainDB = values.track_gain.present ? values.track_gain.value : nil
        albumGainDB = values.album_gain.present ? values.album_gain.value : nil
        trackPeak = values.track_peak.present ? values.track_peak.value : nil
        albumPeak = values.album_peak.present ? values.album_peak.value : nil
    }
}

/// Copied metadata, usable after releasing the result and its library.
public struct Track: Sendable, Equatable {
    /// Identity of a track in one open library. Repeated playlist occurrences share this ID.
    public struct ID: Hashable, Sendable {
        public let libraryID: Library.ID
        let value: Int64
    }

    /// The projection used when a read omits its field list.
    public static let defaultFields: [TrackField] = [.title, .artist, .album, .thumbnailID]

    /// Display-only rows from another server library have no usable ID.
    public let id: ID?
    /// Requested keys in order, including those for which this track has no values.
    public let fields: [TrackField]
    private let metadata: [[String]]
    /// Stored gain and peak tags, when available.
    public let replayGain: ReplayGainValues?

    /// All values for a field, in order. An unrequested field returns nil, a missing tag returns
    /// an empty array, and a tag with an empty value returns an array containing an empty string.
    public func values(for field: TrackField) -> [String]? {
        fields.firstIndex(of: field).map { metadata[$0] }
    }

    /// The first value of a field. Returns nil when the field is missing or was not requested.
    public subscript(field: TrackField) -> String? { values(for: field)?.first }

    /// Display text. Missing or unrequested fields are represented by an empty string.
    public var title: String { self[.title] ?? "" }
    public var artist: String { self[.artist] ?? "" }
    public var album: String { self[.album] ?? "" }

    /// A usable cover key when the projection includes `.thumbnailID`.
    public var artworkID: ArtworkID? {
        guard let id, let text = self[.thumbnailID], let value = Int64(text) else { return nil }
        return ArtworkID(libraryID: id.libraryID, value: value)
    }

    /// The track's rating when available in the projection, including `.unrated`.
    public var rating: TrackRating? {
        guard let text = self[.rating], let value = UInt32(text) else { return nil }
        return TrackRating(rawValue: value)
    }

    /// Track length in the projection, if known.
    public var duration: Duration? {
        guard let text = self[.duration], let seconds = Int64(text), seconds > 0 else { return nil }
        return .seconds(seconds)
    }

    fileprivate static func fields(in page: OpaquePointer) -> [TrackField] {
        (0..<mc_track_page_get_field_count(page)).map {
            TrackField(copyString(mc_track_page_get_field_name(page, $0)))
        }
    }

    init(page: OpaquePointer, row: Int, libraryID: Library.ID?) {
        self.init(page: page, row: row, fields: Self.fields(in: page), libraryID: libraryID)
    }

    fileprivate init(page: OpaquePointer, row: Int, fields: [TrackField], libraryID: Library.ID?) {
        let value = mc_track_page_get_id(page, row)
        id = value > 0 ? libraryID.map { ID(libraryID: $0, value: value) } : nil
        self.fields = fields
        metadata = fields.indices.map { field in
            (0..<mc_track_page_get_value_count(page, row, field)).map {
                copyString(mc_track_page_get_string_at(page, row, field, $0))
            }
        }
        var gain = mc_swift_replay_gain_values()
        replayGain = mc_track_page_get_replay_gain(page, row, &gain) == MC_OK ? ReplayGainValues(gain) : nil
    }
}

/// One copied page of tracks and the total number of matches at query time.
public struct TrackPage: Sendable, Equatable {
    public let fields: [TrackField]
    public let tracks: [Track]
    public let total: Int
}

extension Library {
    /// Read encoded cover bytes from the track's library. Returns nil for missing artwork.
    /// A track from a different open library throws `CoreError.Reason.libraryMismatch`.
    public func artwork(for track: Track) async throws -> Data? {
        try Task.checkCancellation()
        guard let id = track.id else { return nil }
        try requireLibrary(id.libraryID)
        guard let key = track.artworkID else { return nil }
        return try await artwork(for: key)
    }

    /// Read a cover identified by an album or track. Returns nil when it is missing.
    public func artwork(for key: ArtworkID) async throws -> Data? {
        try requireLibrary(key.libraryID)
        defer { withExtendedLifetime(self) {} }
        return try await context.request { data, request in
            mc_library_read_thumbnail_async(
                context.handle, handle, key.value,
                { result, bytes, error, data in
                    Completion<Data?>.finish(data) {
                        if result == MC_ERROR_NOT_FOUND { return nil }
                        try CoreError.check(result, error)
                        guard let start = bytes.data, bytes.length > 0 else { return nil }
                        return Data(bytes: start, count: bytes.length)
                    }
                }, data, &request)
        }
    }

    /// Assemble a list in the supplied order, preserving repeated IDs. Each ID must belong to this library.
    public func tracks(withIDs ids: [Track.ID]) throws -> TrackList {
        let values = try ids.map { id in
            try requireLibrary(id.libraryID)
            return id.value
        }
        var list: OpaquePointer?
        try CoreError.check(mc_library_make_track_list(handle, values, values.count, &list))
        return TrackList(library: self, storage: ListStorage(list!))
    }
}

/* retain the native page through continuation delivery so mixed-library queue rows can
resolve their identities on the main actor before the copied metadata leaves the binding. */
@MainActor
final class PageStorage {
    private var page: OpaquePointer?

    init(_ handle: OpaquePointer) { page = handle }

    isolated deinit { mc_track_page_destroy(&page) }

    static var completion: mc_track_query_completion_fn {
        { result, page, error, data in
            Completion<PageStorage>.finish(data) {
                try CoreError.check(result, error)
                return PageStorage(page!)
            }
        }
    }

    func copy(libraryID: (Int) throws -> Library.ID?) rethrows -> TrackPage {
        let fields = Track.fields(in: page!)
        let rows = try (0..<mc_track_page_get_count(page)).map { row in
            Track(page: page!, row: row, fields: fields, libraryID: try libraryID(row))
        }
        return TrackPage(fields: fields, tracks: rows, total: mc_track_page_get_total(page))
    }
}

@MainActor
final class ListStorage {
    private var list: OpaquePointer?
    var handle: OpaquePointer { list! }
    init(_ handle: OpaquePointer) { list = handle }
    isolated deinit { mc_track_list_destroy(&list) }

    static var completion: mc_track_search_completion_fn {
        { result, list, error, data in
            Completion<ListStorage>.finish(data) {
                try CoreError.check(result, error)
                return ListStorage(list!)
            }
        }
    }
}

/// A stable selection of tracks. Read metadata in pages, or play the entire result.
@MainActor
public final class TrackList {
    /// A saved manual playlist occurrence. Replacing the playlist creates new entry IDs.
    public struct PlaylistEntryID: Sendable, Hashable {
        public let libraryID: Library.ID
        fileprivate let value: Int64
    }

    /// The originating library remains open as long as this list is alive.
    public let library: Library
    private let storage: ListStorage
    var handle: OpaquePointer { storage.handle }

    init(library: Library, storage: ListStorage) {
        self.library = library
        self.storage = storage
    }

    /// Total number of tracks across all pages, including duplicates.
    public var count: Int { mc_track_list_get_count(handle) }

    private func checkRow(_ index: Int) throws {
        guard (0..<count).contains(index) else {
            throw CoreError(MC_ERROR_INVALID_ARGUMENT, "Position outside the track list.")
        }
    }

    /// Obtain an ID without reading metadata or contacting the library.
    public func id(at index: Int) throws -> Track.ID {
        try checkRow(index)
        let value = mc_track_list_get_id(handle, index)
        guard value > 0 else { throw CoreError(MC_ERROR_NOT_FOUND, "Unavailable track identity.") }
        return Track.ID(libraryID: library.id, value: value)
    }

    /// All track identities in list order, including repeated tracks.
    public var ids: [Track.ID] {
        get throws { try (0..<count).map(id(at:)) }
    }

    /// Returns nil for lists without manual playlist entry IDs, including older servers.
    public func playlistEntryID(at index: Int) throws -> PlaylistEntryID? {
        try checkRow(index)
        let value = mc_track_list_get_playlist_track_id(handle, index)
        return value == 0 ? nil : PlaylistEntryID(libraryID: library.id, value: value)
    }

    /// Whether a grouped sort starts an album at this position.
    public func startsAlbum(at index: Int) throws -> Bool {
        try checkRow(index)
        return mc_track_list_starts_album(handle, index)
    }

    /// Length of the album group starting here, or zero at other positions.
    public func albumDuration(at index: Int) throws -> Duration {
        try checkRow(index)
        return .seconds(mc_track_list_get_album_duration(handle, index))
    }

    /// Make a new list from one or more positions. Preserves order and duplicates.
    /// Album grouping and playlist entry IDs belong to the original list only.
    public func copy(rows: [Int]) throws -> TrackList {
        guard !rows.isEmpty else { throw CoreError(MC_ERROR_INVALID_ARGUMENT, "Select at least one row.") }
        try rows.forEach(checkRow)
        var list: OpaquePointer?
        try CoreError.check(mc_track_list_copy_rows(handle, rows, rows.count, &list))
        return TrackList(library: library, storage: ListStorage(list!))
    }

    /// Retain the identity and library for one track, independently of the list.
    public func reference(at index: Int) throws -> TrackReference {
        try checkRow(index)
        var reference: OpaquePointer?
        try CoreError.check(mc_track_list_get_ref(handle, index, &reference))
        return TrackReference(library: library, handle: reference!)
    }

    /// Read the last cached metadata without disk or network I/O. Entries can be stale or evicted.
    /// A miss for the track or any requested field returns nil.
    public func cachedTrack(at index: Int, fields: [TrackField] = Track.defaultFields) throws -> Track? {
        try checkRow(index)
        guard fields.count <= MC_TRACK_QUERY_MAX_FIELDS else {
            throw CoreError(MC_ERROR_REQUEST_TOO_LARGE, "Too many metadata fields for a cache lookup.")
        }
        var page: OpaquePointer?
        defer { mc_track_page_destroy(&page) }
        let result = fields.withFieldNames {
            mc_track_list_get_cached_track(handle, index, $0.baseAddress, $0.count, &page)
        }
        if result == MC_ERROR_NOT_FOUND { return nil }
        try CoreError.check(result)
        return Track(page: page!, row: 0, libraryID: library.id)
    }

    /// Read from a zero-based offset, using the context's default page size when the limit is omitted.
    /// Reading at the end returns an empty page.
    /// A removed track retains its ID. Passing an empty field list requests only the title.
    public func read(offset: Int = 0, limit: Int? = nil, fields: [TrackField] = Track.defaultFields)
        async throws -> [Track]
    {
        try await read(offset: offset, limit: limit, fields: fields) { _ in library.id }
    }

    func read(
        offset: Int, limit: Int?, fields: [TrackField] = Track.defaultFields,
        context: Context? = nil, libraryID: (Int) throws -> Library.ID?
    ) async throws -> [Track] {
        guard (0...count).contains(offset), limit.map({ $0 > 0 }) ?? true else {
            throw CoreError(MC_ERROR_INVALID_ARGUMENT, "Invalid track offset or page size.")
        }
        try Task.checkCancellation()
        if offset == count { return [] }
        defer { withExtendedLifetime(library) {} }
        let context = context ?? library.context
        let page: PageStorage = try await context.request { data, id in
            fields.withFieldNames { names in
                var range = mc_track_range(
                    offset: offset, limit: limit ?? 0, fields: names.baseAddress, field_count: names.count)
                return mc_track_list_read_async(
                    context.handle, handle, &range, PageStorage.completion, data, &id)
            }
        }
        return try page.copy { row in try libraryID(offset + row) }.tracks
    }
}

/// A live track identity. It keeps its originating library open and resolves fresh metadata on each read.
@MainActor
public final class TrackReference {
    public let library: Library
    public let id: Track.ID
    private var reference: OpaquePointer?
    var handle: OpaquePointer { reference! }

    init(library: Library, handle: OpaquePointer) {
        self.library = library
        reference = handle
        id = Track.ID(libraryID: library.id, value: mc_track_ref_get_id(handle))
    }

    isolated deinit { mc_track_ref_destroy(&reference) }

    /// Read current values. A missing or hidden track throws `CoreError.Reason.notFound`.
    public func read(fields: [TrackField] = Track.defaultFields) async throws -> Track {
        defer { withExtendedLifetime(library) {} }
        let page: PageStorage = try await library.context.request { data, request in
            fields.withFieldNames { names in
                mc_track_ref_read_async(
                    library.context.handle, handle, names.baseAddress, names.count,
                    PageStorage.completion, data, &request)
            }
        }
        guard let track = page.copy(libraryID: { _ in library.id }).tracks.first else {
            throw CoreError(MC_ERROR_NOT_FOUND, "Track unavailable.")
        }
        return track
    }

    /// Write a star rating or clear it with `.unrated`. Once submitted the terminal result determines
    /// whether the write completed, even when the calling task is cancelled.
    public func setRating(_ rating: TrackRating) async throws {
        defer { withExtendedLifetime(library) {} }
        try await library.context.mutation { data, request in
            mc_track_set_rating_async(
                library.context.handle, handle, rating.rawValue,
                { result, error, data in
                    Completion<Void>.finish(data) { try CoreError.check(result, error) }
                }, data, &request)
        } as Void
    }
}
