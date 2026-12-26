import musikcore_c
import Foundation

/* a queue can mix independent libraries with overlapping numeric track IDs. rows from
a server's other libraries are display-only and must never acquire a local identity. */
@MainActor
func originatingLibrary(of ref: OpaquePointer?, in libraries: [Library]) throws -> Library? {
    guard let ref else { return nil }
    var source: OpaquePointer?
    defer { mc_library_destroy(&source) }
    try CoreError.check(mc_track_ref_get_library(ref, &source))
    return libraries.first { mc_library_is_same(source, $0.handle) }
}

@MainActor
func adoptReference(_ handle: OpaquePointer, in libraries: [Library]) throws -> TrackReference? {
    var ref: OpaquePointer? = handle
    defer { mc_track_ref_destroy(&ref) }
    guard let library = try originatingLibrary(of: handle, in: libraries) else { return nil }
    ref = nil
    return TrackReference(library: library, handle: handle)
}

/// An immutable queue order that keeps the playback service and its source libraries alive.
/// Edits target that same service. Fetch a new snapshot after an edit or a `staleSnapshot` error.
/// For server playback, observe `Playback.queueChanges` to confirm accepted edits.
@MainActor
public final class QueueSnapshot {
    /// One occurrence of a track in this snapshot. Duplicate tracks have different entry IDs.
    public struct Entry: Identifiable, Sendable, Equatable {
        public struct ID: Hashable, Sendable {
            fileprivate let snapshot: UUID
            fileprivate let index: Int
        }

        public let id: ID
        /// Zero-based position at capture time.
        public var index: Int { id.index }
        public let track: Track
    }

    private let id = UUID()
    private let playback: Playback
    private let libraries: [Library]
    private var queue: OpaquePointer?

    fileprivate init(_ playback: Playback) throws {
        self.playback = playback
        libraries = playback.libraries
        try CoreError.check(mc_playback_get_queue(playback.handle, &queue))
    }

    isolated deinit { mc_play_queue_destroy(&queue) }

    /// Number of entries, including duplicates and unavailable rows.
    public var count: Int { mc_play_queue_get_count(queue) }

    /// Version of the captured order within this playback session.
    public var revision: UInt64 { mc_play_queue_get_revision(queue) }

    /// Compare the captured order, including the originating service and destination.
    /// Position changes alone do not affect this test. Metadata can still change.
    public func hasSameEntries(as other: QueueSnapshot) -> Bool {
        mc_play_queue_same_entries(queue, other.queue)
    }

    /// Whether the queue was shuffled at capture time.
    public var isShuffled: Bool { mc_play_queue_is_shuffled(queue) }

    /// The retained row can remain selected after playback stops.
    public var retainedIndex: Int? {
        let index = mc_play_queue_get_retained_index(queue)
        return (0..<count).contains(index) ? index : nil
    }

    /// Zero-based position of the playing entry. Nil when stopped or playing outside the queue.
    public var currentIndex: Int? {
        let index = mc_play_queue_get_current_index(queue)
        return (0..<count).contains(index) ? index : nil
    }

    private func storage() throws -> ListStorage {
        var handle: OpaquePointer?
        try CoreError.check(mc_play_queue_get_tracks(queue, &handle))
        return ListStorage(handle!)
    }

    private func trackHandle(at row: Int, in storage: ListStorage) throws -> OpaquePointer? {
        var ref: OpaquePointer?
        let result = mc_track_list_get_ref(storage.handle, row, &ref)
        if result == MC_ERROR_NOT_FOUND { return nil }
        try CoreError.check(result)
        return ref
    }

    private func source(at row: Int, in storage: ListStorage) throws -> Library? {
        var ref = try trackHandle(at: row, in: storage)
        defer { mc_track_ref_destroy(&ref) }
        return try originatingLibrary(of: ref, in: libraries)
    }

    /// Resolve this occurrence's original library even in a mixed queue. Display-only rows return nil.
    public func reference(for entry: Entry) throws -> TrackReference? {
        guard let ref = try trackHandle(at: index(of: entry), in: storage()) else { return nil }
        return try adoptReference(ref, in: libraries)
    }

    /// Reuse a single library's queue as a track list, preserving duplicates. For mixed or
    /// unavailable sources use `read(offset:limit:fields:)` and `reference(for:)` instead.
    public func tracks() throws -> TrackList {
        if count == 0 { return try playback.library.tracks(withIDs: []) }
        let storage = try storage()
        guard let source = try source(at: 0, in: storage) else {
            throw CoreError(MC_ERROR_NOT_FOUND, "The queue's source library is unavailable.")
        }
        var size = 0
        guard mc_play_queue_get_ids(queue, &size) != nil, size == count else {
            throw CoreError(MC_ERROR_LIBRARY_MISMATCH, "These queue rows do not share a library.")
        }
        return TrackList(library: source, storage: storage)
    }

    /// IDs for a single library, in queue order. Mixed and display-only queues have no shared ID list.
    public var ids: [Track.ID]? {
        get throws {
            if count == 0 { return [] }
            var size = 0
            guard let ids = mc_play_queue_get_ids(queue, &size), size == count,
                let library = try source(at: 0, in: storage())
            else { return nil }
            return UnsafeBufferPointer(start: ids, count: size).map {
                Track.ID(libraryID: library.id, value: $0)
            }
        }
    }

