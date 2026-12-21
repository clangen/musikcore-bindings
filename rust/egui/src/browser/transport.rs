use super::*;

impl Browser {
    pub(super) fn meter(&mut self, ui: &mut Ui) {
        let now = Instant::now();
        let elapsed = now.duration_since(self.spectrum_at);
        let playing = self.library.playback_state.transport_state
            == ::musikcore::PlaybackTransportState::Playing;
        if elapsed >= SPECTRUM_INTERVAL || self.spectrum.levels.is_empty() {
            let frame = if playing {
                self.library.core().visualizers().spectrum().ok()
            } else {
                None
            };
            self.spectrum.update(
                ui.available_width(),
                frame.as_ref().map(|frame| (&frame.bins, frame.sample_rate_hz)),
                elapsed.as_secs_f32(),
            );
            self.spectrum_at = now;
        }
        let (rect, _) = ui.allocate_exact_size(vec2(ui.available_width(), 26.0), Sense::hover());
        let bands = self.spectrum.levels.len();
        if bands > 0 {
            const SEGMENTS: usize = 8;
            let scale = ui.ctx().pixels_per_point();
            let snap = |value: f32| (value * scale).round() / scale;
            let width = rect.width() / bands as f32;
            let segment_width = snap((width - 3.0).max(1.0));
            let segment_height = snap(2.0).max(1.0 / scale);
            let pitch = segment_height + snap(1.0).max(1.0 / scale);
            let stack_height = (SEGMENTS - 1) as f32 * pitch + segment_height;
            let baseline = snap(rect.center().y + stack_height / 2.0);
            for (band, level) in self.spectrum.levels.iter().enumerate() {
                let active = (level * SEGMENTS as f32).ceil() as usize;
                let left = snap(rect.left() + band as f32 * width + (width - segment_width) / 2.0);
                for row in 0..SEGMENTS {
                    let color = if row == 7 {
                        RED
                    } else if row >= 5 {
                        PLAYING
                    } else {
                        ACCENT
                    };
                    let min = pos2(left, baseline - segment_height - row as f32 * pitch);
                    ui.painter().rect_filled(
                        Rect::from_min_size(min, vec2(segment_width, segment_height)),
                        0.0,
                        if row < active {
                            color
                        } else {
                            color.gamma_multiply(0.13)
                        },
                    );
                }
            }
        }
        if playing || self.spectrum.levels.iter().any(|v| *v > 0.0) {
            ui.ctx().request_repaint_after(SPECTRUM_INTERVAL);
        }
    }
    pub(super) fn transport(&mut self, ui: &mut Ui) {
        let playback_state = self.library.playback_state;
        let now = self.library.playing.clone();
        let geometry = crate::geometry::Transport::new(ui.available_rect_before_wrap(), now.id > 0);
        let texture = self.library.artwork.texture.as_ref().map(|image| image.id());
        if texture != self.artwork_texture {
            self.artwork_texture = texture;
            self.artwork_appeared = Instant::now();
        }
        if now.id > 0 {
            ui.painter().rect_filled(geometry.artwork, 6, TILE);
            widgets::glyph(
                ui.painter(),
                geometry.artwork.center(),
                Icon::Note,
                MUTED.gamma_multiply(0.5),
                24.0,
            );
            if let Some(artwork) = &self.library.artwork.texture {
                let fade = if self.reduced_motion {
                    1.0
                } else {
                    (self.artwork_appeared.elapsed().as_secs_f32() / 0.18).min(1.0)
                };
                ui.put(
                    geometry.artwork,
                    egui::Image::new(artwork)
                        .fit_to_exact_size(vec2(54.0, 54.0))
                        .corner_radius(6)
                        .tint(Color32::WHITE.gamma_multiply(fade)),
                );
                if fade < 1.0 {
                    ui.ctx().request_repaint();
                }
            }
        }
        let state = if playback_state.stream == ::musikcore::StreamState::OpenFailed {
            "Playback failed"
        } else if playback_state.stream == ::musikcore::StreamState::Buffering {
            "Buffering…"
        } else if playback_state.transport_state == ::musikcore::PlaybackTransportState::Playing {
            "Playing"
        } else if playback_state.transport_state == ::musikcore::PlaybackTransportState::Paused {
            "Paused"
        } else {
            "Ready to play"
        };
        let mut job = egui::text::LayoutJob::default();
        let mut append = |text: &str, color: Color32, bold: bool, italics: bool| {
            job.append(
                text,
                0.0,
                egui::TextFormat {
                    font_id: if bold {
                        widgets::bold(13.0)
                    } else {
                        FontId::proportional(13.0)
                    },
                    color,
                    italics,
                    ..Default::default()
                },
            );
        };
        append(state, MUTED, false, false);
        if !now.title.is_empty() {
            append(&format!(" {}", now.title), ACCENT, true, false);
        }
        if !now.artist.is_empty() {
            append(" by ", MUTED, false, false);
            append(&now.artist, TEXT, true, false);
        }
        if !now.album.is_empty() {
            append(" from ", MUTED, false, false);
            append(&now.album, TEXT, false, true);
        }
        /* explicit wrapping and clipping prevent unbroken metadata from widening
        its UI child and stealing the transport's independent control budgets. */
        job.wrap.max_width = geometry.metadata.width();
        job.wrap.max_rows = 2;
        job.wrap.break_anywhere = false;
        let galley = ui.painter().layout_job(job);
        ui.painter().with_clip_rect(geometry.metadata.intersect(ui.clip_rect())).galley(
            pos2(geometry.metadata.left(), geometry.metadata.center().y - galley.size().y / 2.0),
            galley,
            TEXT,
        );
        ui.interact(geometry.status, Id::unique("now-playing-details"), Sense::hover())
            .on_hover_text(format!("{state}\n{}\n{}\n{}", now.title, now.artist, now.album));

        ui.scope_builder(
            UiBuilder::new()
                .max_rect(geometry.buttons)
                .layout(Layout::left_to_right(Align::Center)),
            |ui| {
                ui.set_clip_rect(geometry.center.intersect(ui.clip_rect()));
                ui.spacing_mut().item_spacing.x = 8.0;
                for (command, icon, label, active, primary, width) in [
                    (
                        ::musikcore::PlaybackCommand::ToggleShuffle,
                        Icon::Shuffle,
                        if playback_state.shuffled {
                            "Shuffle on"
                        } else {
                            "Shuffle off"
                        },
                        playback_state.shuffled,
                        false,
                        38.0,
                    ),
                    (
                        ::musikcore::PlaybackCommand::Previous,
                        Icon::Previous,
                        "Previous track",
                        false,
                        false,
                        38.0,
                    ),
                    (
                        ::musikcore::PlaybackCommand::TogglePause,
                        if playback_state.transport_state
                            == ::musikcore::PlaybackTransportState::Playing
                        {
                            Icon::Pause
                        } else {
                            Icon::Play
                        },
                        if playback_state.transport_state
                            == ::musikcore::PlaybackTransportState::Playing
                        {
                            "Pause"
                        } else {
                            "Play"
                        },
                        false,
                        true,
                        54.0,
                    ),
                    (
                        ::musikcore::PlaybackCommand::Next,
                        Icon::Next,
                        "Next track",
                        false,
                        false,
                        38.0,
                    ),
                    (
                        ::musikcore::PlaybackCommand::ToggleRepeat,
                        if playback_state.repeat == ::musikcore::RepeatMode::Track {
                            Icon::RepeatOne
                        } else {
                            Icon::Repeat
                        },
                        match playback_state.repeat {
                            ::musikcore::RepeatMode::Track => "Repeat track",
                            ::musikcore::RepeatMode::List => "Repeat queue",
                            _ => "Repeat off",
                        },
                        playback_state.repeat != ::musikcore::RepeatMode::Off,
                        false,
                        38.0,
                    ),
                ] {
                    if icon_button(ui, icon, label, active, primary, width).clicked() {
                        if command == ::musikcore::PlaybackCommand::TogglePause
                            && playback_state.transport_state
                                == ::musikcore::PlaybackTransportState::Stopped
                            && self.library.count() > 0
                        {
                            self.pending_play = Some((
                                self.library.browse.revision,
                                self.selected.focus.unwrap_or(0),
                            ));
                        } else {
                            let result = self
                                .playback
                                .borrow_mut()
                                .control(command)
                                .map_err(|e| e.to_string());
                            self.library.action(result);
                        }
                    }
                }
            },
        );
        ui.scope_builder(
            UiBuilder::new().max_rect(geometry.seek).layout(Layout::left_to_right(Align::Center)),
            |ui| {
                ui.set_clip_rect(geometry.seek.intersect(ui.clip_rect()));
                let label_width = if playback_state.duration.unwrap_or(0.0) >= 3600.0 {
                    56.0
                } else {
                    44.0
                };
                let elapsed = Rect::from_min_size(geometry.seek.min, vec2(label_width, 24.0));
                let total = Rect::from_min_size(
                    pos2(geometry.seek.right() - label_width, geometry.seek.top()),
                    vec2(label_width, 24.0),
                );
                clipped_text(
                    ui.painter(),
                    elapsed,
                    &model::time(playback_state.position),
                    MUTED,
                    12.0,
                    true,
                );
                clipped_text(
                    ui.painter(),
                    total,
                    &model::time(playback_state.duration.unwrap_or(0.0)),
                    MUTED,
                    12.0,
                    false,
                );
                let rail = Rect::from_min_max(
                    pos2(elapsed.right() + 4.0, elapsed.top()),
                    pos2(total.left() - 4.0, total.bottom()),
                );
                ui.scope_builder(UiBuilder::new().max_rect(rail), |ui| {
                    let mut position = playback_state.position;
                    if widgets::slider(
                        ui,
                        rail.width(),
                        &mut position,
                        playback_state.duration.unwrap_or(0.0).max(1.0),
                        playback_state.duration.unwrap_or(0.0) > 0.0,
                        "Playback position",
                    )
                    .changed()
                    {
                        let result = Duration::try_from_secs_f64(position)
                            .map_err(|e| e.to_string())
                            .and_then(|position| {
                                self.playback
                                    .borrow_mut()
                                    .control(::musikcore::PlaybackCommand::SeekTo(position))
                                    .map_err(|e| e.to_string())
                            });
                        self.library.action(result);
                    }
                });
            },
        );
        let volume = geometry.volume;
        let rail_width = (volume.width() - 54.0).min(100.0);
        let rail = Rect::from_center_size(
            pos2(volume.right() - rail_width / 2.0, volume.center().y),
            vec2(rail_width, 24.0),
        );
        let mute =
            Rect::from_center_size(pos2(rail.left() - 28.0, volume.center().y), vec2(38.0, 28.0));
        ui.scope_builder(UiBuilder::new().max_rect(mute), |ui| {
            if icon_button(
                ui,
                if playback_state.muted {
                    Icon::Muted
                } else {
                    Icon::Volume
                },
                if playback_state.muted {
                    "Unmute"
                } else {
                    "Mute"
                },
                playback_state.muted,
                false,
                38.0,
            )
            .clicked()
            {
                let result = self
                    .playback
                    .borrow_mut()
                    .control(::musikcore::PlaybackCommand::ToggleMute)
                    .map_err(|e| e.to_string());
                self.library.action(result);
            }
        });
        ui.scope_builder(UiBuilder::new().max_rect(rail), |ui| {
            let mut value = playback_state.volume;
            if widgets::slider(ui, rail.width(), &mut value, 1.0, true, "Volume").changed() {
                let result =
                    ::musikcore::Volume::new(value).map_err(|e| e.to_string()).and_then(|volume| {
                        self.playback
                            .borrow_mut()
                            .control(::musikcore::PlaybackCommand::SetVolume(volume))
                            .map_err(|e| e.to_string())
                    });
                self.library.action(result);
            }
        });
    }
}
