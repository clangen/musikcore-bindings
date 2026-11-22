/* read-only checks against the connection explicitly configured in the preview.
credentials are loaded by the same secure path as the app and never printed. */
use crate::{
    catalog::Catalog,
    engine::{Result, Wake},
    settings::Server,
};
use eframe::egui;
use std::{
    path::Path,
    time::{Duration, Instant},
};
/* keep dispatch and visible-range reads moving while the remote responds. */
fn until(
    c: &mut Catalog,
    ui: &egui::Context,
    label: &str,
    predicate: impl Fn(&Catalog) -> bool,
) -> Result<()> {
    let start = Instant::now();
    while start.elapsed() < Duration::from_secs(60) {
        c.dispatch(ui)?;
        if c.count() > 0 {
            c.viewport(0..c.count().min(12), ui);
        }
        if let Some(error) = c.notice.as_ref().filter(|n| n.error) {
            return Err(format!("{label}: {}", error.text));
        }
        if predicate(c) {
            println!("ok: {label} ({:.2}s)", start.elapsed().as_secs_f64());
            return Ok(());
        }
        std::thread::park_timeout(Duration::from_millis(5));
    }
    Err(format!("Timed out: {label}"))
}
/* use the saved connection without exposing credentials or modifying remote playlists. */
pub fn run(plugins: &Path) -> Result<()> {
    let server =
        Server::load()?.ok_or("No saved preview connection. Connect once in the app first.")?;
    server.validate()?;
    let ui = egui::Context::default();
    let mut c = Catalog::new(plugins, Wake::Thread(std::thread::current()))?;
    c.connect(&server)?;
    until(&mut c, &ui, "remote connection and library", |c| {
        c.using_remote
            && !c.searching
            && c.count() > 0
            && c.facets.iter().all(|f| !f.choices.is_empty())
    })?;
    println!(
        "remote collection: {} tracks; facets {}/{}/{}",
        c.count(),
        c.facets[0].choices.len(),
        c.facets[1].choices.len(),
        c.facets[2].choices.len()
    );
    until(&mut c, &ui, "visible remote metadata", |c| {
        c.row(0).is_some()
    })?;
    if std::env::var_os("MUSIKCUBE_TEST_REMOTE_PLAYBACK").is_some() {
        /* Null output exercises HTTPS streaming and cover caching without sound.
        no playlist, rating or tag mutation is submitted to the remote server. */
        let output = crate::settings::Output::read()?;
        let null = output
            .drivers
            .iter()
            .find(|name| name.to_lowercase().contains("null"))
            .ok_or("Null output missing")?;
        crate::engine::require("Select Null output", unsafe {
            crate::engine::ffi::mc_output_select_driver(crate::engine::view(null))
        })?;
        c.control(crate::engine::ffi::MC_PLAYBACK_RELOAD_OUTPUT, 0.0)?;
        c.play(0, c.ids()[0])?;
        until(&mut c, &ui, "remote HTTPS playback", |c| {
            c.snapshot.state == crate::engine::ffi::MC_PLAYBACK_PLAYING
        })?;
        until(&mut c, &ui, "remote artwork request settles", |c| {
            c.artwork.is_some() || c.artwork_check_state().0 == 0 && !c.artwork_check_state().1
        })?;
        /* album lookup is asynchronous; give it a bounded opportunity to produce
        a real cover before deciding that this particular track has none. */
        let deadline = Instant::now() + Duration::from_secs(5);
        while c.artwork.is_none() && Instant::now() < deadline {
            c.dispatch(&ui)?;
            std::thread::park_timeout(Duration::from_millis(5));
        }
        let has_cover = c.artwork.is_some();
        c.control(crate::engine::ffi::MC_PLAYBACK_STOP, 0.0)?;
        until(&mut c, &ui, "stop remote playback", |c| {
            c.snapshot.state == crate::engine::ffi::MC_PLAYBACK_STOPPED && c.playing.id == 0
        })?;
        if has_cover {
            c.play(0, c.ids()[0])?;
            until(&mut c, &ui, "remote artwork reused from disk", |c| {
                c.artwork.is_some() && c.artwork_check_state().2
            })?;
            c.control(crate::engine::ffi::MC_PLAYBACK_STOP, 0.0)?;
            until(&mut c, &ui, "stop cache verification stream", |c| {
                c.snapshot.state == crate::engine::ffi::MC_PLAYBACK_STOPPED
            })?;
        } else {
            println!(
                "note: first remote track has no available cover; disk cache covered separately by unit checks"
            );
        }
    }
    let artist = c.facets[1]
        .choices
        .iter()
        .find(|choice| choice.id > 0)
        .cloned()
        .ok_or("No artist to test")?;
    c.facets[1].selected = Some(artist.clone());
    c.refresh()?;
    until(&mut c, &ui, "artist category and contextual facets", |c| {
        !c.searching && c.count() > 0 && !c.facets[2].choices.is_empty() && !c.facets_loading()
    })?;
    assert!(
        c.row(0)
            .is_none_or(|row| row.artist.eq_ignore_ascii_case(&artist.name))
    );
    let album = c.facets[2]
        .choices
        .iter()
        .find(|choice| choice.id > 0)
        .cloned()
        .ok_or("No album to test")?;
    c.facets[2].selected = Some(album);
    c.refresh()?;
    until(&mut c, &ui, "combined artist/album filter", |c| {
        !c.searching && c.count() > 0 && !c.facets_loading()
    })?;
    c.filter = "musikcube-fixture-no-matches-9f83ab".into();
    c.refresh()?;
    until(&mut c, &ui, "empty search retains selected facets", |c| {
        !c.searching && c.count() == 0 && !c.facets_loading()
    })?;
    assert_eq!(c.facets[1].selected.as_ref().unwrap().id, artist.id);
    assert!(c.facets[1].choices.iter().any(|v| v.id == artist.id));
    c.select(false)?;
    until(
        &mut c,
        &ui,
        "return to local while remote stays reusable",
        |c| !c.using_remote && !c.searching,
    )?;
    c.filter = artist.name.clone();
    c.select(true)?;
    until(&mut c, &ui, "remote reselect with retained search", |c| {
        c.using_remote && !c.searching && c.count() > 0 && !c.facets_loading()
    })?;
    c.disconnect()?;
    until(
        &mut c,
        &ui,
        "explicit disconnect leaves local usable",
        |c| !c.using_remote && !c.searching,
    )?;
    println!("ok: remote checks completed without playlist mutations");
    Ok(())
}
