use eframe::egui::{
    self, Color32, FontId, Painter, Pos2, Rect, Response, Sense, Shape, Stroke, Ui,
    emath::GuiRounding, pos2, vec2,
};

pub const BASE: Color32 = Color32::from_rgb(40, 40, 40);
pub const PANEL: Color32 = Color32::from_rgb(50, 48, 47);
pub const TILE: Color32 = Color32::from_rgb(60, 56, 54);
pub const LINE: Color32 = Color32::from_rgb(80, 73, 69);
pub const ACCENT: Color32 = Color32::from_rgb(184, 187, 38);
pub const PLAYING: Color32 = Color32::from_rgb(250, 189, 47);
pub const SELECTED: Color32 = Color32::from_rgb(98, 99, 46);
pub const TEXT: Color32 = Color32::from_rgb(235, 219, 178);
pub const MUTED: Color32 = Color32::from_rgb(189, 174, 147);
pub const DROP_TARGET: Color32 = Color32::from_rgb(254, 128, 25);
pub const RED: Color32 = Color32::from_rgb(251, 73, 52);

#[derive(Clone, Copy)]
pub enum Icon {
    Note,
    Folder,
    Settings,
    Equalizer,
    Monitor,
    Shuffle,
    Repeat,
    Muted,
    Albums,
    List,
    Indexer,
    Play,
    Pause,
    Previous,
    Next,
    Volume,
}

pub fn glyph(painter: &Painter, center: Pos2, icon: Icon, color: Color32, scale: f32) {
    let p = |x, y| center + vec2(x, y) * scale;
    let stroke = Stroke::new(1.55 * scale.max(0.8), color);
    let line = |ax, ay, bx, by| {
        painter.line_segment([p(ax, ay), p(bx, by)], stroke);
    };
    let outline = |ax, ay, bx, by| {
        painter.rect_stroke(
            Rect::from_two_pos(p(ax, ay), p(bx, by)),
            2,
            stroke,
            egui::StrokeKind::Inside,
        );
    };
    let triangle = |left: bool, offset: f32| {
        let sign = if left {
            -1.0
        } else {
            1.0
        };
        painter.add(Shape::convex_polygon(
            vec![
                p(-4.0 * sign + offset, -6.0),
                p(6.0 * sign + offset, 0.0),
                p(-4.0 * sign + offset, 6.0),
            ],
            color,
            Stroke::NONE,
        ));
    };
    match icon {
        Icon::Note => {
            line(-2.0, -6.0, -2.0, 5.0);
            line(6.0, -8.0, 6.0, 3.0);
            line(-2.0, -6.0, 6.0, -8.0);
            line(-2.0, -3.0, 6.0, -5.0);
            painter.circle_stroke(p(-4.0, 5.0), 2.0 * scale, stroke);
            painter.circle_stroke(p(4.0, 3.0), 2.0 * scale, stroke);
        }
        Icon::Folder => {
            painter.add(Shape::closed_line(
                vec![
                    p(-7.0, -5.0),
                    p(-2.0, -5.0),
                    p(0.0, -3.0),
                    p(7.0, -3.0),
                    p(7.0, 6.0),
                    p(-7.0, 6.0),
                ],
                stroke,
            ));
        }
        Icon::Monitor => {
            outline(-7.0, -6.0, 7.0, 3.0);
            line(0.0, 3.0, 0.0, 7.0);
            line(-4.0, 7.0, 4.0, 7.0);
        }
        Icon::Equalizer => {
            for (x, y) in [(-6.0, -2.0), (0.0, 3.0), (6.0, -4.0)] {
                line(x, -7.0, x, 7.0);
                painter.circle_filled(p(x, y), 2.3 * scale, color);
            }
        }
        Icon::Settings => {
            painter.circle_stroke(center, 4.0 * scale, stroke);
            painter.circle_stroke(center, 1.5 * scale, stroke);
            for i in 0..8 {
                let a = i as f32 * std::f32::consts::TAU / 8.0;
                line(a.cos() * 4.0, a.sin() * 4.0, a.cos() * 7.0, a.sin() * 7.0);
            }
        }
        Icon::Shuffle => {
            painter.add(Shape::line(
                vec![p(-7.0, -4.0), p(-4.0, -4.0), p(3.0, 4.0), p(7.0, 4.0)],
                stroke,
            ));
            painter.add(Shape::line(
                vec![p(-7.0, 4.0), p(-4.0, 4.0), p(3.0, -4.0), p(7.0, -4.0)],
                stroke,
            ));
            line(4.0, -7.0, 7.0, -4.0);
            line(4.0, -1.0, 7.0, -4.0);
        }
        Icon::Repeat => {
            painter.add(Shape::line(
                vec![p(-6.0, -1.0), p(-6.0, -5.0), p(6.0, -5.0), p(6.0, 1.0)],
                stroke,
            ));
            painter.add(Shape::line(
                vec![p(6.0, 1.0), p(6.0, 5.0), p(-6.0, 5.0), p(-6.0, -1.0)],
                stroke,
            ));
            line(3.0, -8.0, 6.0, -5.0);
            line(-3.0, 8.0, -6.0, 5.0);
        }
        Icon::Muted => {
            glyph(painter, center, Icon::Volume, color, scale);
            line(-7.0, -7.0, 7.0, 7.0);
        }

        Icon::Albums => {
            outline(-7.0, -7.0, 7.0, 7.0);
            painter.circle_stroke(center, 3.4 * scale, stroke);
        }

        Icon::List => {
            for y in [-5.0, 0.0, 5.0] {
                line(-6.0, y, 6.0, y);
            }
        }
        Icon::Indexer => {
            outline(-7.0, -6.0, 7.0, 6.0);
            line(-7.0, -1.0, 7.0, -1.0);
            painter.circle_filled(p(4.0, 2.0), scale, color);
        }
        Icon::Play => triangle(false, 0.0),
        Icon::Pause => {
            for x in [-4.0, 2.0] {
                painter.rect_filled(Rect::from_two_pos(p(x, -6.0), p(x + 2.5, 6.0)), 1, color);
            }
        }

        Icon::Previous => {
            triangle(true, 1.0);
            line(-6.0, -6.0, -6.0, 6.0);
        }
        Icon::Next => {
            triangle(false, -1.0);
            line(6.0, -6.0, 6.0, 6.0);
        }
        Icon::Volume => {
            painter.add(Shape::line(
                vec![
                    p(-6.0, -2.0),
                    p(-3.0, -2.0),
                    p(1.0, -6.0),
                    p(1.0, 6.0),
                    p(-3.0, 2.0),
                    p(-6.0, 2.0),
                    p(-6.0, -2.0),
                ],
                stroke,
            ));
            line(4.0, -3.0, 6.0, -1.0);
            line(6.0, -1.0, 6.0, 1.0);
            line(6.0, 1.0, 4.0, 3.0);
        }
    }
}

