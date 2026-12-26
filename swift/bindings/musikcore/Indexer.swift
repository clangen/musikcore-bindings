import musikcore_c
import Foundation

/// Activity of the local library indexer.
public enum IndexerState: Sendable {
    case idle, indexing, stopping, stopped
}

/// A local scan notification. Progress counts items processed so far.
public enum IndexEvent: Sendable, Equatable {
    case current(IndexerState)
    case started, progress(Int), finished, cancelled
}

extension Context {
    /// Choose which sources to revisit. A rebuild reads all metadata again.
    public enum Scan: Sendable { case local, all, rebuild }

    /// Read the current local scan state. Requires the indexer service.
    public func indexerState() throws -> IndexerState {
        var state = MC_INDEXER_IDLE
        try CoreError.check(mc_indexer_get_state(handle, &state))
        switch state {
        case MC_INDEXER_IDLE: return .idle
        case MC_INDEXER_INDEXING: return .indexing
        case MC_INDEXER_STOPPING: return .stopping
        case MC_INDEXER_STOPPED: return .stopped
        default: throw CoreError(MC_ERROR_UNSUPPORTED, "Unknown indexer state.")
        }
    }

    /// Receive the current state, then scan events in order. Subscribe before scheduling a scan
    /// to observe its completion. Each stream ends when cancelled or when the context is released.
    public func indexEvents() throws -> AsyncStream<IndexEvent> {
        try indexObservers.listen(initial: .current(indexerState()), bufferingPolicy: .unbounded) {
            data, listener in
            mc_indexer_register_listener(
                handle,
                { data, event in
                    guard let event else { return }
                    let change: IndexEvent
                    switch event.pointee.type {
                    case MC_INDEXER_STARTED: change = .started
                    case MC_INDEXER_PROGRESS: change = .progress(Int(event.pointee.payload.updates))
                    case MC_INDEXER_FINISHED: change = .finished
                    case MC_INDEXER_CANCELLED: change = .cancelled
                    default: return
                    }
                    let observers = Unmanaged<Observers<IndexEvent>>.fromOpaque(data!).takeUnretainedValue()
                    MainActor.assumeIsolated { observers.yield(change) }
                }, data, &listener)
        }
    }

    /// Configured local folders in indexer order.
    public func musicFolders() throws -> [URL] {
        var paths: [URL] = []
        try withUnsafeMutablePointer(to: &paths) { output in
            try CoreError.check(
                mc_indexer_read_paths(
                    handle,
                    { data, paths, count in
                        let values = UnsafeBufferPointer(start: paths, count: count)
                        data!.assumingMemoryBound(to: [URL].self).pointee = values.compactMap {
                            $0.map { URL(fileURLWithPath: String(cString: $0), isDirectory: true) }
                        }
                    }, output))
        }
        return paths
    }

    /// Include a local directory in subsequent scans.
    public func addMusicFolder(_ url: URL) throws {
        try CoreError.check(mc_indexer_add_path(handle, localPath(url)))
    }

    /// Exclude a directory from subsequent scans. Files on disk are left intact.
    public func removeMusicFolder(_ url: URL) throws {
        try CoreError.check(mc_indexer_remove_path(handle, localPath(url)))
    }

    /// Enqueue a scan. Observe `indexEvents()` for progress and completion.
    public func scheduleScan(_ scan: Scan = .local) throws {
        let mode: mc_indexer_scan =
            switch scan {
            case .local: MC_INDEXER_SCAN_LOCAL
            case .all: MC_INDEXER_SCAN_ALL
            case .rebuild: MC_INDEXER_REBUILD
            }
        try CoreError.check(mc_indexer_schedule(handle, mode))
    }

    /// Request cancellation of the active local scan. Completion is asynchronous.
    public func cancelScan() throws { try CoreError.check(mc_indexer_cancel(handle)) }
}
