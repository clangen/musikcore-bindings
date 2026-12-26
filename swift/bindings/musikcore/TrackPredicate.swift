import musikcore_c

/// Which sources to consult when discovering rules or previewing a query.
public enum PredicateScope: Equatable, Sendable {
    /// Follow the library's current source filter.
    case browsing
    /// Include all sources, as in a global playlist.
    case global
    /// Ignore the browsing filter and use this source alone.
    case source(LibrarySource.ID)

    @MainActor
    fileprivate func validated(in library: Library) throws -> mc_playlist_owner? {
        switch self {
        case .browsing: return nil
        case .global: return mc_playlist_owner(ownership: MC_PLAYLIST_GLOBAL, source_id: 0)
        case .source(let id):
            try library.requireLibrary(id.libraryID)
            return mc_playlist_owner(ownership: MC_PLAYLIST_SOURCE, source_id: id.value)
        }
    }
}

/// One condition or a group of conditions. Consult `Library.trackPredicateQuerySchema(in:)`
/// for the available fields and comparisons. Use `TrackField.custom("tag:…")` with the exact
/// tag key for custom metadata. Comparisons on missing values are false except for `missing`.
public enum TrackPredicate: Equatable, Sendable {
    public enum TextComparison: CaseIterable, Sendable {
        case equal, contains, startsWith

        var native: mc_predicate_op {
            switch self {
            case .equal: MC_PRED_EQ
            case .contains: MC_PRED_CONTAINS
            case .startsWith: MC_PRED_STARTS_WITH
            }
        }
    }

    public enum NumericComparison: CaseIterable, Sendable {
        case equal, less, atMost, greater, atLeast

        var native: mc_predicate_op {
            switch self {
            case .equal: MC_PRED_EQ
            case .less: MC_PRED_LT
            case .atMost: MC_PRED_LE
            case .greater: MC_PRED_GT
            case .atLeast: MC_PRED_GE
            }
        }
    }

    /// Require all children. Supply at least one.
    case all([TrackPredicate])
    /// Require at least one match. Supply at least one child.
    case any([TrackPredicate])
    indirect case not(TrackPredicate)
    /// Every track in the selected scope.
    case matchAll
    /// No nonempty text, known duration or timestamp.
    case missing(TrackField)
    /// Match any value of the field, ignoring ASCII case. Supply nonempty, literal text.
    case text(TrackField, TextComparison, String)
    case rating(NumericComparison, TrackRating)
    /// Compare a nonnegative play count.
    case playCount(NumericComparison, Int64)
    /// Compare track length in nonnegative whole seconds.
    case duration(NumericComparison, Duration)
    /// A timestamp strictly before the given number of seconds since the Unix epoch.
    case before(TrackField, utcSeconds: Int64)
    /// A timestamp at or after the given number of seconds since the Unix epoch.
    case onOrAfter(TrackField, utcSeconds: Int64)
    /// A timestamp within this positive number of 24-hour days of evaluation, inclusive.
    case inLast(TrackField, days: Int64)
    /// A timestamp earlier than this positive number of 24-hour days before evaluation.
    case olderThan(TrackField, days: Int64)
}

/// Sort all matching tracks before limiting the result. A nil limit keeps every match.
///
///     let query = TrackPredicateQuery(
///         .all([.rating(.atLeast, .four), .text(.genre, .equal, "Jazz")]),
///         order: .lastPlayedAscending, maxTracks: 25)
///     let tracks = try await library.search(query)
public struct TrackPredicateQuery: Equatable, Sendable {
    public var predicate: TrackPredicate
    public var order: TrackSort
    /// If present, must be between one and `Int32.max` inclusive.
    public var maxTracks: Int?

    public init(_ predicate: TrackPredicate, order: TrackSort = .album, maxTracks: Int? = nil) {
        self.predicate = predicate
        self.order = order
        self.maxTracks = maxTracks
    }
}

/// Copied fields, tests and sort orders for a query editor. Usable after releasing the library.
public struct TrackPredicateQuerySchema: Equatable, Sendable {
    public enum FieldType: Sendable {
        case text, rating, count, duration, timestamp

        fileprivate init(_ type: mc_predicate_field_type) throws {
            switch type {
            case MC_PRED_FIELD_TEXT: self = .text
            case MC_PRED_FIELD_RATING: self = .rating
            case MC_PRED_FIELD_COUNT: self = .count
            case MC_PRED_FIELD_DURATION: self = .duration
            case MC_PRED_FIELD_TIMESTAMP: self = .timestamp
            default: throw CoreError(MC_ERROR_UNSUPPORTED, "Unknown predicate field type.")
            }
        }
    }

    public struct Field: Equatable, Sendable {
        public let key: TrackField
        public let type: FieldType
    }

    /// The kind of input a comparison accepts. Times use whole seconds or 24-hour days.
    public enum Operand: Sendable {
        case none, text, integer, rating, seconds, utcSeconds, days