/* custom-painted controls still publish widget metadata for keyboard focus and
accessibility. geometry is shared with rows to avoid mismatched hit targets. */
pub fn icon_button(
    ui: &mut Ui,
    icon: Icon,
    name: &str,
    active: bool,
    primary: bool,
    width: f32,
) -> Response {
    icon_button_size(ui, icon, name, active, primary, vec2(width, 28.0))
}
pub fn icon_button_size(
    ui: &mut Ui,
    icon: Icon,
    name: &str,
    active: bool,
    primary: bool,
    size: egui::Vec2,
) -> Response {
    let (rect, response) = ui.allocate_exact_size(size, Sense::click());
    let enabled = ui.is_enabled();
    response.widget_info(|| egui::WidgetInfo::labeled(egui::Role::Button, enabled, name));
    let hover = ui.ctx().animate_bool_with_time(
        response.id.with("hover"),
        response.hovered(),
        ui.style().animation_time,
    );
    let base = if primary {
        ACCENT
    } else {
        TILE
    };
    let target = if primary {
        Color32::from_rgb(201, 202, 81)
    } else {
        LINE
    };
    let fill = if !enabled {
        PANEL
    } else if response.is_pointer_button_down_on() {
        if primary {
            Color32::from_rgb(147, 150, 30)
        } else {
            LINE
        }
    } else {
        mix(base, target, hover)
    };
    ui.painter().rect_filled(rect, 4, fill);
    if active {
        ui.painter().rect_stroke(
            rect.shrink(0.5),
            4,
            Stroke::new(1.0, ACCENT),
            egui::StrokeKind::Inside,
        );
    }
    if response.has_focus() {
        ui.painter().rect_stroke(
            rect.shrink(2.0),
            3,
            Stroke::new(
                1.0,
                if primary {
                    BASE
                } else {
                    TEXT
                },
            ),
            egui::StrokeKind::Inside,
        );
    }
    glyph(
        ui.painter(),
        rect.center(),
        icon,
        if !enabled {
            MUTED.gamma_multiply(0.5)
        } else if primary {
            BASE
        } else {
            TEXT
        },
        0.85,
    );
    response.on_hover_text(name)
}
fn mix(a: Color32, b: Color32, t: f32) -> Color32 {
    let channel = |a: u8, b: u8| (a as f32 + (b as f32 - a as f32) * t) as u8;
    Color32::from_rgb(channel(a.r(), b.r()), channel(a.g(), b.g()), channel(a.b(), b.b()))
}
pub fn source_switcher(ui: &mut Ui, using_remote: bool, reduced_motion: bool) -> Option<bool> {
    let (track, _) = ui.allocate_exact_size(vec2(ui.available_width(), 26.0), Sense::hover());
    let painter = ui.painter();
    painter.rect(track, 13, BASE, Stroke::new(1.0, LINE), egui::StrokeKind::Inside);
    let inner = track.shrink(3.0);
    let midpoint = inner.center().x;
    let local = inner.with_max_x(midpoint - 1.0);
    let remote = inner.with_min_x(midpoint + 1.0);
    let segments =
        [(false, "Local", local), (true, "Remote", remote)].map(|(remote, label, segment)| {
            let selected = using_remote == remote;
            let response = ui.interact(segment, ui.scope_id().with(label), Sense::click());
            response.widget_info(|| {
                egui::WidgetInfo::selected(
                    egui::Role::RadioButton,
                    ui.is_enabled(),
                    selected,
                    label,
                )
            });
            if !selected && response.hovered() {
                painter.rect_filled(segment, 10, TILE);
            }
            (remote, label, segment, response)
        });
    let progress = if reduced_motion {
        if using_remote {
            1.0
        } else {
            0.0
        }
    } else {
        ui.ctx().animate_bool_with_time(ui.scope_id().with("source-pill"), using_remote, 0.18)
    };
    let offset = (remote.left() - local.left()) * progress;
    painter.rect_filled(local.translate(vec2(offset, 0.0)), 10, SELECTED);

    let mut change = None;
    for (remote, label, segment, response) in segments {
        let emphasis = if remote {
            progress
        } else {
            1.0 - progress
        };
        painter.with_clip_rect(segment.intersect(ui.clip_rect())).text(
            segment.center(),
            egui::Align2::CENTER_CENTER,
            label,
            FontId::proportional(13.0),
            mix(MUTED, TEXT, emphasis),
        );
        if response.has_focus() {
            painter.rect_stroke(segment, 10, Stroke::new(1.0, TEXT), egui::StrokeKind::Inside);
        }
        if response.clicked() && using_remote != remote {
            change = Some(remote);
        }
    }
    change
}

