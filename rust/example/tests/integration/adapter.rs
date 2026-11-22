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
    until(c, ui, |c| c.requests.is_empty())?;
    let original = c.ids.clone();
    if original.len() < 2 {
        return Err("Adapter checks need at least two tracks.".into());
    }
    c.cancel_query();
    let first = c.make_result(&original[..2])?;
    c.adopt(first);
    c.rows.clear();
    let references = Rc::strong_count(&c.inbox);
    c.read_page(0)?;
    if c.pending_pages.is_empty() {
        return Err("Metadata request was not queued.".into());
    }
    let reversed = c.make_result(&[original[1], original[0]])?;
    c.adopt(reversed);
    /* replacing a result must retire its page delivery even when the query
    generation is unchanged and a worker already finished the old read. */
    if !c.pending_pages.is_empty() {
        return Err("Replacement retained a page request from the previous result.".into());
    }
    until(c, ui, |c| Rc::strong_count(&c.inbox) == references)?;
    if !c.rows.is_empty() || c.notice.as_ref().is_some_and(|n| n.error) {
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
    c.rows.clear();
    c.read_page(0)?;
    until(c, ui, |c| c.row(0).is_some())?;
    let title = c.row(0).unwrap().title.clone();
    c.rows.get_mut(&0).unwrap().title = "Old cached title".into();
    /* simulate the indexer's committed-batch signal, retaining visible metadata
    while a fresh typed query/page read replaces it. no music file is modified. */
    c.inbox
        .borrow_mut()
        .push(Event::Index(MC_INDEXER_PROGRESS, 72));
    c.dispatch(ui)?;
    if c.row(0).is_none_or(|r| r.title != "Old cached title") {
        return Err(
            "Indexer refresh cleared visible metadata before its replacement arrived.".into(),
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
