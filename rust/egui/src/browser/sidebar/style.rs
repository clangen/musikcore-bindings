use super::*;
use crate::appearance::Palette;
use egui::Response;

pub(super) const HEIGHT: f32 = 27.;
pub(super) const INDENT: f32 = 12.;
const BUTTON: f32 = 22.;

pub(super) struct Style {
    pub colors: &'static Palette,
    pub reduced: bool,
}

pub(super) struct Row<'a> {
    pub id: Id,
    pub icon: Icon,
    pub title: &'a str,
    pub selected: bool,
    pub nested: bool,
    pub buttons: usize,
}

fn smoothstep(t: f32) -> f32 {
    t * t * (3. - 2. * t)
}

impl Style {
    pub fn fade(&self, ui: &Ui, id: Id, active: bool, seconds: f32) -> f32 {
        if self.reduced {
            return if active {
                1.
            } else {
                0.
            };
        }
        ui.ctx().animate_bool_with_time_and_easing(id, active, seconds, smoothstep)
    }

    pub fn heading(&self, ui: &mut Ui, title: &str) -> Rect {
        let (_, rect) = ui.allocate_space(vec2(ui.available_width(), HEIGHT));
        clipped_text_font(
            ui.painter(),
            rect.shrink2(vec2(9., 0.)),
            title,
            self.colors.text,
            bold(13.),
            false,
        );
        rect
    }

    pub fn row(&self, ui: &mut Ui, row: Row<'_>) -> (Response, f32) {
        let (_, rect) = ui.allocate_space(vec2(ui.available_width(), HEIGHT));
        let sense = if matches!(row.icon, Icon::Playlist | Icon::SmartPlaylist) {
            Sense::click_and_drag()
        } else {
            Sense::click()
        };
        let response = ui.interact(rect, row.id, sense);
        response.widget_info(|| {
            egui::WidgetInfo::selected(
                egui::Role::ListBoxOption,
                ui.is_enabled(),
                row.selected,
                row.title,
            )
        });
        let p = ui.painter();
        let colors = self.colors;
        let indent = if row.nested {
            INDENT
        } else {
            0.
        };
        let content = rect.with_min_x(rect.left() + indent);
        let hot = self.fade(
            ui,
            row.id.with("hover"),
            ui.rect_contains_pointer(rect)
                || response.has_focus() && ui.input(|i| i.pointer.hover_pos().is_none()),
            0.110,
        );
        let dark = ui.visuals().dark_mode;
        let mut text = colors.text;
        let amount = self.fade(ui, row.id.with("selection"), row.selected, 0.220);
        let pill = content.shrink2(vec2(5., 1.));
        if hot > 0. && amount < 1. {
            p.rect_filled(
                pill.shrink2(vec2(0., 2.)),
                4,
                colors.text.gamma_multiply(0.04 * hot * (1. - amount)),
            );
        }
        if amount > 0. {
            let fill = if dark {
                text = text.lerp_to_gamma(Color32::WHITE, amount * 0.38);
                colors.accent.gamma_multiply(0.30 * amount)
            } else {
                Color32::WHITE.gamma_multiply(0.90 * amount)
            };
            p.rect_filled(pill, 9, fill);
        }
        glyph(p, content.left_center() + vec2(20., 0.), row.icon, text, 15.);
        let label = content
            .with_min_x(content.left() + 34.)
            .with_max_x(rect.right() - 6. - BUTTON * row.buttons as f32);
        if clipped_text_font(p, label, row.title, text, row_font(row.selected), false)
            && label.contains(ui.input(|i| i.pointer.hover_pos().unwrap_or_default()))
        {
            response.clone().on_hover_text(row.title);
        }
        (response, hot)
    }

    pub fn button(
        &self,
        ui: &Ui,
        row: Rect,
        id: Id,
        slot: usize,
        opacity: f32,
        expanded: Option<bool>,
    ) -> Response {
        let center = row.right_center() - vec2(16. + BUTTON * slot as f32, 0.);
        let rect = Rect::from_center_size(center, vec2(BUTTON, BUTTON));
        let response = ui.interact(rect, id, Sense::click());
        let title = match expanded {
            Some(true) => "Collapse playlists",
            Some(false) => "Expand playlists",
            None => "New playlist",
        };
        response
            .widget_info(|| egui::WidgetInfo::labeled(egui::Role::Button, ui.is_enabled(), title));
        let hot = self.fade(ui, id.with("hot"), response.hovered() || response.has_focus(), 0.110);
        let alpha = if response.is_pointer_button_down_on() {
            0.23
        } else {
            0.055 + hot * 0.095
        };
        let opacity = if response.has_focus() && ui.input(|i| i.pointer.hover_pos().is_none()) {
            1.
        } else {
            opacity
        };
        let p = ui.painter();
        p.circle_filled(center, 9., self.colors.text.gamma_multiply(alpha * opacity));
        let ink = self.colors.text.gamma_multiply((0.68 + hot * 0.32) * opacity);
        if let Some(open) = expanded {
            let point = |x, y| {
                center
                    + if open {
                        vec2(x, y)
                    } else {
                        vec2(y, x)
                    }
            };
            p.add(egui::Shape::line(
                vec![point(-3.4, -1.5), point(0., 1.7), point(3.4, -1.5)],
                Stroke::new(2., ink),
            ));
        } else {
            for size in [vec2(8.5, 2.), vec2(2., 8.5)] {
                p.rect_filled(Rect::from_center_size(center, size), 1, ink);
            }
        }
        response.on_hover_text(title)
    }
}
