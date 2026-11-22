/* a disposable server runs against tagged silence. this covers remote
facets and streamed playback without accessing the user's server or credentials. */
use crate::{
    catalog::Catalog,
    engine::{Result, ffi::*, require, view},
    settings::Server,
};
use eframe::egui;
use std::{
    net::TcpListener,
    time::{Duration, Instant},
};
/* request dispatch and viewport paging continue until the named boundary settles. */
fn until(
    c: &mut Catalog,
    ui: &egui::Context,
    label: &str,
    predicate: impl Fn(&Catalog) -> bool,
) -> Result<()> {
    let deadline = Instant::now() + Duration::from_secs(20);
    while Instant::now() < deadline {
        c.dispatch(ui)?;
        if c.count() > 0 {
            c.viewport(0..c.count().min(12), ui);
        }
        if let Some(notice) = c.notice.as_ref().filter(|n| n.error) {
            return Err(format!("{label}: {}", notice.text));
        }
        if predicate(c) {
            return Ok(());
        }
        std::thread::park_timeout(Duration::from_millis(5));
    }
    Err(format!(
        "Timed out: {label}; artwork={:?}, playing={:?}, album={:?}",
        c.artwork_check_state(),
        c.playing.id,
        c.playing.album
    ))
}
/* keep both ephemeral reservations alive until their distinct port numbers are
known, then hand the ports to the actual server plugin. */
pub fn run(c: &mut Catalog, ui: &egui::Context) -> Result<()> {
    let metadata = TcpListener::bind(("127.0.0.1", 0)).map_err(|e| e.to_string())?;
    let audio = TcpListener::bind(("127.0.0.1", 0)).map_err(|e| e.to_string())?;
    let metadata_port = metadata.local_addr().map_err(|e| e.to_string())?.port();
    let audio_port = audio.local_addr().map_err(|e| e.to_string())?.port();
    drop((metadata, audio));
    let password = format!("fixture-{}-{}", std::process::id(), metadata_port);
    let mut config = mc_server_configuration {
        metadata_enabled: true,
        audio_enabled: true,
        ipv6: false,
        synchronous_transcoding: false,
        metadata_port,
        audio_port,
        cache_count: 0,
        active_transcode_limit: 4,
        password: view(&password),
    };
    require("Start fixture server", unsafe {
        mc_server_configure(&config)
    })?;
    let result = (|| {
        c.filter.clear();
        c.facets = Default::default();
        c.connect(&Server {
            host: "127.0.0.1".into(),
            password: password.clone(),
            metadata_port,
            audio_port,
            ..Default::default()
        })?;
        until(c, ui, "fixture remote catalog", |c| {
            c.using_remote && !c.searching && c.count() == 72 && !c.facets_loading()
        })?;
        c.facets[0].selected = Some(
            c.facets[0]
                .choices
                .iter()
                .find(|v| v.name == "Electronic")
                .ok_or("Fixture genre missing")?
                .clone(),
        );
        c.refresh()?;
        until(c, ui, "fixture remote genre", |c| {
            !c.searching && c.count() == 24 && !c.facets_loading()
        })?;
        if c.facets[1].choices.len() != 1 || c.facets[1].choices[0].name != "Artist 002" {
            return Err("Remote contextual categories did not narrow with genre.".into());
        }
        c.filter = "Track 01".into();
        c.refresh()?;
        until(c, ui, "fixture remote text and genre facets", |c| {
            !c.searching && c.count() == 3 && !c.facets_loading()
        })?;
        if c.facets[1].choices.len() != 1 || c.facets[2].choices.len() != 3 {
            return Err(
                "Remote contextual categories lost their IDs during text filtering.".into(),
            );
        }
        c.filter.clear();
        c.refresh()?;
        until(c, ui, "restore fixture remote genre", |c| {
            !c.searching && c.count() == 24 && !c.facets_loading()
        })?;
        until(c, ui, "fixture remote page", |c| c.row(0).is_some())?;
        c.play(0, c.ids()[0])?;
        until(c, ui, "fixture streamed playback", |c| {
            c.snapshot.state == MC_PLAYBACK_PLAYING
        })?;
        /* exercise remote artwork through the real thumbnail service, then leave
        the album and return to prove the source-scoped disk entry is reused. */
        until(c, ui, "fixture remote artwork", |c| c.artwork.is_some())?;
        c.play(8, c.ids()[8])?;
        until(c, ui, "fixture next album artwork", |c| {
            c.playing.album.ends_with("Album 02") && c.artwork.is_some()
        })?;
        c.play(0, c.ids()[0])?;
        until(c, ui, "fixture cached remote artwork", |c| {
            c.playing.album.ends_with("Album 01")
                && c.artwork.is_some()
                && c.artwork_check_state().2
        })?;
        c.control(MC_PLAYBACK_STOP, 0.0)?;
        until(c, ui, "stop fixture stream", |c| {
            c.snapshot.state == MC_PLAYBACK_STOPPED
        })?;
        c.disconnect()?;
        until(c, ui, "restore fixture local", |c| {
            !c.using_remote && !c.searching && c.count() == 72
        })?;
        println!(
            "ok: authenticated loopback metadata, contextual facets, HTTP audio, disk artwork cache and disconnect"
        );
        Ok(())
    })();
    config.metadata_enabled = false;
    config.audio_enabled = false;
    let stopped = require("Stop fixture server", unsafe {
        mc_server_configure(&config)
    });
    result.and(stopped)
}
