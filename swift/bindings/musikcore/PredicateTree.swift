import musikcore_c

/* store offsets until every string has been appended. pointers into the finished
UTF-8 buffer and the native node array stay valid through synchronous submission. */
struct NativePredicateQuery {
    private struct Node {
        let op: mc_predicate_op
        var children: UInt32 = 0
        var field: Int?
        var text: Int?
        var number: Int64 = 0
    }

    private let order: TrackSort
    private let maxTracks: UInt32
    private var nodes: [Node] = []
    private var bytes: [CChar] = []

    init(_ query: TrackPredicateQuery) throws {
        order = query.order
        if let limit = query.maxTracks, !(1...Int(Int32.max)).contains(limit) {
            throw CoreError(MC_ERROR_INVALID_ARGUMENT, "Expected a positive track limit up to Int32.max.")
        }
        maxTracks = UInt32(query.maxTracks ?? 0)

        /* shared Swift arrays can expand exponentially in preorder. stop at the
        SDK's 256-node limit before copying a large group onto the stack. */
        let maxNodes = 256
        var remaining = [query.predicate]
        while let item = remaining.popLast() {
            let node: Node
            switch item {
            case .all(let children), .any(let children):
                guard !children.isEmpty else {
                    throw CoreError(MC_ERROR_INVALID_ARGUMENT, "A predicate group needs at least one child.")
                }
                guard children.count < maxNodes - nodes.count - remaining.count else {
                    throw CoreError(MC_ERROR_REQUEST_TOO_LARGE, "Too many predicate nodes.")
                }
                let op: mc_predicate_op
                if case .all = item { op = MC_PRED_ALL } else { op = MC_PRED_ANY }
                node = Node(op: op, children: UInt32(children.count))
                remaining.append(contentsOf: children.reversed())
            case .not(let child):
                guard nodes.count + remaining.count + 1 < maxNodes else {
                    throw CoreError(MC_ERROR_REQUEST_TOO_LARGE, "Too many predicate nodes.")
                }
                node = Node(op: MC_PRED_NOT, children: 1)
                remaining.append(child)
            case .matchAll:
                node = Node(op: MC_PRED_MATCH_ALL)
            case .missing(let key):
                node = Node(op: MC_PRED_IS_MISSING, field: store(key.name))
            case .text(let key, let comparison, let text):
                guard !text.isEmpty else {
                    throw CoreError(MC_ERROR_INVALID_ARGUMENT, "Expected nonempty predicate text.")
                }
                try validateCString(text)
                node = Node(op: comparison.native, field: store(key.name), text: store(text))
            case .rating(let comparison, let rating):
                node = Node(
                    op: comparison.native, field: store(TrackField.rating.name),
                    number: Int64(rating.rawValue))
            case .playCount(let comparison, let count):
                node = Node(op: comparison.native, field: store(TrackField.playCount.name), number: count)
            case .duration(let comparison, let duration):
                let parts = duration.components
                guard parts.seconds >= 0, parts.attoseconds == 0 else {
                    throw CoreError(
                        MC_ERROR_INVALID_ARGUMENT, "Expected a duration in nonnegative whole seconds.")
                }
                node = Node(
                    op: comparison.native, field: store(TrackField.duration.name), number: parts.seconds)
            case .before(let key, let seconds):
                node = Node(op: MC_PRED_BEFORE, field: store(key.name), number: seconds)
            case .onOrAfter(let key, let seconds):
                node = Node(op: MC_PRED_ON_OR_AFTER, field: store(key.name), number: seconds)
            case .inLast(let key, let days):
                node = Node(op: MC_PRED_IN_LAST_DAYS, field: store(key.name), number: days)
            case .olderThan(let key, let days):
                node = Node(op: MC_PRED_OLDER_THAN_DAYS, field: store(key.name), number: days)
            }
            nodes.append(node)
        }
    }

    private mutating func store(_ value: String) -> Int {
        let offset = bytes.count
        bytes.append(contentsOf: value.utf8CString)
        return offset
    }

    func withQuery(_ body: (UnsafePointer<mc_track_predicate_query>) -> mc_result) -> mc_result {
        bytes.withUnsafeBufferPointer { bytes in
            let native = nodes.map { node in
                mc_predicate_node(
                    op: node.op, child_count: node.children,
                    field: node.field.map { bytes.baseAddress!.advanced(by: $0) },
                    text: node.text.map { bytes.baseAddress!.advanced(by: $0) },
                    number: node.number)
            }
            return native.withUnsafeBufferPointer { buffer in
                var query = mc_swift_track_predicate_query()
                query.order = order.native
                query.max_tracks = maxTracks
                query.predicate = mc_track_predicate(nodes: buffer.baseAddress, node_count: buffer.count)
                return body(&query)
            }
        }
    }
}

extension TrackPredicateQuery {
    /* reverse preorder puts each group's complete children on top of the stack,
    with its first child last. copy every borrowed string before the callback returns. */
    init(copying query: mc_track_predicate_query) throws {
        let nodes = UnsafeBufferPointer(start: query.predicate.nodes, count: query.predicate.node_count)
        var stack = [TrackPredicate]()
        for node in nodes.reversed() {
            let count = Int(node.child_count)
            guard stack.count >= count else {
                throw CoreError(MC_ERROR_INTERNAL, "Incomplete smart playlist predicate.")
            }
            switch node.op {
            case MC_PRED_ALL, MC_PRED_ANY:
                guard count > 0 else {
                    throw CoreError(MC_ERROR_INTERNAL, "Empty smart playlist group.")
                }
                let children = Array(stack.suffix(count).reversed())
                stack.removeLast(count)
                stack.append(node.op == MC_PRED_ALL ? .all(children) : .any(children))
            case MC_PRED_NOT where count == 1:
                let child = stack.removeLast()
                stack.append(.not(child))
            case MC_PRED_MATCH_ALL where count == 0:
                stack.append(.matchAll)
            default:
                guard count == 0, let field = node.field else {
                    throw CoreError(MC_ERROR_INTERNAL, "Invalid smart playlist condition.")
                }
                stack.append(try TrackPredicate(copying: node, field: TrackField(String(cString: field))))
            }
        }
        guard stack.count == 1, let root = stack.first else {
            throw CoreError(MC_ERROR_INTERNAL, "Expected one smart playlist predicate.")
        }
        self.init(
            root, order: try TrackSort(query.order),
            maxTracks: query.max_tracks == 0 ? nil : Int(query.max_tracks))
    }
}

extension TrackPredicate {
    fileprivate init(copying node: mc_predicate_node, field: TrackField) throws {
        let comparison = try TrackPredicateQuerySchema.Comparison(node.op, text: node.text != nil)
        switch comparison {
        case .missing: self = .missing(field)
        case .before: self = .before(field, utcSeconds: node.number)
        case .onOrAfter: self = .onOrAfter(field, utcSeconds: node.number)
        case .inLastDays: self = .inLast(field, days: node.number)
        case .olderThanDays: self = .olderThan(field, days: node.number)
        case .text(let test):
            self = .text(field, test, String(cString: node.text))
        case .number(let test):
            switch field {
            case .rating:
                guard let value = UInt32(exactly: node.number), let rating = TrackRating(rawValue: value)
                else {
                    throw CoreError(MC_ERROR_INTERNAL, "Invalid smart playlist rating.")
                }
                self = .rating(test, rating)
            case .playCount: self = .playCount(test, node.number)
            case .duration: self = .duration(test, .seconds(node.number))
            default: throw CoreError(MC_ERROR_UNSUPPORTED, "Unknown numeric smart playlist field.")
            }
        }
    }
}
