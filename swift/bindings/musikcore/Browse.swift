import musikcore_c

/// Any built-in or library-specific metadata field can be used for browsing.
public typealias Category = TrackField

/// A category row and a stable selection key in its originating library.
public struct CategoryValue: Identifiable, Sendable, Equatable {
    public struct ID: Sendable, Hashable {
        public let libraryID: Library.ID
        public let category: Category
        fileprivate let key: Int64
    }

    public let id: ID
    public let name: String
}

/// One page of category values and the full count at query time.
public struct CategoryPage: Sendable, Equatable {
    public let values: [CategoryValue]
    public let total: Int
    /// The requested anchor's zero-based position in the full result, even outside this page.
    /// Nil when no anchor was supplied or the anchor did not match.
    public let anchorIndex: Int?
}

/// An album and optional cover. Pass its ID to `Library.tracks(in:sort:)` to open the album.
public struct Album: Identifiable, Sendable, Equatable {
    public let id: CategoryValue.ID
    public let title: String
    public let artist: String
    public let artworkID: ArtworkID?
}

/* a filter can hold many selections for the same field. copy each key only once. */
private struct TrackFilter {
    let text: String
    let mode: SearchMode
    let fields: [TrackField]
    let choices: [(field: Int, key: Int64)]

    init(_ text: String, mode: SearchMode, values: [CategoryValue.ID], library: Library.ID) throws {
        try validateCString(text)
        self.text = text
        self.mode = mode
        guard values.count <= MC_LIBRARY_FILTER_MAX_SELECTIONS else {
            throw CoreError(MC_ERROR_REQUEST_TOO_LARGE, "Too many category selections.")
        }
        var indices = [TrackField: Int]()
        var fields = [TrackField]()
        choices = try values.map { value in
            guard value.libraryID == library else {
                throw CoreError(MC_ERROR_LIBRARY_MISMATCH, "This category belongs to another library.")
            }
            if let index = indices[value.category] { return (index, value.key) }
            guard fields.count < MC_LIBRARY_FILTER_MAX_FIELDS else {
                throw CoreError(MC_ERROR_REQUEST_TOO_LARGE, "Too many category fields.")
            }
            let index = fields.count
            fields.append(value.category)
            indices[value.category] = index
            return (index, value.key)
        }
        self.fields = fields
    }

    func withFilter(_ body: (mc_library_filter) -> mc_result) -> mc_result {
        fields.withFieldNames { names in
            let entries = choices.map { mc_category_selection(field: names[$0.field], key: $0.key) }
            return entries.withUnsafeBufferPointer { buffer in
                text.withCString { filter in
                    body(
                        mc_library_filter(
                            track_filter: filter, track_match_mode: mode.native,
                            selections: buffer.baseAddress,
                            selection_count: buffer.count))
                }
            }
        }
    }
}

extension Library {
    /// Open a stable search. Empty text selects every matching track. Choices in the same category
    /// are alternatives, and a track must match each selected category.
    public func search(
        _ text: String = "", filteredBy values: [CategoryValue.ID] = [], mode: SearchMode = .substring,
        sort: TrackSort = .album
    ) async throws -> TrackList {
        let filter = try TrackFilter(text, mode: mode, values: values, library: self.id)
        let storage: ListStorage = try await context.request { data, id in
            filter.withFilter { native in
                var search = mc_swift_track_search()
                search.filter = native
                search.order = sort.native
                return mc_library_open_track_search_async(
                    context.handle, handle, &search, ListStorage.completion, data, &id)
            }
        }
        return TrackList(library: self, storage: storage)
    }

    /// Query a single page and its full match count. Each call sees a fresh result.
    /// Use `search` instead to page through a stable list or choose a sort order.
    /// Omit the limit for the context's default page size. An empty field list selects only the title.
    public func query(
        _ text: String = "", filteredBy values: [CategoryValue.ID] = [], mode: SearchMode = .substring,
        offset: Int = 0, limit: Int? = nil, fields: [TrackField] = Track.defaultFields
    ) async throws -> TrackPage {
        guard offset >= 0, limit.map({ $0 > 0 && $0 <= Int.max - offset }) ?? true else {
            throw CoreError(MC_ERROR_INVALID_ARGUMENT, "Invalid track offset or page size.")
        }
        let filter = try TrackFilter(text, mode: mode, values: values, library: id)
        let page: PageStorage = try await context.request { data, request in
            filter.withFilter { native in
                fields.withFieldNames { names in
                    var query = mc_swift_track_query()
                    query.filter = native
                    query.fields = names.baseAddress
                    query.field_count = names.count
                    query.offset = offset
                    query.limit = limit ?? 0
                    return mc_library_query_tracks_async(
                        context.handle, handle, &query, PageStorage.completion, data, &request)
                }
            }
        }
        return page.copy { _ in self.id }
    }

    /// Open a category value, including an uncategorized group with key zero.
    public func tracks(in category: CategoryValue.ID, sort: TrackSort = .album) async throws -> TrackList {
        try requireLibrary(category.libraryID)
        let storage: ListStorage = try await context.request { data, request in
            mc_library_open_category_async(
                context.handle, handle, category.category.name, category.key, sort.native,
                ListStorage.completion, data, &request)
        }
        return TrackList(library: self, storage: storage)
    }

    /// Open tracks below a directory using the library's path. Remote paths belong to the server.
    public func tracks(inDirectory path: String) async throws -> TrackList {
        try validateCString(path)
        let storage: ListStorage = try await context.request { data, request in
            mc_library_open_directory_async(
                context.handle, handle, path, ListStorage.completion, data, &request)
        }
        return TrackList(library: self, storage: storage)
    }

