import musikcore_c

/// A source available for browsing or playlist ownership, including sources without tracks.
public struct LibrarySource: Identifiable, Sendable, Equatable {
    public struct ID: Hashable, Sendable {
        public let libraryID: Library.ID
        let value: Int32

        /// Ordinary files use the library's built-in source.
        public var isFiles: Bool { value == 0 }
    }

    public let id: ID
    public let label: String
}

extension Library {
    /// Restrict subsequent browsing. An empty selection matches nothing.
    public enum Scope: Sendable, Equatable {
        /// Include every source, including newly added ones.
        case all
        /// Include only tracks from the listed sources.
        case only(Set<LibrarySource.ID>)
    }

    /// List every available source independently of the current scope.
    public func sources() async throws -> [LibrarySource] {
        let rows: [(Int32, String)] = try await context.request { data, request in
            mc_library_list_sources_async(
                context.handle, handle,
                { result, entries, count, error, data in
                    Completion<[(Int32, String)]>.finish(data) {
                        try CoreError.check(result, error)
                        return UnsafeBufferPointer(start: entries, count: count).map {
                            ($0.id, copyString($0.label))
                        }
                    }
                }, data, &request)
        }
        return rows.map { LibrarySource(id: .init(libraryID: id, value: $0.0), label: $0.1) }
    }

    /// Read a copy of the current browsing filter.
    public func scope() throws -> Scope {
        var snapshot: OpaquePointer?
        defer { mc_library_scope_destroy(&snapshot) }
        try CoreError.check(mc_library_get_scope(handle, &snapshot))
        guard let filter = mc_library_scope_read(snapshot)?.pointee.sources?.pointee else { return .all }
        let values = UnsafeBufferPointer(start: filter.ids, count: filter.count)
        return .only(Set(values.map { .init(libraryID: id, value: $0) }))
    }

    /// Replace the source filter for this library and its aliases. Existing track lists keep their
    /// contents. Pending reads that have not begun delivery are cancelled when the filter changes.
    public func setScope(_ scope: Scope) throws {
        switch scope {
        case .all:
            try CoreError.check(mc_library_clear_scope(handle))
        case .only(let sources):
            guard sources.count <= MC_LIBRARY_SCOPE_MAX_SOURCES else {
                throw CoreError(MC_ERROR_REQUEST_TOO_LARGE, "Too many library sources.")
            }
            let ids = try sources.map { source in
                try requireLibrary(source.libraryID)
                return source.value
            }
            try ids.withUnsafeBufferPointer { buffer in
                var filter = mc_library_source_filter(ids: buffer.baseAddress, count: buffer.count)
                try withUnsafePointer(to: &filter) { pointer in
                    var scope = mc_swift_library_scope()
                    scope.sources = pointer
                    try CoreError.check(mc_library_set_scope(handle, &scope))
                }
            }
        }
    }

    /// Each stream starts with a snapshot, coalesces changes to the latest filter and ends with
    /// this library. A failure reading an updated snapshot is delivered as a failed result.
    public func scopeChanges() throws -> AsyncStream<Result<Scope, CoreError>> {
        try scopeObservers.stream(for: self)
    }
}

@MainActor
final class ScopeObservers {
    private weak var library: Library?
    private var subscription: OpaquePointer?
    private let observers = Observers<Result<Library.Scope, CoreError>>()

    func stream(for library: Library) throws -> AsyncStream<Result<Library.Scope, CoreError>> {
        if subscription == nil {
            self.library = library
            try CoreError.check(
                mc_library_subscribe_scope(
                    library.handle,
                    { data, _ in
                        /* any thread can change the scope. only read the current selection
                        on the main actor, after the native publication has returned. */
                        let owner = Unmanaged<ScopeObservers>.fromOpaque(data!).takeUnretainedValue()
                        Task { @MainActor in owner.refresh() }
                    }, Unmanaged.passUnretained(self).toOpaque(), &subscription))
        }
        return observers.stream(initial: .success(try library.scope()))
    }

    private func refresh() {
        guard let library else { return }
        do {
            let scope = try library.scope()
            observers.yield(.success(scope))
        } catch let error as CoreError {
            observers.yield(.failure(error))
        } catch {
            fatalError("Unexpected scope snapshot failure: \(error)")
        }
    }

    func finish() {
        mc_subscription_destroy(&subscription)
        observers.finish()
    }
}