pub fn nav(ui: &mut Ui, icon: Icon, label: &str, selected: bool) -> Response {
    let (rect, response) = ui.allocate_exact_size(vec2(ui.available_width(), 32.0), Sense::click());
    response.widget_info(|| {
        egui::WidgetInfo::selected(egui::Role::ListBoxOption, ui.is_enabled(), selected, label)
    });
    ui.painter().rect_filled(
        rect,
        4,
        if response.hovered() {
            LINE
        } else {
            TILE
        },
    );
    glyph(ui.painter(), pos2(rect.left() + 17.0, rect.center().y), icon, TEXT, 0.8);
    clipped_text(
        ui.painter(),
        rect.shrink2(vec2(37.0, 0.0)).with_max_x(rect.right() - 4.0),
        label,
        TEXT,
        13.0,
        false,
    );
    if selected || response.has_focus() {
        ui.painter().rect_stroke(
            rect.shrink(0.5),
            4,
            Stroke::new(
                1.0,
                if selected {
                    ACCENT
                } else {
                    TEXT
                },
            ),
            egui::StrokeKind::Inside,
        );
    }
    response
}
pub fn clipped_text(
    painter: &Painter,
    rect: Rect,
    text: &str,
    color: Color32,
    size: f32,
    right: bool,
) {
    clipped_text_font(painter, rect, text, color, FontId::proportional(size), right);
}
/* returns whether the displayed text was truncated, for tooltip callers. */
pub fn clipped_text_font(
    painter: &Painter,
    rect: Rect,
    text: &str,
    color: Color32,
    font: FontId,
    right: bool,
) -> bool {
    let mut job = egui::text::LayoutJob::simple_singleline(text.into(), font, color);
    job.wrap.max_width = rect.width().max(0.0);
    job.wrap.max_rows = 1;
    job.wrap.break_anywhere = true;
    let galley = painter.layout_job(job);
    let x = if right {
        rect.right() - galley.size().x
    } else {
        rect.left()
    };
    let pos = pos2(x, rect.center().y - galley.size().y / 2.0);
    let elided = galley.elided;
    /* contained glyphs need no per-cell scissor. retaining the parent clip lets
    adjacent labels share a draw batch. allow for tessellation's pixel snapping. */
    let bounds = galley.mesh_bounds.translate(pos.to_vec2())
        | galley.mesh_bounds.translate(pos.round_to_pixels(galley.pixels_per_point).to_vec2());
    if rect.contains_rect(bounds) {
        painter.galley(pos, galley, color);
    } else {
        painter.with_clip_rect(rect.intersect(painter.clip_rect())).galley(pos, galley, color);
    }
    elided
}
pub fn row_surface(
    ui: &Ui,
    rect: Rect,
    index: usize,
    selected: bool,
    playing: bool,
    hovered: bool,
) {
    if index % 2 == 1 {
        ui.painter().rect_filled(rect, 0, Color32::from_rgba_unmultiplied(235, 219, 178, 6));
    }
    if selected {
        ui.painter().rect_filled(rect, 4, SELECTED);
    }
    if playing {
        ui.painter().rect_filled(
            if selected {
                rect.shrink(3.0)
            } else {
                rect
            },
            4,
            PLAYING,
        );
    }
    if hovered && !playing {
        ui.painter().rect_filled(rect, 4, Color32::from_rgba_unmultiplied(235, 219, 178, 18));
    }
}
pub fn theme(ctx: &egui::Context) {
    fonts(ctx);
    ctx.set_theme(egui::ThemePreference::Dark);
    let mut visuals = egui::Visuals::dark();
    visuals.panel_fill = BASE;
    visuals.window_fill = BASE;
    visuals.extreme_bg_color = PANEL;
    visuals.override_text_color = Some(TEXT);
    visuals.selection.bg_fill = SELECTED;
    visuals.selection.stroke = Stroke::new(1.0, TEXT);
    visuals.widgets.inactive.bg_fill = TILE;
    visuals.widgets.inactive.weak_bg_fill = TILE;
    visuals.widgets.inactive.bg_stroke = Stroke::new(1.0, LINE);
    visuals.widgets.hovered.bg_fill = LINE;
    visuals.widgets.hovered.weak_bg_fill = LINE;
    visuals.widgets.active.bg_fill = ACCENT;
    visuals.widgets.active.fg_stroke = Stroke::new(1.0, BASE);
    visuals.window_stroke = Stroke::new(1.0, LINE);
    visuals.window_corner_radius = 8.into();
    visuals.handle_shape = egui::style::HandleShape::Circle;
    visuals.slider_trailing_fill = true;
    ctx.set_visuals_of(egui::Theme::Dark, visuals);
    ctx.style_mut_of(egui::Theme::Dark, |style| {
        style.spacing.item_spacing = vec2(4.0, 4.0);
        style.spacing.button_padding = vec2(10.0, 6.0);
        style.spacing.interact_size = vec2(30.0, 30.0);
        style.spacing.slider_width = 100.0;
        style.text_styles.insert(egui::TextStyle::Body, FontId::proportional(13.0));
        style.text_styles.insert(egui::TextStyle::Button, FontId::proportional(13.0));
        style.animation_time = 0.12;
    });
}

