import Foundation
import musikcore
import Testing

private let environment = ProcessInfo.processInfo.environment

@MainActor
private func localFixture() throws -> Library {
    let path = try #require(environment["MUSIKCORE_TEST_LIBRARY"])
    return try Library.open(directory: URL(fileURLWithPath: path))
}

@MainActor
private func remoteFixture() async throws -> Library {
    try await Library.connect(
        to: testServerConfiguration(), password: try #require(environment["MUSIKCORE_TEST_PASSWORD"]))
}

/* an alias can reuse the selection's IDs and sees changes to its filter. opening the
same database independently must never let those IDs through. */
@Test(.enabled(if: environment["MUSIKCORE_TEST_PORT"] != nil))
@MainActor
func browseScopeAndAliases() async throws {
    var library: Library? = try await remoteFixture()
    let other = try await remoteFixture()
    let files = try #require(try await library!.sources().first { $0.id.isFiles }?.id)
    let context = try Context()
    try context.setLibrary(library)
    let alias = try context.library()
    #expect(alias.isSame(as: library!))
    #expect(alias.id == library!.id)
    #expect(!alias.isSame(as: other))
    #expect(throws: CoreError.self) { try other.setScope(.only([files])) }

    var first = try library!.scopeChanges().makeAsyncIterator()
    var second = try library!.scopeChanges().makeAsyncIterator()
    #expect(try await first.next()?.get() == .all)
    #expect(try await second.next()?.get() == .all)
    let stable = try await alias.search()
    try alias.setScope(.only([]))
    #expect(try await first.next()?.get() == .only([]))
    #expect(try await second.next()?.get() == .only([]))
    #expect(try await library!.sources().contains { $0.id == files })
    #expect(try await alias.search().count == 0)
    #expect(stable.count == 2)
    #expect(try other.scope() == .all)
    try alias.setScope(.only([files]))
    #expect(try await first.next()?.get() == .only([files]))
    #expect(try library!.scope() == .only([files]))
    #expect(try await alias.search().count == 2)
    try alias.setScope(.all)
    #expect(try await first.next()?.get() == .all)
    library = nil
    #expect(await first.next() == nil)
}

/* selection events must outlive the setter and stop when the dispatcher goes away.
a rejected selection must leave the old status and independent observers usable. */
@Test(.enabled(if: environment["MUSIKCORE_TEST_LIBRARY"] != nil))
@MainActor
func browseSelectionEvents() async throws {
    var context: Context? = try Context()
    let library = try localFixture()
    let initial = try context!.libraryStatus()
    #expect(initial.kind == nil)
    #expect(throws: CoreError.self) { try context!.library() }
    var first = try context!.libraryChanges().makeAsyncIterator()
    var second = try context!.libraryChanges().makeAsyncIterator()
    #expect(await first.next() == .initial(initial))
    #expect(await second.next() == .initial(initial))
    try context!.setLibrary(library)
    let status = try library.status()
    #expect(status.kind == .local && status.state == .connected)
    #expect(status.capabilities.contains(.read))
    #expect(!status.capabilities.contains(.write))
    #expect(await first.next() == .changed(status, selectionChanged: true))
    #expect(await second.next() == .changed(status, selectionChanged: true))
    #expect(throws: CoreError.self) { try context!.selectLibrary(.local) }
    #expect(try context!.libraryStatus() == status)
    try context!.setLibrary(nil)
    #expect(await first.next() == .changed(initial, selectionChanged: true))
    context = nil
    #expect(await first.next() == nil)
    #expect(await second.next() == .changed(initial, selectionChanged: true))
    #expect(await second.next() == nil)
}

/* projected values preserve the distinction between an absent tag and a field that
was never requested. the cache and retained reference should resolve the same row. */
@Test(.enabled(if: environment["MUSIKCORE_TEST_LIBRARY"] != nil))
@MainActor
func browseProjectionAndLists() async throws {
    let library = try localFixture()
    let other = try localFixture()
    let missing = try TrackField.custom("tag:Máquina")
    #expect(throws: CoreError.self) { try TrackField.custom("") }
    #expect(throws: CoreError.self) { try TrackField.custom("title\0injected") }
    let fields: [TrackField] = [.duration, .artist, .title, missing, .directory]
    let page = try await library.query(offset: 0, limit: 1, fields: fields)
    #expect(page.total == 2 && page.tracks.count == 1)
    #expect(page.fields == fields)
    let first = try #require(page.tracks.first)
    #expect(first.values(for: missing) == [])
    #expect(first.values(for: .album) == nil)
    #expect(first.values(for: .artist) == ["Artist"])
    #expect(first.duration == .seconds(first.title == "First" ? 3 : 5))

    let list = try await library.search(sort: .title)
    let ids = try list.ids
    try #require(ids.count == 2)
    let selection = try list.copy(rows: [1, 0, 1])
    #expect(try selection.ids == [ids[1], ids[0], ids[1]])
    #expect(try library.tracks(withIDs: selection.ids).ids == selection.ids)
    #expect(throws: CoreError.self) { try other.tracks(withIDs: ids) }
    #expect(throws: CoreError.self) { try list.copy(rows: []) }
    #expect(throws: CoreError.self) { try list.copy(rows: [-1]) }
    #expect(throws: CoreError.self) { try list.reference(at: list.count) }
    #expect(try list.playlistEntryID(at: 0) == nil)
    #expect(try await list.read(fields: []).first?.fields == [.title])
    let projected = try await list.read(fields: fields)
    #expect(projected.map(\.title) == ["First", "Second"])
    #expect(try list.cachedTrack(at: 0, fields: fields) == projected[0])
    let reference = try selection.reference(at: 0)
    #expect(reference.id == ids[1])
    #expect(try await reference.read(fields: fields) == projected[1])
    await #expect(throws: CoreError.self) { try await reference.setRating(.five) }
    let grouped = try await library.search()
    #expect(try grouped.startsAlbum(at: 0))
    #expect(try grouped.albumDuration(at: 0) == .seconds(8))
    #expect(try grouped.albumDuration(at: 1) == .zero)
    await #expect(throws: CoreError.self) { try await library.query(offset: Int.max, limit: 1) }
    await #expect(throws: CoreError.self) { try await list.read(fields: Array(repeating: .title, count: 65)) }
}

/* category keys include the field as well as the library. anchors outside the requested
page still report the full-result position. covers and albums remain library-scoped. */
@Test(.enabled(if: environment["MUSIKCORE_TEST_PORT"] != nil))
@MainActor
func browseAnchorsAndAlbums() async throws {
    let library = try await remoteFixture()
    let other = try await remoteFixture()
    #expect(try await library.categoryFields().contains(.genre))
    let genres = try await library.categoryNames(.genre, matching: "^Ja.*z$", mode: .regularExpression)
    let jazz = try #require(genres.values.first?.id)
    #expect(genres.anchorIndex == nil)
    let page = try await library.categoryNames(.genre, anchor: jazz, offset: 1)
    #expect(page.anchorIndex == 0 && page.values.isEmpty)
    let related = try await library.categories(.genre, trackFilter: "First", anchor: jazz)
    #expect(related.anchorIndex == 0)
    #expect(try await library.query("First", filteredBy: [jazz]).total == 1)
    #expect(try await library.search("Fir.t", mode: .regularExpression).count == 1)
    await #expect(throws: CoreError.self) { try await library.categories(.artist, anchor: jazz) }
    await #expect(throws: CoreError.self) { try await other.categoryNames(.genre, anchor: jazz) }
    let directory = try #require(try await library.query(fields: [.directory]).tracks.first?[.directory])
    #expect(try await library.tracks(inDirectory: directory).count == 2)
    let album = try #require(try await library.albums(matching: "lbu").first)
    #expect(album.title == "Album")
    #expect(try await library.tracks(in: album.id).count == 2)
    await #expect(throws: CoreError.self) { try await other.tracks(in: album.id) }
    let artworkID = try #require(album.artworkID)
    #expect(try await library.artwork(for: artworkID)?.isEmpty == false)
    await #expect(throws: CoreError.self) { try await other.artwork(for: artworkID) }
}

/* a reference keeps its remote connection alive independently of the search result.
a submitted write reports the authoritative rating on a fresh read. */
@Test(.enabled(if: environment["MUSIKCORE_TEST_PORT"] != nil))
@MainActor
func browseRemoteRating() async throws {
    let reference = try await Library.connect(
        to: testServerConfiguration(), password: try #require(environment["MUSIKCORE_TEST_PASSWORD"])
    )
    .search("First").reference(at: 0)
    #expect(try reference.library.status().kind == .remote)
    try await reference.setRating(.four)
    #expect(try await reference.read(fields: [.rating]).rating == .four)
    try await reference.setRating(.unrated)
    #expect(try await reference.read(fields: [.rating]).rating == .unrated)
}

/* list and reference reads must use the caller's context limits just like direct queries. */
@Test(.enabled(if: environment["MUSIKCORE_TEST_LIBRARY"] != nil))
@MainActor
func browseContextLimits() async throws {
    let context = try Context(
        limits: .init(defaultPageSize: 1, maximumPageSize: 1, maximumFields: 65))
    try context.setLibrary(localFixture())
    let alias = try context.library()
    let fields = Array(repeating: TrackField.title, count: 65)
    let page = try await alias.query(fields: fields)
    #expect(page.tracks.count == 1 && page.fields == fields)
    let list = try await alias.search()
    #expect(try await list.read().count == 1)
    #expect(try await list.read(fields: fields).first?.fields == fields)
    #expect(try await list.reference(at: 0).read(fields: fields).fields == fields)
    await #expect(throws: CoreError.self) { try await list.read(limit: 2) }
}

/* normal dispatchers retain selected connections. two session-owned dispatchers
selecting each other must still release both sessions without an explicit reset. */
@Test(.enabled(if: environment["MUSIKCORE_TEST_PORT"] != nil))
@MainActor
func browseSelectionLifetime() async throws {
    let context = try Context()
    var first: Library? = try await remoteFixture()
    var second: Library? = try await remoteFixture()
    let firstAlive = { [weak session = first?.remoteSession] in session != nil }
    let secondAlive = { [weak session = second?.remoteSession] in session != nil }
    try context.setLibrary(first)
    try first!.context.setLibrary(second)
    try second!.context.setLibrary(first)
    first = nil
    second = nil
    #expect(!secondAlive())
    #expect(firstAlive())
    #expect(try await context.library().search().count == 2)
    try context.setLibrary(nil)
    #expect(!firstAlive())
}
