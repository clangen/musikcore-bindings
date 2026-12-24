use super::*;

impl Browser {
    pub(super) fn begin_playlist_edit(&mut self, target: Option<i64>, name: String) {
        self.category_focus = None;
        self.playlist_draft = Some(PlaylistDraft {
            target,
            name,
            revision: self.library.source_revision(),
            source: self.library.browse.source.clone(),
            first_frame: true,
        });
    }
    pub(super) fn playlist_editor(&mut self, ui: &mut Ui) {
        let draft = self.playlist_draft.as_mut().expect("playlist draft");
        let response = ui.add_sized(
            vec2(ui.available_width(), 34.0),
            egui::TextEdit::singleline(&mut draft.name)
                .id(Id::unique("inline-playlist"))
                .align(egui::Align2::LEFT_CENTER)
                .hint_text("Playlist name"),
        );
        if draft.first_frame {
            response.request_focus();
            response.scroll_to_me(Some(Align::Center));
            draft.first_frame = false;
        }
        let enter =
            ui.input_mut(|input| input.consume_key(egui::Modifiers::NONE, egui::Key::Enter));
        let escape =
            ui.input_mut(|input| input.consume_key(egui::Modifiers::NONE, egui::Key::Escape));
        if enter && (draft.name.trim().is_empty() || self.library.writing()) {
            response.request_focus();
        }
        if escape || response.lost_focus() && !enter {
            self.playlist_draft = None;
        } else if enter && !draft.name.trim().is_empty() && !self.library.writing() {
            let result = if let Some(id) = draft.target {
                self.library.rename(id, draft.name.trim())
            } else {
                self.library.create_playlist(draft.name.trim(), &[], "Playlist created.")
            };
            if result.is_ok() {
                self.playlist_draft = None;
            }
            self.library.action(result);
        }
    }
    pub(super) fn sidebar(&mut self, ui: &mut Ui) {
        ui.spacing_mut().item_spacing = vec2(4.0, 4.0);
        self.search_field(ui, self.library.remote_loading());
        ui.add_space(6.);
        ui.label(RichText::new("Sources").color(MUTED));
        if matches!(
            self.library.index_state,
            ::musikcore::IndexerState::Indexing | ::musikcore::IndexerState::Stopping
        ) {
            ui.label(
                RichText::new(format!("Indexing · {}", self.library.index_updates)).color(MUTED),
            );
        }
        let loading = self.library.remote_loading();
        let mut source = self.library.browse.source.clone();
        let source_label = source
            .as_ref()
            .and_then(|id| self.library.browse.sources.iter().find(|entry| &entry.id == id))
            .map_or("All sources", |entry| source_name(&entry.label));
        let mut all_sources_clicked = false;
        ui.add_enabled_ui(!loading && !self.library.browse.sources_loading, |ui| {
            egui::ComboBox::from_id_salt("library-source")
                .width(ui.available_width())
                .selected_text(source_label)
                .show_ui(ui, |ui| {
                    all_sources_clicked =
                        ui.selectable_value(&mut source, None, "All sources").clicked();
                    for entry in &self.library.browse.sources {
                        ui.selectable_value(
                            &mut source,
                            Some(entry.id.clone()),
                            source_name(&entry.label),
                        );
                    }
                });
        });
        if all_sources_clicked {
            self.library.reset_library_filters();
            self.search_at = None;
            self.restore_categories = true;
            if source == self.library.browse.source {
                self.navigate(Page::Library);
            }
        }
        if source != self.library.browse.source {
            let result = self.library.select_library_source(source);
            self.library.action(result);
            if self.library.browse.source_changed {
                self.selected.clear();
                self.scroll_to = Some(0);
            }
        }
        ui.add_space(4.0);
        if widgets::nav(
            ui,
            Icon::Note,
            "Browse",
            loading || self.library.browse.page == Page::Library,
        )
        .clicked()
            && !loading
        {
            self.library.reset_library_filters();
            self.search_at = None;
            self.restore_categories = true;
            self.navigate(Page::Library);
        }
        let queue = widgets::nav(
            ui,
            Icon::Queue,
            "Play queue",
            !loading && self.library.browse.page == Page::Queue,
        );
        let source = self.library.source_revision();
        let tracks = queue.dnd_hover_payload::<DraggedTrack>();
        let playlist = queue.dnd_hover_payload::<DraggedPlaylist>();
        if tracks.is_some() || playlist.is_some() {
            let valid = playlist.as_ref().is_some_and(|p| p.source == source)
                || tracks.as_ref().is_some_and(|drag| {
                    drag.source == source
                        && (drag.category.is_some()
                            || (drag.page != Page::Queue
                                && drag.page == self.library.browse.page
                                && drag.revision == self.library.browse.revision))
                });
            if !loading && valid && self.library.playback_ready() {
                ui.ctx().set_cursor_icon(egui::CursorIcon::Copy);
                ui.painter().rect_filled(queue.rect, 4, DROP_TARGET.gamma_multiply(0.15));
                if playlist.is_some() {
                    if let Some(drag) = queue.dnd_release_payload::<DraggedPlaylist>() {
                        let result = self.library.queue_playlist(drag.id);
                        self.library.playback_action(result);
                    }
                } else if let Some(drag) = queue.dnd_release_payload::<DraggedTrack>() {
                    let result = if let Some(query) = &drag.category {
                        self.library.run_category(
                            query.clone(),
                            CategoryAction::Queue(::musikcore::InsertPosition::Append),
                        )
                    } else {
                        self.library.queue_rows(&drag.rows, ::musikcore::InsertPosition::Append)
                    };
                    self.library.playback_action(result);
                }
            } else {
                ui.ctx().set_cursor_icon(egui::CursorIcon::NotAllowed);
            }
        }
        if queue.secondary_clicked() {
            self.queue_menu = self.library.queue().ok().filter(|queue| !queue.is_empty());
        }
        if let Some(shown) = &self.queue_menu {
            queue.context_menu(|ui| {
                ui.spacing_mut().button_padding.x = MENU_HORIZONTAL_PADDING;
                if ui.button("Clear play queue").clicked() {
                    let result = self.library.clear_queue(shown);
                    self.library.playback_action(result);
                    ui.close();
                }
            });
            if !queue.context_menu_opened() {
                self.queue_menu = None;
            }
        }
        if queue.clicked() && !loading {
            self.navigate(Page::Queue);
        }
        if widgets::nav(ui, Icon::Server, "Server settings", false).clicked() {
            self.dialogs.local_server(&mut self.library);
        }
        ui.add_space(8.0);
        let can_create = !loading && !self.library.writing();
        let smart_enabled = can_create && self.library.supports_smart_playlists();
        ui.horizontal(|ui| {
            ui.label(RichText::new("Playlists").color(MUTED));
            ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                if !can_create {
                    ui.disable();
                }
                let (_, rect) = ui.allocate_space(vec2(36.0, 26.0));
                let add = round_button(
                    ui,
                    rect,
                    Symbol::Add,
                    "New playlist",
                    can_create,
                    Id::unique("new-playlist"),
                );
                egui::Popup::menu(&add).align(egui::RectAlign::BOTTOM_END).show(|ui| {
                    ui.spacing_mut().button_padding.x = MENU_HORIZONTAL_PADDING;
                    if ui.button("Regular playlist").clicked() {
                        self.begin_playlist_edit(None, String::new());
                    }
                    if ui.add_enabled(smart_enabled, egui::Button::new("Smart playlist")).clicked()
                    {
                        self.playlist_draft = None;
                        self.dialogs.smart = Some(crate::smart::Editor::new(&self.library, None));
                    }
                });
            });
        });
        let playlist_height = ui.available_height().max(20.0);
        let playlists = if loading {
            Vec::new()
        } else {
            self.library.browse.playlists.clone()
        };
        egui::ScrollArea::vertical()
            .id_salt(("sidebar-playlists", self.library.profiles().selected))
            .max_height(playlist_height)
            .show(ui, |ui| {
                if self.playlist_draft.as_ref().is_some_and(|draft| draft.target.is_none()) {
                    self.playlist_editor(ui);
                }
                for playlist in playlists {
                    if self
                        .playlist_draft
                        .as_ref()
                        .is_some_and(|draft| draft.target == Some(playlist.id.as_raw()))
                    {
                        self.playlist_editor(ui);
                        continue;
                    }
                    let selected = self.library.browse.page == Page::Playlist(playlist.id.as_raw());
                    let (rect, response) = ui.allocate_exact_size(
                        vec2(ui.available_width(), 34.0),
                        Sense::click_and_drag(),
                    );
                    response.widget_info(|| {
                        egui::WidgetInfo::selected(
                            egui::Role::ListBoxOption,
                            ui.is_enabled(),
                            selected,
                            &playlist.name,
                        )
                    });
                    let library_revision = self.library.source_revision();
                    if response.drag_started() {
                        response.dnd_set_drag_payload(DraggedPlaylist {
                            source: library_revision,
                            id: playlist.id.as_raw(),
                        });
                    }
                    let revision = self.library.browse.revision;
                    let page = self.library.browse.page;
                    let smart = playlist.kind == ::musikcore::PlaylistKind::Smart;
                    let writable = !smart && !self.library.writing();
                    let owner = playlist.source.as_ref().map(|source| source.as_raw());
                    let allowed = |drag: &DraggedTrack| {
                        drag.playlist_compatible
                            && drag.source == library_revision
                            && (drag.category.is_some()
                                || (drag.page == page && drag.revision == revision))
                            && writable
                            && owner.is_none_or(|id| drag.source_id == Some(id))
                    };
                    let hovering = response.dnd_hover_payload::<DraggedTrack>();
                    if hovering.as_ref().is_some_and(|drag| !allowed(drag)) {
                        ui.ctx().set_cursor_icon(egui::CursorIcon::NotAllowed);
                    }
                    let drag = hovering.filter(|drag| allowed(drag));
                    ui.painter().rect_filled(
                        rect,
                        0,
                        if drag.is_some() {
                            DROP_TARGET
                        } else if selected || response.hovered() {
                            TILE
                        } else {
                            Color32::TRANSPARENT
                        },
                    );
                    if selected && drag.is_none() {
                        ui.painter().rect_stroke(
                            rect.shrink(0.5),
                            0,
                            Stroke::new(1.0, widgets::ACCENT),
                            egui::StrokeKind::Inside,
                        );
                    }
                    widgets::sidebar_label(
                        ui.painter(),
                        rect,
                        if smart {
                            Icon::SmartPlaylist
                        } else {
                            Icon::Playlist
                        },
                        &playlist.name,
                        if drag.is_some() {
                            BASE
                        } else {
                            TEXT
                        },
                    );
                    if response.clicked() {
                        self.navigate(Page::Playlist(playlist.id.as_raw()));
                    }
                    response.context_menu(|ui| {
                        ui.spacing_mut().button_padding.x = MENU_HORIZONTAL_PADDING;
                        if self.library.playback_ready() && ui.button("Add to queue").clicked() {
                            let result = self.library.queue_playlist(playlist.id.as_raw());
                            self.library.playback_action(result);
                            ui.close();
                        }
                        if smart_enabled && smart {
                            if ui.button("Edit rules…").clicked() {
                                self.playlist_draft = None;
                                self.dialogs.smart = Some(crate::smart::Editor::new(
                                    &self.library,
                                    Some(playlist.id.clone()),
                                ));
                                ui.close();
                            }
                            if selected
                                && self
                                    .library
                                    .open_snapshot(playlist.id.as_raw(), revision)
                                    .is_some()
                                && ui.button("Save as regular playlist…").clicked()
                            {
                                self.dialogs.smart =
                                    Some(crate::smart::Editor::copy(&self.library, &playlist));
                                ui.close();
                            }
                            ui.separator();
                        }
                        if ui.button("Rename playlist").clicked() {
                            self.begin_playlist_edit(
                                Some(playlist.id.as_raw()),
                                playlist.name.clone(),
                            );
                            ui.close();
                        }
                        if ui.button("Delete playlist").clicked() {
                            self.dialogs
                                .open(Editor::Delete(playlist.id.as_raw(), playlist.name.clone()));
                            ui.close();
                        }
                    });
                    if let Some(drag) = response.dnd_release_payload::<DraggedTrack>()
                        && allowed(&drag)
                    {
                        self.library.notice = None;
                        let result = if let Some(query) = &drag.category {
                            self.library.run_category(
                                query.clone(),
                                CategoryAction::Append(playlist.id.as_raw()),
                            )
                        } else {
                            self.library.playlist_selection(&drag.rows).and_then(|tracks| {
                                self.library.append_selection(playlist.id.as_raw(), &tracks, false)
                            })
                        };
                        self.library.action(result);
                    }
                }
            });
    }
    pub(super) fn search_field(&mut self, ui: &mut Ui, loading: bool) {
        let (rect, _) = ui.allocate_exact_size(vec2(ui.available_width(), 26.0), Sense::hover());
        let geometry =
            crate::geometry::SearchField::new(rect, !self.library.browse.filter.is_empty());
        ui.painter().rect_filled(geometry.search, 4, TILE);
        ui.painter().rect_stroke(
            geometry.search,
            4,
            Stroke::new(
                1.0,
                if loading || self.library.browse.filter.is_empty() {
                    LINE
                } else {
                    ACCENT
                },
            ),
            egui::StrokeKind::Inside,
        );
        let mut search = ui.new_child(
            UiBuilder::new().max_rect(geometry.search).layout(Layout::left_to_right(Align::Center)),
        );
        let ui = &mut search;
        ui.set_clip_rect(geometry.search);
        ui.spacing_mut().interact_size.y = geometry.input.height();

        if loading {
            let status = "Loading…";
            let mut label = geometry.search.shrink2(vec2(8.0, 0.0));
            if !self.reduced_motion {
                let center = pos2(label.left() + 8.0, label.center().y);
                let spinner = Rect::from_center_size(center, vec2(16.0, 16.0));
                ui.put(spinner, egui::Spinner::new().size(16.0).color(ACCENT));
                label.min.x += 22.0;
            }
            clipped_text(ui.painter(), label, status, MUTED, 13.0, false);
            return;
        }
        let id = egui::Id::unique("library-search");
        let escape = self.dialogs.open.is_none()
            && self.dialogs.smart.is_none()
            && ui.memory(|m| m.has_focus(id) || m.had_focus_last_frame(id))
            && ui.input_mut(|i| i.consume_key(egui::Modifiers::NONE, egui::Key::Escape));
        let response = ui.put(
            geometry.input,
            egui::TextEdit::singleline(&mut self.library.browse.filter)
                .id(id)
                .hint_text("Search your library")
                .frame(Frame::NONE)
                .margin(egui::Margin::ZERO)
                .align(egui::Align2::LEFT_CENTER),
        );
        if ui.input(|i| i.modifiers.command && i.key_pressed(egui::Key::F)) {
            response.request_focus();
        }
        if response.has_focus() {
            self.category_focus = None;
        }
        let mut changed = response.changed();
        if escape
            || (!self.library.browse.filter.is_empty()
                && ui
                    .put(geometry.clear, egui::Button::new("×").frame(false))
                    .on_hover_text("Clear search")
                    .clicked())
        {
            self.library.browse.filter.clear();
            changed = true;
            if escape {
                response.surrender_focus();
            } else {
                response.request_focus();
            }
            self.restore_categories = true;
        }
        if response.lost_focus() && ui.input(|i| i.key_pressed(egui::Key::Enter)) {
            self.search_at = Some(Instant::now());
        }
        if changed
            && !self.library.browse.filter.is_empty()
            && self.library.browse.page != Page::Library
        {
            self.search_at = None;
            let result = self.library.select_library_source(None);
            if result.is_ok() {
                self.library.clear_category_filters();
                self.navigate(Page::Library);
            } else {
                self.library.action(result);
            }
        } else if changed {
            self.search_at = Some(Instant::now() + SEARCH_DELAY);
            ui.ctx().request_repaint_after(SEARCH_DELAY);
        }
    }
}
