/* GPU captures use the real SDK and isolated fixture/remote profiles. selecting
an editor here is test setup; normal builds contain none of these entry points. */
use super::*;
impl Browser {
    /* select the requested reference state using the same adapters as the UI. */
    pub(super) fn prepare_capture(&mut self, ctx: &egui::Context) -> Result<()> {
        if std::env::var_os("MUSIKCUBE_CAPTURE_TO").is_none() {
            return Ok(());
        }
        self.reveal_startup_track = false;
        let view = std::env::var("MUSIKCUBE_CAPTURE_VIEW").unwrap_or_else(|_| "library".into());
        if view.starts_with("remote") {
            let server = crate::settings::Server::load()?.ok_or("No saved remote for capture")?;
            self.catalog.connect(&server)?;
            self.capture_wait(ctx, |c| {
                c.using_remote
                    && !c.browse.searching
                    && !c.categories_loading()
                    && c.row(0).is_some()
            })?;
            self.dialogs.open = None;
        }
        match view.as_str() {
            "search" => {
                self.catalog.browse.filter = "Artist 002".into();
                self.catalog.refresh()?;
                self.capture_wait(ctx, |c| {
                    !c.browse.searching && !c.categories_loading() && c.row(0).is_some()
                })?;
            }
            "playing" | "selected-playing" | "queue" | "remote-playing" => {
                self.catalog.play(0, self.catalog.ids()[0])?;
                self.capture_wait(ctx, |c| {
                    c.playback_state.transport_state == ::musikcore::PlaybackTransportState::Playing
                })?;
                self.selected.clear();
                if view != "playing" {
                    self.selected.select(0, false, false);
                }
                self.selection_revision = self.catalog.browse.revision;
                if view == "queue" {
                    self.catalog.navigate(Page::Queue)?;
                }
            }
            "categories" => {
                self.capture_wait(ctx, |c| !c.browse.searching && !c.categories_loading())?;
                for field in [0, 1, 2] {
                    let choice = self.catalog.browse.categories[field]
                        .choices
                        .values()
                        .next()
                        .ok_or("Missing fixture category")?
                        .clone();
                    self.catalog.select_category(field, Some(choice));
                    self.catalog.refresh()?;
                    self.capture_wait(ctx, |c| !c.browse.searching && !c.categories_loading())?;
                }
            }
            "folders" => self.dialogs.folders(),
            "equalizer" => self.dialogs.equalizer(self.catalog.core())?,
            "visualizers" => self.dialogs.visualizers(self.catalog.core())?,
            "settings" => self.dialogs.settings(self.catalog.core())?,
            "server" => self.dialogs.remote(),
            "new-playlist" => self.begin_playlist_edit(None, String::new()),
            _ => {}
        }
        crate::capture::prepare(&mut self.catalog, ctx)?;
        Ok(())
    }
    /* stress metadata wrapping without mutating files or an actual playback session. */
    pub(super) fn apply_capture_fixture(&mut self) {
        if std::env::var("MUSIKCUBE_CAPTURE_VIEW").as_deref() == Ok("long-metadata") {
            self.catalog.playing=crate::model::Row {id:1,title:"An exceptionally long track title — with words and anunbrokenidentifierthatmustneverpushtransportcontrolsaway".repeat(2),artist:"Artist with an exceptionally long name".into(),album:"A long album title that should wrap and truncate gracefully".into(),duration:3601.0,..Default::default()};
            self.catalog.playback_state.duration = Some(3601.0);
            self.catalog.playback_state.position = 75.0;
        }
    }
    /* bound capture setup while allowing asynchronous remote and metadata reads. */
    fn capture_wait(
        &mut self,
        ctx: &egui::Context,
        predicate: impl Fn(&Catalog) -> bool,
    ) -> Result<()> {
        let deadline = Instant::now() + Duration::from_secs(20);
        while Instant::now() < deadline {
            self.catalog.dispatch(ctx)?;
            if self.catalog.count() > 0 {
                self.catalog.viewport(0..self.catalog.count().min(40), ctx);
            }
            if predicate(&self.catalog) {
                return Ok(());
            }
            if let Some(notice) = self.catalog.notice.as_ref().filter(|n| n.error) {
                return Err(notice.text.clone());
            }
            std::thread::park_timeout(Duration::from_millis(5));
        }
        Err("Timed out preparing capture view.".into())
    }
}