        fileprivate init(_ kind: mc_predicate_operand_kind) throws {
            switch kind {
            case MC_OPERAND_NONE: self = .none
            case MC_OPERAND_TEXT: self = .text
            case MC_OPERAND_INTEGER: self = .integer
            case MC_OPERAND_RATING: self = .rating
            case MC_OPERAND_SECONDS: self = .seconds
            case MC_OPERAND_UTC_SECONDS: self = .utcSeconds
            case MC_OPERAND_DAYS: self = .days
            default: throw CoreError(MC_ERROR_UNSUPPORTED, "Unknown predicate operand.")
            }
        }
    }

    public enum Comparison: Equatable, Sendable {
        case text(TrackPredicate.TextComparison)
        case number(TrackPredicate.NumericComparison)
        case missing, before, onOrAfter, inLastDays, olderThanDays

        init(_ op: mc_predicate_op, text: Bool) throws {
            switch op {
            case MC_PRED_IS_MISSING: self = .missing
            case MC_PRED_BEFORE: self = .before
            case MC_PRED_ON_OR_AFTER: self = .onOrAfter
            case MC_PRED_IN_LAST_DAYS: self = .inLastDays
            case MC_PRED_OLDER_THAN_DAYS: self = .olderThanDays
            default:
                if text,
                    let comparison = TrackPredicate.TextComparison.allCases.first(where: { $0.native == op })
                {
                    self = .text(comparison)
                } else if !text,
                    let comparison = TrackPredicate.NumericComparison.allCases.first(where: {
                        $0.native == op
                    })
                {
                    self = .number(comparison)
                } else {
                    throw CoreError(MC_ERROR_UNSUPPORTED, "Unknown predicate comparison.")
                }
            }
        }
    }

    public struct Test: Equatable, Sendable {
        public let type: FieldType
        public let comparison: Comparison
        public let operand: Operand
        /// Inclusive bounds in the operand's units. Both are zero for nonnumeric tests.
        public let minimum: Int64
        public let maximum: Int64
    }

    /// Built-in keys and custom tags visible in this scope.
    public let fields: [Field]
    /// Also applies to saved custom tags that are no longer present.
    public let customTagType: FieldType
    public let tests: [Test]
    /// Available sort orders, default first.
    public let orders: [TrackSort]

    /// Look up valid comparisons, including for a saved tag no longer listed in `fields`.
    public func tests(for key: TrackField) -> [Test] {
        var type = fields.first { $0.key == key }?.type
        if type == nil, key.name.hasPrefix("tag:"), key.name != "tag:" {
            type = customTagType
        }
        return tests.filter { $0.type == type }
    }

    fileprivate init(_ schema: mc_track_predicate_query_schema) throws {
        fields = try UnsafeBufferPointer(start: schema.fields, count: schema.field_count).map { field in
            guard let key = field.key else {
                throw CoreError(MC_ERROR_INTERNAL, "Missing predicate field key.")
            }
            return Field(key: TrackField(String(cString: key)), type: try FieldType(field.type))
        }
        customTagType = try FieldType(schema.custom_tag_type)
        tests = try UnsafeBufferPointer(start: schema.tests, count: schema.test_count).map { test in
            Test(
                type: try FieldType(test.type),
                comparison: try Comparison(test.op, text: test.operand == MC_OPERAND_TEXT),
                operand: try Operand(test.operand), minimum: test.minimum, maximum: test.maximum)
        }
        orders = try UnsafeBufferPointer(start: schema.orders, count: schema.order_count).map(TrackSort.init)
    }
}

extension Library {
    /// Discover the choices for a query editor. For a smart playlist use its proposed ownership
    /// (`.global` or `.source`) here and when previewing the query.
    public func trackPredicateQuerySchema(in scope: PredicateScope = .browsing) async throws
        -> TrackPredicateQuerySchema
    {
        let owner = try scope.validated(in: self)
        defer { withExtendedLifetime(self) {} }
        return try await context.request { data, request in
            owner.withPointer { owner in
                mc_library_get_track_predicate_query_schema_async(
                    context.handle, handle, owner,
                    { result, schema, error, data in
                        Completion<TrackPredicateQuerySchema>.finish(data) {
                            try CoreError.check(result, error)
                            guard let schema else {
                                throw CoreError(MC_ERROR_INTERNAL, "Missing predicate schema.")
                            }
                            return try TrackPredicateQuerySchema(schema.pointee)
                        }
                    }, data, &request)
            }
        }
    }

    /// Evaluate rules without saving. Use the snapshot's `count` to preview the result size.
    public func search(_ query: TrackPredicateQuery, in scope: PredicateScope = .browsing) async throws
        -> TrackList
    {
        let owner = try scope.validated(in: self)
        let tree = try NativePredicateQuery(query)
        let storage: ListStorage = try await context.request { data, request in
            owner.withPointer { owner in
                tree.withQuery { query in
                    mc_library_open_track_predicate_query_async(
                        context.handle, handle, owner, query, ListStorage.completion, data, &request)
                }
            }
        }
        return TrackList(library: self, storage: storage)
    }
}

/* nil asks the SDK to use the active browsing filter. an explicit global
owner bypasses that filter, even if it currently excludes every source. */
extension Optional where Wrapped == mc_playlist_owner {
    fileprivate func withPointer(_ body: (UnsafePointer<Wrapped>?) -> mc_result) -> mc_result {
        guard let owner = self else { return body(nil) }
        return withUnsafePointer(to: owner) { body($0) }
    }
}
