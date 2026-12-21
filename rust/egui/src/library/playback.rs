use super::*;

impl Library {
    pub(super) fn queue(&self) -> Result<Queue> {
        self.playback()?.borrow().queue().map_err(|e| e.to_string())
    }

    pub(super) fn refresh_queue(&mut self) -> Result<()> {
        let queue = self.queue()?;
        if self.window.tracks.is_some()
            && self.queue_snapshot.as_ref().is_some_and(|old| queue.same_rows(old))
        {
            self.queue_snapshot = Some(queue);
            return Ok(());
        }
        match queue.tracks() {
            Ok(tracks) => self.adopt(tracks),
            Err(error) if error.kind == ::musikcore::ErrorKind::NotFound => {
                self.window.ids.clear();
                self.window.rows.clear();
                self.window.tracks = None;
            }
            Err(error) => return Err(error.to_string()),
        }
        self.queue_snapshot = Some(queue);
        Ok(())
    }

    pub fn play(&mut self, row: usize, expected: i64) -> Result<()> {
        if self.window.ids.get(row).copied() != Some(expected) {
            return Err("The track list changed. Select the track again.".into());
        }
        if self.browse.page == View::Queue {
            let queue = self.queue()?;
            self.validate_queue(&queue)?;
            self.playback()?.borrow_mut().play_row(&queue, row).map_err(|e| e.to_string())?;
        } else {
            self.playback()?
                .borrow_mut()
                .play(self.window.tracks.as_ref().ok_or("No track result")?, row)
                .map_err(|e| e.to_string())?;
        }
        Ok(())
    }

    pub(super) fn validate_queue(&self, queue: &Queue) -> Result<()> {
        if !self.queue_snapshot.as_ref().is_some_and(|shown| queue.same_rows(shown)) {
            return Err("The queue changed. Try the action again.".into());
        }
        Ok(())
    }

    pub(super) fn play_result(&mut self, tracks: &Tracks) -> Result<()> {
        self.playback()?.borrow_mut().play(tracks, 0).map_err(|e| e.to_string())?;
        Ok(())
    }
    pub(super) fn selection_origin(&self) -> Result<::musikcore::Library> {
        if self.browse.page == View::Queue {
            self.validate_queue(&self.queue()?)?;
        }
        self.window
            .tracks
            .as_ref()
            .ok_or("No track selection")?
            .track(0)
            .and_then(|track| track.library())
            .map_err(|error| error.to_string())
    }

    pub fn check_playlist_selection(&self) -> Result<()> {
        if !self.selection_origin()?.same_library(self.library()) {
            return Err("Choose a playlist in the tracks’ own library.".into());
        }
        Ok(())
    }

    pub(super) fn selection(&self, ids: &[i64]) -> Result<Tracks> {
        self.selection_origin()?.make_tracks(ids).map_err(|error| error.to_string())
    }

    pub fn play_ids(&mut self, ids: &[i64]) -> Result<()> {
        let tracks = self.selection(ids)?;
        self.play_result(&tracks)
    }
    pub fn queue_ids(&mut self, ids: &[i64], position: ::musikcore::InsertPosition) -> Result<()> {
        let result = self.selection(ids)?;
        self.insert(&result, position)
    }
    pub(super) fn insert(
        &mut self,
        tracks: &Tracks,
        position: ::musikcore::InsertPosition,
    ) -> Result<()> {
        self.playback()?.borrow_mut().insert(tracks, position).map_err(|e| e.to_string())?;
        Ok(())
    }
    pub fn remove_rows(&mut self, rows: &[usize]) -> Result<()> {
        self.validate_rows(rows)?;
        match self.browse.page {
            View::Queue => {
                let queue = self.queue()?;
                self.validate_queue(&queue)?;
                /* each removal changes the queue revision. refresh the snapshot
                for the next position; remove backwards to keep positions valid. */
                for row in rows.iter().rev() {
                    let queue = self.queue()?;
                    self.playback()?
                        .borrow_mut()
                        .remove_row(&queue, *row)
                        .map_err(|e| e.to_string())?;
                }
                Ok(())
            }
            View::Playlist(id) => {
                if self.writing() {
                    return Err("Wait for the current playlist edit to finish.".into());
                }
                if !self.manual_target(id) {
                    return Err("Smart playlist membership is determined by its rules.".into());
                }
                let playlist = self.playlist_id(id)?;
                self.request(
                    Kind::Write("Tracks removed.".into()),
                    |c, done| c.library().remove_playlist_rows(c.core(), &playlist, rows, done),
                    |_| Payload::Written,
                )?;
                Ok(())
            }
            _ => Ok(()),
        }
    }
    pub(super) fn validate_rows(&self, rows: &[usize]) -> Result<()> {
        if rows.is_empty()
            || rows.windows(2).any(|pair| pair[0] >= pair[1])
            || rows.last().is_some_and(|row| *row >= self.count())
        {
            return Err("The track selection changed. Select the tracks again.".into());
        }
        Ok(())
    }
    pub fn reorder_rows(&mut self, rows: &[usize], insertion: usize) -> Result<Vec<usize>> {
        self.validate_rows(rows)?;
        let mut ids = self.window.ids.clone();
        let positions =
            model::move_rows(&mut ids, rows, insertion).ok_or("Invalid drop position")?;
        match self.browse.page {
            View::Playlist(id) => {
                if self.writing() {
                    return Err("Wait for the current playlist edit to finish.".into());
                }
                if !self.manual_target(id) {
                    return Err("Smart playlist membership is determined by its rules.".into());
                }
                let playlist = self.playlist_id(id)?;
                self.request(
                    Kind::Write(String::new()),
                    |c, done| {
                        c.library().move_playlist_rows(c.core(), &playlist, rows, insertion, done)
                    },
                    |_| Payload::Written,
                )?;
            }
            View::Queue => {
                let queue = self.queue()?;
                self.validate_queue(&queue)?;
                let mut current: Vec<_> = (0..self.count()).collect();
                let mut moves: Vec<_> =
                    rows.iter().copied().zip(positions.iter().copied()).collect();
                /* move the trailing selected row first when shifting right,
                so later moves cannot displace a row already put in its slot. */
                if positions[0] >= rows[0] {
                    moves.reverse();
                }
                for (original, target) in moves {
                    let from =
                        current.iter().position(|row| *row == original).expect("selected row");
                    if from != target {
                        let queue = self.queue()?;
                        self.playback()?
                            .borrow_mut()
                            .move_row(&queue, from, target)
                            .map_err(|e| e.to_string())?;
                        model::move_row(&mut current, from, target);
                    }
                }
                self.cancel_query();
                self.refresh_queue()?;
            }
            _ => return Err("Only queues and playlists can be reordered.".into()),
        }
        Ok(positions)
    }
    pub(super) fn playback(&self) -> Result<Rc<RefCell<::musikcore::Playback>>> {
        self.playback.upgrade().ok_or_else(|| "Playback session is closed.".into())
    }