/* a thin, predictable slider matches the reference without depending on the
platform theme's handle shape. keyboard arrows retain standard slider behavior. */
pub fn slider(
    ui: &mut Ui,
    width: f32,
    value: &mut f64,
    maximum: f64,
    enabled: bool,
    name: &str,
) -> Response {
    let (rect, mut response) = ui.allocate_exact_size(
        vec2(width, 24.0),
        if enabled {
            Sense::click_and_drag()
        } else {
            Sense::hover()
        },
    );
    response.widget_info(|| egui::WidgetInfo::slider(enabled, *value, name));
    let rail = rect.shrink2(vec2(8.0, 0.0));
    let previous = *value;
    if enabled {
        if let Some(pointer) = response.interact_pointer_pos() {
            *value = ((pointer.x - rail.left()) / rail.width()).clamp(0.0, 1.0) as f64 * maximum;
        }
        if response.has_focus() {
            let step = maximum / 100.0;
            ui.input(|i| {
                if i.key_pressed(egui::Key::ArrowRight) {
                    *value = (*value + step).min(maximum);
                }
                if i.key_pressed(egui::Key::ArrowLeft) {
                    *value = (*value - step).max(0.0);
                }
            });
        }
    }
    if *value != previous {
        response.mark_changed();
    }
    let fraction = if maximum > 0.0 {
        (*value / maximum).clamp(0.0, 1.0) as f32
    } else {
        0.0
    };
    let knob = pos2(rail.left() + fraction * rail.width(), rail.center().y);
    ui.painter().rect_filled(
        Rect::from_min_max(
            pos2(rail.left(), rail.center().y - 2.0),
            pos2(rail.right(), rail.center().y + 2.0),
        ),
        2,
        if enabled {
            Color32::from_rgb(126, 123, 115)
        } else {
            LINE
        },
    );
    if enabled {
        ui.painter().rect_filled(
            Rect::from_min_max(
                pos2(rail.left(), rail.center().y - 2.0),
                pos2(knob.x, rail.center().y + 2.0),
            ),
            2,
            ACCENT,
        );
    }
    ui.painter().circle_filled(
        knob,
        if response.hovered() || response.dragged() {
            9.0
        } else {
            8.0
        },
        LINE,
    );
    ui.painter().circle_filled(
        knob,
        4.0,
        if enabled {
            ACCENT
        } else {
            TILE
        },
    );
    if response.has_focus() {
        ui.painter().rect_stroke(
            rect.shrink(0.5),
            4,
            Stroke::new(1.0, TEXT),
            egui::StrokeKind::Inside,
        );
    }
    let tooltip = if name == "Volume" {
        format!("Volume: {:.0}%", *value * 100.0)
    } else {
        format!("{}: {}", name, crate::model::time(*value))
    };
    response.on_hover_text(tooltip)
}