    /// Discover the metadata keys available for browsing in this library.
    public func categoryFields() async throws -> [Category] {
        defer { withExtendedLifetime(self) {} }
        return try await context.request { data, request in
            mc_library_list_category_fields_async(
                context.handle, handle,
                { result, fields, count, error, data in
                    Completion<[Category]>.finish(data) {
                        try CoreError.check(result, error)
                        return UnsafeBufferPointer(start: fields, count: count).map {
                            Category(String(cString: $0!))
                        }
                    }
                }, data, &request)
        }
    }

    /// Match category names directly, optionally using a regular expression.
    /// Each page includes the position of a matching anchor anywhere in the result.
    public func categoryNames(
        _ category: Category, matching name: String = "", mode: SearchMode = .substring,
        anchor: CategoryValue.ID? = nil, offset: Int = 0, limit: Int = 100
    ) async throws -> CategoryPage {
        try checkCategoryPage(category, name: name, anchor: anchor, offset: offset, limit: limit)
        let rows: CategoryRows = try await context.request { data, request in
            category.name.withCString { field in
                name.withCString { filter in
                    withUnsafePointer(to: anchor?.key ?? 0) { key in
                        var query = mc_swift_category_name_query()
                        query.field = field
                        query.name_filter = filter
                        query.name_match_mode = mode.native
                        query.anchor_key = anchor == nil ? nil : key
                        query.offset = offset
                        query.limit = limit
                        return mc_library_filter_categories_by_name_async(
                            context.handle, handle, &query, CategoryRows.completion, data, &request)
                    }
                }
            }
        }
        return rows.page(libraryID: id, category: category)
    }

    /// Browse up to 1,000 category values related to matching tracks, starting at a zero-based offset.
    /// The name filter matches substrings. The track filter and mode apply to the tracks themselves.
    ///
    ///     let artists = try await library.categories(.artist, matching: "Miles")
    ///     if let artist = artists.values.first {
    ///         let albums = try await library.categories(.album, filteredBy: [artist.id])
    ///     }
    public func categories(
        _ category: Category, matching name: String = "", filteredBy values: [CategoryValue.ID] = [],
        trackFilter: String = "", mode: SearchMode = .substring,
        anchor: CategoryValue.ID? = nil, offset: Int = 0, limit: Int = 100
    ) async throws -> CategoryPage {
        try checkCategoryPage(category, name: name, anchor: anchor, offset: offset, limit: limit)
        let filter = try TrackFilter(trackFilter, mode: mode, values: values, library: id)
        let rows: CategoryRows = try await context.request { data, request in
            filter.withFilter { native in
                category.name.withCString { field in
                    name.withCString { nameFilter in
                        withUnsafePointer(to: anchor?.key ?? 0) { key in
                            var query = mc_swift_related_categories_query()
                            query.field = field
                            query.filter = native
                            query.name_filter = nameFilter
                            query.anchor_key = anchor == nil ? nil : key
                            query.offset = offset
                            query.limit = limit
                            return mc_library_get_related_categories_async(
                                context.handle, handle, &query, CategoryRows.completion, data, &request)
                        }
                    }
                }
            }
        }
        return rows.page(libraryID: id, category: category)
    }

    private func checkCategoryPage(
        _ category: Category, name: String, anchor: CategoryValue.ID?, offset: Int, limit: Int
    ) throws {
        guard offset >= 0, (1...Int(MC_CATEGORY_QUERY_MAX_LIMIT)).contains(limit), offset <= Int.max - limit
        else {
            throw CoreError(MC_ERROR_INVALID_ARGUMENT, "Invalid category offset or page size.")
        }
        try validateCString(name)
        if let anchor {
            try requireLibrary(anchor.libraryID)
            guard anchor.category == category else {
                throw CoreError(MC_ERROR_INVALID_ARGUMENT, "Choose an anchor from the same category.")
            }
        }
    }

    /// List matching albums, including their album artists and optional artwork IDs.
    public func albums(matching text: String = "") async throws -> [Album] {
        try validateCString(text)
        typealias Row = (id: Int64, title: String, artist: String, artwork: Int64)
        let rows: [Row] = try await context.request { data, request in
            mc_library_list_albums_async(
                context.handle, handle, text,
                { result, albums, count, error, data in
                    Completion<[Row]>.finish(data) {
                        try CoreError.check(result, error)
                        return UnsafeBufferPointer(start: albums, count: count).map {
                            ($0.id, copyString($0.title), copyString($0.artist), $0.thumbnail_id)
                        }
                    }
                }, data, &request)
        }
        return rows.map { row in
            Album(
                id: .init(libraryID: id, category: .album, key: row.id),
                title: row.title, artist: row.artist,
                artworkID: ArtworkID(libraryID: id, value: row.artwork))
        }
    }
}

private struct CategoryRows: Sendable {
    let values: [(Int64, String)]
    let total: Int
    let anchorIndex: Int?

    static var completion: mc_category_page_completion_fn {
        { result, page, error, data in
            Completion<CategoryRows>.finish(data) {
                try CoreError.check(result, error)
                let page = page!.pointee
                let rows = UnsafeBufferPointer(start: page.entries, count: page.count)
                return CategoryRows(
                    values: rows.map { ($0.key, copyString($0.value)) }, total: page.total,
                    anchorIndex: page.anchor_index == -1 ? nil : page.anchor_index)
            }
        }
    }

    func page(libraryID: Library.ID, category: Category) -> CategoryPage {
        let rows = values.map { key, name in
            CategoryValue(id: .init(libraryID: libraryID, category: category, key: key), name: name)
        }
        return CategoryPage(values: rows, total: total, anchorIndex: anchorIndex)
    }
}