    pub fn update_player(&mut self) {
        let Some(playback) = self.playback.upgrade() else {
            return;
        };
        if let Ok(playback_state) = playback.borrow().state() {
            self.playback_state = playback_state;
        }
        self.playing = playback
            .borrow()
            .current_metadata()
            .ok()
            .and_then(|page| {
                let row = page.row(0)?;
                let text = |key| row.get_named(key).ok().flatten().unwrap_or_default().to_owned();
                Some(Row {
                    id: row.id(),
                    source_id: text(track_fields::SOURCE_ID).parse().ok(),
                    title: text(track_fields::TITLE),
                    artist: text(track_fields::ARTIST),
                    album: text(track_fields::ALBUM),
                    duration: text(track_fields::DURATION).parse().unwrap_or(0.0),
                    genre: text(track_fields::GENRE),
                })
            })
            .unwrap_or_default();
        self.playback_key = playback
            .borrow()
            .current_track()
            .and_then(|track| track.library())
            .ok()
            .and_then(|origin| {
                if origin.same_library(&self.local) {
                    Some(Self::local_key())
                } else {
                    self.connections
                        .sessions
                        .values()
                        .flatten()
                        .find(|remote| remote.view().is_some_and(|view| origin.same_library(view)))
                        .map(|remote| remote.key.clone())
                }
            });
    }

    pub(super) fn update_cover(&mut self) -> Result<()> {
        let identity =
            (self.playback_key.clone(), self.playing.album.clone(), self.playing.artist.clone());
        if identity == self.artwork.track {
            return Ok(());
        }
        self.artwork.track = identity;
        self.artwork.revision += 1;
        self.artwork.id = 0;
        self.artwork.pending = false;
        self.artwork.texture = None;
        self.artwork.library = None;
        if self.playing.id == 0 {
            return Ok(());
        }
        /* artwork follows the playing track's library, even while browsing
        another source. IDs must never cross library generations. */
        let Ok(track) = self.playback()?.borrow().current_track() else {
            return Ok(());
        };
        self.artwork.library = Some(track.library().map_err(|error| error.to_string())?);
        let epoch = self.artwork.revision;
        self.request(
            Kind::CoverId(epoch),
            move |c, done| track.read(c.core(), &[track_fields::THUMBNAIL_ID], done),
            |page| {
                Payload::CoverId(
                    page.row(0)
                        .and_then(|row| row.get(0).ok().flatten())
                        .and_then(|value| value.parse().ok())
                        .unwrap_or(0),
                )
            },
        )?;
        Ok(())
    }
    pub(super) fn request_cover(&mut self, ui: &egui::Context, id: i64) -> Result<()> {
        if id <= 0 {
            return Ok(());
        }
        self.artwork.id = id;
        let source = self.playback_key.as_deref();
        let key = source.map(|source| {
            format!(
                "{}:{}:{}:{}:{}:{}:{}",
                source.len(),
                source,
                id,
                self.playing.album.len(),
                self.playing.album,
                self.playing.artist.len(),
                self.playing.artist
            )
        });
        self.artwork.key = key;
        if let Some(key) = &self.artwork.key {
            self.artwork.cache.read(key, self.artwork.revision, id, ui);
        } else {
            self.fetch_cover(id, self.artwork.revision)?;
        }
        self.artwork.pending = true;
        Ok(())
    }
    pub(super) fn fetch_cover(&mut self, id: i64, epoch: u64) -> Result<()> {
        self.request(
            Kind::Thumbnail(id, epoch),
            |c, done| {
                c.artwork.library.as_ref().expect("artwork library").thumbnail(c.core(), id, done)
            },
            Payload::Image,
        )?;
        Ok(())
    }
}
