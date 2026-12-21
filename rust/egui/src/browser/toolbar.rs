use super::*;

impl Browser {
    pub(super) fn top_bar(&mut self, ui: &mut Ui) {
        let strip = ui.available_rect_before_wrap();
        const TOOL: f32 = 26.;
        const GAP: f32 = 5.;
        const MARGIN: f32 = 8.;
        let p = ui.painter();
        p.rect_filled(strip.with_min_y(strip.bottom() - tabs::INSET), 0, TILE);
        ui.spacing_mut().interact_size.y = tabs::TRACK_HEIGHT;
        ui.horizontal(|ui| {
            ui.spacing_mut().item_spacing.x = GAP;
            ui.add_space(MARGIN);
            let width = ui.available_width() - 3. * (TOOL + GAP) - MARGIN;
            if let Some(action) =
                self.tabs.show(ui, &self.library, self.reduced_motion, width, strip)
            {
                match action {
                    tabs::Action::Manage => self.dialogs.connections(&self.library),
                    tabs::Action::Close(id) => self.dialogs.open(Editor::CloseTab(id)),
                    tabs::Action::Move(from, to) => self.library.move_tab(from, to),
                    tabs::Action::Select(id) => {
                        let result = self.library.select_tab(id);
                        self.library.action(result);
                    }
                }
            }
            ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                ui.add_space(MARGIN);
                let settings = icon_button_size(
                    ui,
                    Icon::Settings,
                    "Settings",
                    false,
                    false,
                    vec2(TOOL, TOOL),
                );
                egui::Popup::menu(&settings).show(|ui| {
                    ui.set_min_width(182.);
                    if ui.button("Audio settings…").clicked() {
                        let result = self.dialogs.settings(self.library.core());
                        self.library.action(result);
                    }
                    if ui.button("Server settings…").clicked() {
                        self.dialogs.local_server(&mut self.library);
                    }
                    if ui.button("Plugins…").clicked() {
                        let result = self.dialogs.plugins_editor(self.library.core());
                        self.library.action(result);
                    }
                    if ui.button("Connections…").clicked() {
                        self.dialogs.connections(&self.library);
                    }
                    ui.separator();
                    if ui.button("Music folders…").clicked() {
                        self.dialogs.folders();
                    }
                    if ui.button("Scan library").clicked() {
                        let result = self.library.scan();
                        self.library.action(result);
                    }
                    if ui.button("Stop scan").clicked() {
                        let result = self.library.cancel_scan();
                        self.library.action(result);
                    }
                });
                if icon_button_size(
                    ui,
                    Icon::Equalizer,
                    "Equalizer",
                    self.eq_enabled,
                    false,
                    vec2(TOOL, TOOL),
                )
                .clicked()
                {
                    let result = self.dialogs.equalizer(self.library.core());
                    self.library.action(result);
                }
                if icon_button_size(
                    ui,
                    Icon::Monitor,
                    "Visualizers",
                    self.visualizer_active,
                    false,
                    vec2(TOOL, TOOL),
                )
                .clicked()
                {
                    let result = self.click_visualizer();
                    self.library.action(result);
                    ui.ctx().request_repaint();
                }
            });
        });
    }

    fn click_visualizer(&mut self) -> Result<()> {
        let mut visualizers = self.library.core().visualizers();
        let names = visualizers.list().map_err(|e| e.to_string())?;
        if names.len() != 1 {
            self.dialogs.visualizers(names);
            return Ok(());
        }

        /* the native window can close independently between toolbar repaints. */
        let visible = visualizers.is_visible().map_err(|e| e.to_string())?;
        if visible {
            if let Err(error) = visualizers.hide()
                && error.kind != ::musikcore::ErrorKind::NotFound
            {
                return Err(error.to_string());
            }
        } else {
            visualizers.show(0).map_err(|e| e.to_string())?;
        }
        self.visualizer_active = !visible;
        Ok(())
    }
}