    /// Read metadata in queue order. Offset and limit follow the same rules as `TrackList.read`.
    public func read(offset: Int = 0, limit: Int? = nil, fields: [TrackField] = Track.defaultFields)
        async throws -> [Entry]
    {
        guard (0...count).contains(offset), limit.map({ $0 > 0 }) ?? true else {
            throw CoreError(MC_ERROR_INVALID_ARGUMENT, "Invalid queue offset or page size.")
        }
        try Task.checkCancellation()
        if offset == count { return [] }
        let storage = try storage()
        let list = TrackList(library: playback.library, storage: storage)
        let tracks = try await list.read(
            offset: offset, limit: limit, fields: fields, context: playback.context
        ) { index in
            try source(at: index, in: storage)?.id
        }
        return tracks.enumerated().map { row, track in
            Entry(id: Entry.ID(snapshot: id, index: offset + row), track: track)
        }
    }

    private func index(of entry: Entry) throws -> Int {
        guard entry.id.snapshot == id else {
            throw CoreError(MC_ERROR_STALE_SNAPSHOT, "Use an entry read from this queue snapshot.")
        }
        return entry.index
    }

    /// Play this occurrence without replacing the queue.
    public func play(_ entry: Entry) throws {
        try CoreError.check(mc_playback_play_queue_entry(playback.handle, queue, index(of: entry)))
    }

    /// Move an occurrence to its new zero-based position.
    public func move(_ entry: Entry, to destination: Int) throws {
        guard (0..<count).contains(destination) else {
            throw CoreError(MC_ERROR_INVALID_ARGUMENT, "Position outside the queue.")
        }
        try CoreError.check(
            mc_playback_queue_move(playback.handle, queue, index(of: entry), destination))
    }

    /// Remove this occurrence, preserving any other copies in the queue.
    public func remove(_ entry: Entry) throws {
        try remove(at: index(of: entry))
    }

    /// Remove distinct occurrences. Local edits commit one by one and can fail after partial success.
    /// On a server, submit just one edit and wait for a fresh queue before sending another.
    public func remove(_ entries: [Entry]) throws {
        let positions = try entries.map(index(of:)).sorted(by: >)
        guard let last = positions.first else { return }
        guard Set(positions).count == positions.count else {
            throw CoreError(MC_ERROR_INVALID_ARGUMENT, "Select each queue occurrence only once.")
        }
        if positions.count > 1, try playback.status().isRemote {
            throw CoreError(MC_ERROR_UNSUPPORTED, "Remove one row at a time from a server queue.")
        }

        /* removing from the end preserves each earlier occurrence, including duplicates.
        the first edit checks the caller's snapshot. each subsequent edit needs a fresh one. */
        try remove(at: last)
        for (offset, row) in positions.dropFirst().enumerated() {
            let current = try playback.queue()
            guard current.count == count - offset - 1 else {
                throw CoreError(MC_ERROR_STALE_SNAPSHOT, "The queue changed during removal.")
            }
            try current.remove(at: row)
        }
    }

    private func remove(at row: Int) throws {
        try CoreError.check(mc_playback_queue_remove(playback.handle, queue, row))
        if count == 1 { playback.releaseQueueSources() }
    }
}

extension Playback {
    /// Capture the current order. The server may still be sending its first queue when playback connects.
    public func queue() throws -> QueueSnapshot {
        try QueueSnapshot(self)
    }

    /// Where to insert an ordered selection of tracks.
    public enum Placement: Sendable {
        case beginning, next, end

        fileprivate var action: mc_playback_track_action {
            switch self {
            case .beginning: MC_PLAYBACK_TRACK_PREPEND
            case .next: MC_PLAYBACK_TRACK_PLAY_NEXT
            case .end: MC_PLAYBACK_TRACK_APPEND
            }
        }
    }

    /// Queue a single track without changing the current selection.
    public func enqueue(_ track: TrackReference, at placement: Placement = .end) throws {
        try CoreError.check(mc_playback_use_track(handle, track.handle, placement.action))
        retainSource(track.library)
    }

    /// Queue a selection without changing the playing track. Local queues can mix libraries.
    /// The service retains source libraries until the queue is replaced or cleared. An active track
    /// can keep its source longer. Server playback accepts only tracks from the destination's library.
    public func enqueue(_ tracks: TrackList, at placement: Placement = .end) throws {
        try CoreError.check(mc_playback_insert_result(handle, tracks.handle, placement.action))
        if tracks.count > 0 { retainSource(tracks.library) }
    }

    /// Replace all entries without starting playback. An omitted active track continues outside the queue.
    /// When the active track occurs more than once, pass the zero-based index of the preferred occurrence.
    public func replaceQueue(with tracks: TrackList, retainingAt index: Int? = nil) throws {
        if let index {
            guard (0..<tracks.count).contains(index) else {
                throw CoreError(MC_ERROR_INVALID_ARGUMENT, "Position outside the replacement list.")
            }
            try CoreError.check(mc_playback_hot_swap_queue(handle, tracks.handle, index))
        } else {
            try CoreError.check(mc_playback_replace_queue(handle, tracks.handle))
        }
        releaseQueueSources()
        if tracks.count > 0 { retainSource(tracks.library) }
    }

    /// Remove all entries from the queue.
    public func clearQueue() throws {
        try CoreError.check(mc_playback_queue_clear(handle))
        releaseQueueSources()
    }
}