/* use the host's UI-compatible sans serif where available, with egui's bundled
fonts retained as fallback. no system font file is redistributed with the app. */
fn fonts(ctx: &egui::Context) {
    #[cfg(target_os = "macos")]
    let paths = [
        ("/System/Library/Fonts/Supplemental/Arial.ttf", false),
        ("/System/Library/Fonts/Supplemental/Arial Bold.ttf", true),
    ];
    #[cfg(target_os = "windows")]
    let paths = [("C:/Windows/Fonts/segoeui.ttf", false), ("C:/Windows/Fonts/seguisb.ttf", true)];
    #[cfg(not(any(target_os = "macos", target_os = "windows")))]
    let paths = [
        ("/usr/share/fonts/truetype/liberation2/LiberationSans-Regular.ttf", false),
        ("/usr/share/fonts/truetype/liberation2/LiberationSans-Bold.ttf", true),
    ];
    let mut fonts = egui::FontDefinitions::default();
    let fallback = fonts.families[&egui::FontFamily::Proportional].clone();
    fonts.families.insert(egui::FontFamily::Name("ui-bold".into()), fallback);
    for (path, bold) in paths {
        if let Ok(bytes) = std::fs::read(path) {
            let name = if bold {
                "host-bold"
            } else {
                "host-regular"
            };
            fonts
                .font_data
                .insert(name.into(), std::sync::Arc::new(egui::FontData::from_owned(bytes)));
            let family = if bold {
                egui::FontFamily::Name("ui-bold".into())
            } else {
                egui::FontFamily::Proportional
            };
            fonts.families.get_mut(&family).unwrap().insert(0, name.into());
        }
    }
    ctx.set_fonts(fonts);
}
pub fn bold(size: f32) -> FontId {
    FontId::new(size, egui::FontFamily::Name("ui-bold".into()))
}
