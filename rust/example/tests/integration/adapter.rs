/* these checks live beneath Catalog so they can hold the replacement-result
boundary precisely. real SDK requests still supply every metadata completion. */
use super::*;
/* drain owner-thread delivery with a bound, including cancelled request cleanup. */
fn until(c: &mut Catalog, ui: &egui::Context, predicate: impl Fn(&Catalog) -> bool) -> Result<()> {
    let deadline = Instant::now() + Duration::from_secs(5);
    while Instant::now() < deadline {
        c.dispatch(ui)?;
        if predicate(c) {
            return Ok(());
        }
        std::thread::park_timeout(Duration::from_millis(2));
    }
    Err("Adapter boundary check timed out.".into())
}
/* hold result/cache boundaries precisely while real SDK workers complete reads. */
pub(crate) fn run(c: &mut Catalog, ui: &egui::Context) -> Result<()> {
    until(c, ui, |c| c.requests.active.is_empty())?;
    let original = c.window.ids.clone();
    if original.len() < 2 {
        return Err("Adapter checks need at least two tracks.".into());
    }
    c.cancel_query();
    let first = c.make_result(&original[..2])?;
    c.adopt(first);
    c.window.rows.clear();
    let references = Rc::strong_count(&c.requests.inbox);
    c.read_page(0)?;
    if c.window.pending_pages.is_empty() {
        return Err("Metadata request was not queued.".into());
    }
    let reversed = c.make_result(&[original[1], original[0]])?;
    c.adopt(reversed);
    /* replacing a result must retire its page delivery even when the query
    generation is unchanged and a worker already finished the old read. */
    if !c.window.pending_pages.is_empty() {
        return Err("Replacement retained a page request from the previous result.".into());
    }
    until(c, ui, |c| Rc::strong_count(&c.requests.inbox) == references)?;
    if !c.window.rows.is_empty() || c.notice.as_ref().is_some_and(|n| n.error) {
        return Err("Retired metadata delivery changed the replacement result.".into());
    }
    c.read_page(0)?;
    until(c, ui, |c| c.row(0).is_some())?;
    if c.row(0).unwrap().id != original[1] {
        return Err("Replacement row inherited metadata from the old position.".into());
    }
    println!("ok: replacing a result retires its pending metadata deliveries");

    let restored = c.make_result(&original)?;
    c.adopt(restored);
    c.window.rows.clear();
    c.read_page(0)?;
    until(c, ui, |c| c.row(0).is_some())?;
    let title = c.row(0).unwrap().title.clone();
    c.window.rows.get_mut(&0).unwrap().title = "Old cached title".into();
    /* simulate the indexer's committed-batch signal, retaining visible metadata
    while a fresh typed query/page read replaces it. no music file is modified. */
    c.requests.inbox.borrow_mut().push(Event::Index(::musikcore::IndexerEvent::Progress(72)));
    c.dispatch(ui)?;
    if c.row(0).is_none_or(|r| r.title != "Old cached title") {
        return Err(
            "Indexer refresh cleared visible metadata before its replacement arrived.".into()
        );
    }
    let deadline = Instant::now() + Duration::from_secs(5);
    loop {
        c.dispatch(ui)?;
        c.viewport(0..20, ui);
        if c.row(0).is_some_and(|row| row.title == title) {
            break;
        }
        if Instant::now() >= deadline {
            return Err("Indexer update never refreshed cached track metadata.".into());
        }
        std::thread::park_timeout(Duration::from_millis(2));
    }
    println!("ok: index updates replace stale metadata without clearing visible rows");
    Ok(())
}

/* an empty source playlist exposes a second source without installing a provider
or changing music files. this database belongs to the isolated test profile. */
pub(crate) fn source_scopes(c: &mut Catalog, ui: &egui::Context) -> Result<()> {
    let root = c.core().path(::musikcore::PathKind::Data).map_err(|e| e.to_string())?;
    let databases: Vec<_> = std::fs::read_dir(root)
        .map_err(|e| e.to_string())?
        .filter_map(|entry| entry.ok())
        .map(|entry| entry.path().join("musik.db"))
        .filter(|path| path.is_file())
        .collect();
    assert_eq!(databases.len(), 1);
    let sql = |statement: &str| -> Result<()> {
        let output = std::process::Command::new("sqlite3")
            .args(["-cmd", ".timeout 5000"])
            .arg(&databases[0])
            .arg(statement)
            .output()
            .map_err(|e| e.to_string())?;
        if !output.status.success() {
            return Err(String::from_utf8_lossy(&output.stderr).into_owned());
        }
        Ok(())
    };
    sql("INSERT INTO playlists(name,source_id) VALUES('Empty source fixture',7);")?;
    c.refresh_lists()?;
    until(c, ui, |c| !c.browse.sources_loading && c.requests.active.is_empty())?;
    let files = c.browse.sources.iter().find(|s| s.id.as_raw() == 0).unwrap().id.clone();
    let empty = c.browse.sources.iter().find(|s| s.id.as_raw() == 7).unwrap().id.clone();
    let queue = c.window.ids.clone();
    let playing = c.playing.id;
    let rows = c.window.rows.len();
    c.select_library_source(Some(empty.clone()))?;
    assert_eq!(c.browse.page, View::Queue);
    assert_eq!(c.window.ids, queue);
    assert_eq!(c.window.rows.len(), rows);
    until(c, ui, |c| c.requests.active.is_empty())?;
    assert_eq!(c.queue()?.ids(), queue);
    assert_eq!(c.playing.id, playing);
    assert_eq!(c.snapshot.state, ::musikcore::PlaybackState::Playing);
    /* a fresh cover request must still resolve the playing track when the
    browsing scope excludes it, rather than relying on an already loaded image. */
    c.artwork.track = (None, String::new(), String::new());
    c.update_cover()?;
    until(c, ui, |c| c.artwork.texture.is_some())?;
    assert!(c.browse.playlists.iter().any(|p| p.name == "Empty source fixture"));
    assert!(c.browse.playlists.iter().any(|p| p.name == "Renamed playlist"));
    c.navigate(View::Library)?;
    until(c, ui, |c| !c.browse.searching)?;
    assert_eq!(c.count(), 0);
    assert!(c.browse.categories.iter().all(|f| f.choices.is_empty()));
    c.create_playlist("Scoped empty fixture", &[], "Created.")?;
    until(c, ui, |c| !c.writing() && c.requests.active.is_empty())?;
    let created =
        c.browse.playlists.iter().find(|p| p.name == "Scoped empty fixture").unwrap().id.as_raw();
    c.select_library_source(Some(files.clone()))?;
    until(c, ui, |c| !c.browse.searching && c.requests.active.is_empty())?;
    assert_eq!(c.count(), 72);
    assert!(!c.browse.playlists.iter().any(|p| p.name == "Empty source fixture"));
    assert!(
        !c.browse.playlists.iter().any(|p| p.name == "Scoped empty fixture"),
        "new playlist must belong to the selected source"
    );
    for source in [Some(empty), Some(files), None] {
        c.select_library_source(source)?;
    }
    until(c, ui, |c| !c.browse.searching && c.requests.active.is_empty())?;
    assert_eq!(c.count(), 72);
    assert!(c.notice.as_ref().is_none_or(|n| !n.error));
    assert_eq!(c.queue()?.ids(), queue);
    c.delete(created)?;
    until(c, ui, |c| !c.writing() && c.requests.active.is_empty())?;
    sql("DELETE FROM playlists WHERE name='Empty source fixture' AND source_id=7;")?;
    c.refresh_lists()?;
    until(c, ui, |c| c.requests.active.is_empty())?;
    println!(
        "ok: source filters refresh tracks, categories and playlists while preserving playback and queue"
    );
    Ok(())
}
