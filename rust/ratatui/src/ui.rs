use crate::{
    app::{App, CATEGORY_FIELDS, Overlay, View},
    library::{RowKind, cell},
    mouse::{ListArea, Mouse, Target},
};
use crossterm::event::{KeyCode as K, KeyModifiers as M};
mod transport;

use musikcore::{SearchMode, Sort, track_fields as fields};
use ratatui::{
    Frame,
    layout::{Constraint, Layout, Rect},
    style::{Color, Style, Stylize},
    text::{Line, Span},
    widgets::{Block, Clear, List, ListItem, ListState, Paragraph, Row, Sparkline, Table, Wrap},
};

const BACKGROUND: Color = Color::Rgb(24, 24, 20);
const TEXT: Color = Color::Rgb(220, 220, 220);
const FOCUS: Color = Color::Rgb(220, 82, 86);
const ACCENT: Color = Color::Rgb(166, 226, 46);
const GROUP: Color = Color::Rgb(36, 36, 31);
const DIM: Color = Color::Rgb(128, 128, 128);
const BAR: Color = Color::Rgb(66, 66, 56);
const KEY: Color = Color::Rgb(230, 220, 116);
const DIALOG: Color = Color::Rgb(102, 217, 238);

pub fn track_height(terminal_height: u16, app: &App) -> usize {
    let playback = if app.view == View::Settings {
        0
    } else {
        transport::HEIGHT
    };
    let search = if app.view == View::Library {
        3
    } else {
        0
    };
    let spectrum = if app.spectrum {
        5
    } else {
        0
    };
    usize::from(terminal_height.saturating_sub(playback + search + spectrum + 3)).max(1)
}

pub fn draw(frame: &mut Frame, app: &App, mouse: &mut Mouse) {
    mouse.clear_regions();
    frame.render_widget(
        Block::new().style(Style::default().fg(TEXT).bg(if app.settings.transparent {
            Color::Reset
        } else {
            BACKGROUND
        })),
        frame.area(),
    );
    let [main, spectrum, playback, footer] = Layout::vertical([
        Constraint::Min(1),
        Constraint::Length(if app.spectrum {
            5
        } else {
            0
        }),
        Constraint::Length(if app.view == View::Settings {
            0
        } else {
            transport::HEIGHT
        }),
        Constraint::Length(1),
    ])
    .areas(frame.area());

    match app.view {
        View::Settings => draw_settings(frame, main, app, mouse),
        View::Library => {
            let [search, tracks] =
                Layout::vertical([Constraint::Length(3), Constraint::Min(1)]).areas(main);
            let search = centered(search, search.width / 2, 3);
            mouse.add(search, Target::Search);
            draw_search(
                frame,
                search,
                &app.search,
                app.search_focus,
                app.match_mode == SearchMode::Regex,
            );
            draw_tracks(frame, tracks, app, mouse);
        }
        View::Browse | View::Directory | View::Playlists => {
            let [side, tracks] =
                Layout::horizontal([Constraint::Percentage(24), Constraint::Percentage(76)])
                    .areas(main);
            match app.view {
                View::Browse => {
                    let [categories, filter] = Layout::vertical([
                        Constraint::Min(1),
                        Constraint::Length(if app.show_category_filter {
                            3
                        } else {
                            0
                        }),
                    ])
                    .areas(side);
                    let visible = app
                        .categories
                        .iter()
                        .skip(app.category_top)
                        .take(usize::from(categories.height.saturating_sub(2)));
                    let playing = app.now_playing.as_ref().and_then(|track| {
                        let key = track.category_keys[app.category_field]?;
                        visible.clone().position(|category| category.key == key)
                    });
                    let mut list = draw_list(
                        frame,
                        categories,
                        &CATEGORY_FIELDS[app.category_field].0.to_lowercase(),
                        visible.map(|category| category.value.as_str()),
                        app.side_cursor.saturating_sub(app.category_top),
                        playing,
                        app.transport_focus.is_none()
                            && !app.list_focus
                            && !app.category_filter_focus,
                    );
                    list.first += app.category_top;
                    list.count = app.categories.len();
                    list.scroll = if list.count > usize::from(categories.height.saturating_sub(2)) {
                        scrollbar(
                            frame,
                            categories,
                            list.count,
                            app.side_cursor,
                            if app.list_focus || app.transport_focus.is_some() {
                                DIM
                            } else {
                                FOCUS
                            },
                        )
                    } else {
                        None
                    };
                    mouse.list(categories, Target::Categories, list);
                    if app.show_category_filter {
                        mouse.add(filter, Target::CategoryFilter);
                        draw_search(
                            frame,
                            filter,
                            &app.category_filter,
                            app.category_filter_focus,
                            false,
                        );
                    }
                }
                View::Directory => {
                    let names: Vec<_> = app
                        .directories
                        .iter()
                        .filter_map(|path| path.file_name())
                        .map(|name| name.to_string_lossy())
                        .collect();
                    let root = app
                        .directory
                        .as_ref()
                        .and_then(|path| path.file_name())
                        .map(|name| format!("[{}]", name.to_string_lossy()));
                    let title = root
                        .as_deref()
                        .map_or("directory".into(), |root| format!("directory {root}"));
                    let entries = names.iter().map(|name| name.as_ref());
                    let list = draw_list(
                        frame,
                        side,
                        &title,
                        entries,
                        app.side_cursor,
                        None,
                        app.transport_focus.is_none() && !app.list_focus,
                    );
                    mouse.list(side, Target::Directories, list);
                }
                View::Playlists => {
                    let list = draw_list(
                        frame,
                        side,
                        "playlists",
                        app.playlists.iter().map(|playlist| playlist.name.as_str()),
                        app.side_cursor,
                        None,
                        app.transport_focus.is_none() && !app.list_focus,
                    );
                    mouse.list(side, Target::Playlists, list);
                }
                _ => unreachable!(),
            }
            draw_tracks(frame, tracks, app, mouse);
        }
        View::Queue => draw_tracks(frame, main, app, mouse),
    }

    if app.spectrum {
        frame.render_widget(
            Sparkline::default()
                .block(outline("spectrum", false))
                .data(app.spectrum_values.as_slice())
                .style(Style::default().fg(ACCENT)),
            spectrum,
        );
    }

    if app.view != View::Settings {
        transport::draw(frame, playback, app, mouse);
    }
    draw_shortcuts(frame, footer, app, mouse);
    if let Some(overlay) = &app.overlay {
        mouse.clear_regions();
        if let Overlay::Remote(form) = overlay {
            draw_remote(frame, form, &app.message, frame.area(), mouse);
        } else {
            draw_overlay(frame, overlay, frame.area(), mouse);
        }
    }
}

fn draw_shortcuts(frame: &mut Frame, area: Rect, app: &App, mouse: &mut Mouse) {
    let (items, active): (&[(&str, &str)], &str) = if app.view == View::Settings {
        (&[("s", "settings"), ("a", "library"), ("`", "logs"), ("^D", "quit")], "s")
    } else {
        let items = &[
            ("b", "browse"),
            ("f", "filter"),
            ("t", "tracks"),
            ("n", "play queue"),
            ("s", "settings"),
            ("^D", "quit"),
        ];
        let active = match app.view {
            View::Library if app.search_focus => "f",
            View::Library => "t",
            View::Queue => "n",
            _ => "b",
        };
        (items, active)
    };
    let mut spans = Vec::new();
    let total = items.iter().map(|(key, label)| key.len() + label.len() + 5).sum::<usize>() as u16;
    let mut x = area.x + area.width.saturating_sub(total) / 2;
    for &(key, label) in items {
        use crossterm::event::KeyCode;
        let width = (key.len() + label.len() + 5) as u16;
        let code = KeyCode::Char(if key == "^D" {
            'q'
        } else {
            key.as_bytes()[0] as char
        });
        mouse.add(
            Rect::new(x, area.y, width, area.height).intersection(area),
            Target::Key(code, M::NONE),
        );
        x += width;
        let background = if key == active {
            ACCENT
        } else {
            KEY
        };
        spans
            .push(Span::styled(format!(" {key} "), Style::default().fg(BACKGROUND).bg(background)));
        spans.push(Span::styled(format!(" {label}  "), Style::default().fg(KEY).bg(BAR)));
    }
    frame.render_widget(
        Paragraph::new(Line::from(spans)).centered().style(Style::default().bg(BAR)),
        area,
    );
}

fn draw_search(frame: &mut Frame, area: Rect, text: &str, focused: bool, regex: bool) {
    let hint = if regex {
        "regex search"
    } else {
        "search"
    };
    let inner_width = usize::from(area.width.saturating_sub(3));
    let span = Span::raw(text);
    let mut width = span.width();
    let tail: String = span
        .styled_graphemes(Style::default())
        .skip_while(|grapheme| {
            if width <= inner_width {
                return false;
            }
            width = width.saturating_sub(Span::raw(grapheme.symbol).width());
            true
        })
        .map(|grapheme| grapheme.symbol)
        .collect();
    frame.render_widget(Paragraph::new(tail).block(outline(hint, focused)), area);
    if focused && area.width >= 3 && area.height >= 3 {
        frame.set_cursor_position((area.x + 1 + width as u16, area.y + 1));
    }
}

fn draw_tracks(frame: &mut Frame, area: Rect, app: &App, mouse: &mut Mouse) {
    let title = match app.view {
        View::Queue => "play queue".to_owned(),
        View::Directory => {
            app.directory.as_ref().map_or("tracks in directory".to_owned(), |path| {
                format!("tracks in {}", path.display())
            })
        }
        _ => format!("tracks (sorted by {})", sort_name(app.sort)),
    };
    let focused = app.transport_focus.is_none()
        && match app.view {
            View::Library => !app.search_focus,
            View::Queue => true,
            _ => app.list_focus,
        };
    let block = outline(&title, focused);
    let Some(rows) = app.rows() else {
        if app.view != View::Queue && !app.library_available() {
            frame.render_widget(
                Paragraph::new("Library unavailable. Press s for settings.").fg(DIM).block(block),
                area,
            );
        } else {
            frame.render_widget(block, area);
        }
        return;
    };
    let current = if app.view == View::Queue {
        app.queue.current_row()
    } else {
        None
    };
    let mut table_rows = Vec::new();
    let mut album_headers = Vec::new();
    for position in rows.visible(app.height) {
        let index = position.index;
        let metadata = rows.row(index);
        let text = |field| metadata.map_or("", |row| cell(row, field));
        let selected = focused && position == rows.cursor;
        let playing = if app.view == View::Queue {
            current == Some(index)
        } else {
            app.now_playing
                .as_ref()
                .is_some_and(|track| track.id > 0 && rows.tracks.id(index) == Some(track.id))
        };
        let style = list_row_style(selected, playing && position.kind == RowKind::Track);
        if position.kind == RowKind::Album {
            let heading = if metadata.is_some() {
                format!(
                    "{} - {}",
                    text(fields::ALBUM),
                    clock(rows.tracks.album_duration(index).as_secs_f64())
                )
            } else {
                "...".into()
            };
            album_headers.push((
                table_rows.len(),
                heading,
                if selected {
                    style
                } else {
                    Style::default().fg(ACCENT).bg(if app.settings.transparent {
                        Color::Reset
                    } else {
                        GROUP
                    })
                },
            ));
            table_rows.push(Row::new([""]));
            continue;
        }

        let number = if app.view == View::Queue {
            (index + 1).to_string()
        } else {
            text(fields::TRACK).to_owned()
        };
        let mark = if rows.marked.contains(&index) || current == Some(index) {
            '>'
        } else {
            ' '
        };
        let title = match metadata {
            None => "...",
            Some(track)
                if app.view == View::Queue
                    && [fields::TITLE, fields::ARTIST, fields::ALBUM, fields::DURATION]
                        .iter()
                        .all(|field| matches!(track.get_named(*field), Ok(None))) =>
            {
                "Unavailable"
            }
            Some(_) => text(fields::TITLE),
        };
        let rating = text(fields::RATING).parse::<usize>().unwrap_or(0).min(5);
        let detail = if app.view == View::Queue {
            // The queue can span libraries with identical track IDs.
            rows.tracks
                .track(index)
                .and_then(|track| track.library())
                .and_then(|library| library.status())
                .map(|status| match status.kind {
                    musikcore::SelectedLibrary::Local => "Local".into(),
                    musikcore::SelectedLibrary::Remote if !status.endpoint.is_empty() => {
                        status.endpoint
                    }
                    musikcore::SelectedLibrary::Remote => "Remote".into(),
                    _ => String::new(),
                })
                .unwrap_or_default()
        } else if focused {
            format!("{}{}", "★".repeat(rating), "·".repeat(5 - rating))
        } else {
            String::new()
        };
        let duration = text(fields::DURATION);
        let duration = duration.parse::<f64>().map_or_else(|_| duration.to_owned(), clock);
        table_rows.push(
            Row::new([
                format!("{mark}{number:>3}"),
                title.to_owned(),
                detail,
                duration,
                text(fields::ARTIST).to_owned(),
            ])
            .style(style),
        );
    }
    let widths = [
        Constraint::Length(5),
        Constraint::Fill(4),
        if app.view == View::Queue {
            Constraint::Length((area.width / 6).clamp(6, 24))
        } else {
            Constraint::Length(5)
        },
        Constraint::Length(7),
        Constraint::Fill(1),
    ];
    let content = block.inner(area);
    let visible = table_rows.len();
    frame.render_widget(Table::new(table_rows, widths).block(block), area);
    for (offset, heading, style) in album_headers {
        if offset < usize::from(content.height) {
            frame.render_widget(
                Paragraph::new(heading).style(style),
                Rect::new(content.x, content.y + offset as u16, content.width, 1),
            );
        }
    }
    let count = rows.tracks.len();
    let mut body = content;
    body.height = body.height.min(visible as u16);
    let scroll = if rows.visible(app.height).last().is_some_and(|row| row.index + 1 < count)
        || rows.visible(1).next().is_some_and(|row| row.index > 0)
    {
        scrollbar(
            frame,
            area,
            count,
            rows.cursor.index,
            if focused {
                FOCUS
            } else {
                DIM
            },
        )
    } else {
        None
    };
    mouse.list(
        area,
        Target::Tracks,
        ListArea {
            body,
            first: 0,
            count,
            scroll,
        },
    );
}

fn sort_name(sort: Sort) -> &'static str {
    match sort {
        Sort::Album => "album",
        Sort::Title => "track title",
        Sort::Artist => "artist",
        Sort::Genre => "genre",
        Sort::RatingAscending | Sort::RatingDescending => "rating",
        Sort::DateAddedAscending | Sort::DateAddedDescending => "date added",
        Sort::DateUpdatedAscending | Sort::DateUpdatedDescending => "date updated",
        Sort::LastPlayedAscending | Sort::LastPlayedDescending => "last played",
        Sort::PlayCountAscending | Sort::PlayCountDescending => "play count",
        Sort::Duration => "duration",
    }
}

fn draw_settings(frame: &mut Frame, area: Rect, app: &App, mouse: &mut Mouse) {
    use crate::settings::{SETTINGS_COLUMN_ROWS, SETTINGS_HEIGHT, SettingsFocus};
    let remote = app.settings.remote_library;
    let folder_height = if remote {
        0
    } else {
        area.height.saturating_sub(SETTINGS_HEIGHT + 4).min(10).min(area.height / 2)
    };
    let [connection_status, library, folders, _, controls, status] = Layout::vertical([
        Constraint::Length(if remote {
            2
        } else {
            1
        }),
        Constraint::Length(if remote {
            2
        } else {
            1
        }),
        Constraint::Length(folder_height),
        Constraint::Length(1),
        Constraint::Min(1),
        Constraint::Length(1),
    ])
    .areas(area);
    let label = Rect::new(
        library.x + 1,
        library.y,
        library.width.saturating_sub(2) / 2,
        library.height.min(1),
    );
    let kind = if app.settings.daemon {
        "local via daemon"
    } else if remote {
        "remote"
    } else {
        "local"
    };
    frame.render_widget(
        Paragraph::new(format!("> library type: {kind}"))
            .style(option_style(app.settings.focus == SettingsFocus::LibraryType)),
        label,
    );
    mouse.add(label, Target::LibraryType);
    if remote && !app.settings.daemon {
        let connection = Rect::new(
            library.x + 3,
            library.y + 1,
            library.width.saturating_sub(4),
            library.height.saturating_sub(1),
        );
        frame.render_widget(
            Paragraph::new("> configure connection")
                .style(option_style(app.settings.focus == SettingsFocus::ConfigureConnection)),
            connection,
        );
        mouse.add(connection, Target::ConfigureConnection);
        frame.render_widget(
            Paragraph::new(app.library_status.as_str()).centered(),
            connection_status,
        );
    }
    if app.settings.daemon {
        frame.render_widget(
            Paragraph::new(app.library_status.as_str()).centered(),
            connection_status,
        );
    }
    if !remote {
        let inset =
            Rect::new(folders.x + 3, folders.y, folders.width.saturating_sub(6), folders.height);
        let [browse, paths] =
            Layout::horizontal([Constraint::Percentage(32), Constraint::Percentage(68)])
                .areas(inset);
        let entries = std::iter::once("..".into())
            .chain(
                app.settings
                    .folder_entries
                    .iter()
                    .filter_map(|path| path.file_name())
                    .map(|name| name.to_string_lossy()),
            )
            .collect::<Vec<_>>();
        let list = draw_list(
            frame,
            browse,
            "browse (SPACE to add)",
            entries.iter().map(|entry| entry.as_ref()),
            app.settings.folder_cursor,
            None,
            app.settings.focus == SettingsFocus::Folders,
        );
        mouse.list(browse, Target::SettingsFolders, list);
        let list = draw_list(
            frame,
            paths,
            "music paths (BACKSPACE to remove)",
            app.settings.music_paths().iter().map(String::as_str),
            app.settings.path_cursor,
            None,
            app.settings.focus == SettingsFocus::MusicPaths,
        );
        mouse.list(paths, Target::SettingsPaths, list);
    }
    let options = app.settings.controls();
    let gutter =
        Rect::new(controls.x + 1, controls.y, controls.width.saturating_sub(2), controls.height);
    let [left, _, right] =
        Layout::horizontal([Constraint::Fill(1), Constraint::Length(2), Constraint::Fill(1)])
            .areas(gutter);
    let (left_items, right_items) = options.split_at(SETTINGS_COLUMN_ROWS);
    for (column, (items, region)) in
        [left_items, right_items].into_iter().zip([left, right]).enumerate()
    {
        let first = column * SETTINGS_COLUMN_ROWS;
        let height = region.height.min(items.len() as u16);
        let body = Rect::new(region.x, region.y, region.width, height);
        for (offset, item) in items.iter().take(usize::from(height)).enumerate() {
            let focused = app.settings.focus == SettingsFocus::Options
                && app.settings.cursor == first + offset
                && app.settings.main_menu();
            let row = Rect::new(region.x, region.y + offset as u16, region.width, 1);
            frame.render_widget(Paragraph::new(item.as_str()).style(option_style(focused)), row);
        }
        mouse.list(
            body,
            Target::SettingsOptions,
            ListArea {
                body,
                first,
                count: 0,
                scroll: None,
            },
        );
    }
    frame.render_widget(Paragraph::new(app.message.as_str()).centered().fg(FOCUS), status);
    if !app.settings.main_menu() {
        mouse.clear_regions();
        if let Some(form) = &app.settings.server {
            let last = form.fields.iter().map(|field| field.control.row).max().unwrap_or(0);
            let rect =
                centered(area, 45, last + 5 + u16::from(!app.settings.editor_error.is_empty()));
            draw_server(frame, rect, form, &app.settings.editor_error, mouse);
            draw_commands(frame, rect, app.settings.commands(), mouse);
            return;
        }
        if let Some((title, text, caret)) = app.settings.editor() {
            let rect = centered(
                area,
                4 * (area.width / 5),
                6 + u16::from(!app.settings.editor_error.is_empty()),
            );
            frame.render_widget(Clear, rect);
            draw_dialog_input(frame, rect, &title, &text, Some(caret));
            let inner = dialog_frame("").inner(rect);
            if !app.settings.editor_error.is_empty() && inner.height >= 3 {
                frame.render_widget(
                    Paragraph::new(app.settings.editor_error.as_str()).fg(FOCUS),
                    Rect::new(inner.x, inner.bottom() - 3, inner.width, 1),
                );
            }
            draw_commands(frame, rect, app.settings.commands(), mouse);
            return;
        }
        let width = if app.settings.wide_dialog() {
            4 * (area.width / 5)
        } else {
            52
        };
        /* the dialog has a border and one cell of padding on each side. */
        let entries = app.settings.entries(width.min(area.width).saturating_sub(4));
        if app.settings.showing_equalizer() && !entries.is_empty() {
            let mut rect = centered(area, 46, (entries.len() + 7) as u16);
            rect.y = (area.y + 2).min(area.bottom().saturating_sub(rect.height));
            frame.render_widget(Clear, rect);
            let block = dialog_frame("");
            let inner = block.inner(rect);
            frame.render_widget(block, rect);
            let [checkbox, _, bands, _] = Layout::vertical([
                Constraint::Length(1),
                Constraint::Length(1),
                Constraint::Min(0),
                Constraint::Length(2),
            ])
            .areas(inner);
            frame.render_widget(
                Paragraph::new(entries[0].as_str())
                    .centered()
                    .bold()
                    .style(option_style(app.settings.cursor == 0)),
                checkbox,
            );
            mouse.list(
                checkbox,
                Target::SettingsList,
                ListArea {
                    body: checkbox,
                    first: 0,
                    count: 1,
                    scroll: None,
                },
            );
            let mut list = draw_list(
                frame,
                bands,
                "frequency bands",
                entries[1..].iter().map(String::as_str),
                app.settings.cursor.saturating_sub(1),
                None,
                app.settings.cursor > 0,
            );
            list.first += 1;
            list.count += 1;
            mouse.list(bands, Target::SettingsList, list);
            draw_commands(frame, rect, app.settings.commands(), mouse);
            return;
        }
        let rect = centered(
            area,
            width,
            (entries.len() + 6 + usize::from(!app.settings.editor_error.is_empty()))
                .min(usize::from(area.height)) as u16,
        );
        frame.render_widget(Clear, rect);
        let list = draw_dialog_list(
            frame,
            rect,
            app.settings.title(),
            entries.iter().map(String::as_str),
            app.settings.cursor,
            !app.settings.editor_error.is_empty(),
        );
        mouse.list(rect, Target::SettingsList, list);
        if !app.settings.editor_error.is_empty() {
            let inner = dialog_frame("").inner(rect);
            if inner.height >= 3 {
                frame.render_widget(
                    Paragraph::new(app.settings.editor_error.as_str()).fg(FOCUS),
                    Rect::new(inner.x, inner.bottom() - 3, inner.width, 1),
                );
            }
        }
        draw_commands(frame, rect, app.settings.commands(), mouse);
    }
}

fn draw_list<'a>(
    frame: &mut Frame,
    area: Rect,
    title: &str,
    entries: impl Iterator<Item = &'a str>,
    cursor: usize,
    playing: Option<usize>,
    focused: bool,
) -> ListArea {
    let entries: Vec<_> = entries
        .enumerate()
        .map(|(index, label)| {
            ListItem::new(label).style(list_row_style(false, playing == Some(index)))
        })
        .collect();
    let count = entries.len();
    let block = outline(title, focused);
    let mut body = block.inner(area);
    let mut state = ListState::default().with_selected((!entries.is_empty()).then_some(cursor));
    frame.render_stateful_widget(
        List::new(entries).block(block).highlight_style(if focused || playing == Some(cursor) {
            list_row_style(focused, playing == Some(cursor))
        } else {
            Style::default().fg(ACCENT)
        }),
        area,
        &mut state,
    );
    let scroll = (count > usize::from(body.height))
        .then(|| {
            scrollbar(
                frame,
                area,
                count,
                cursor,
                if focused {
                    FOCUS
                } else {
                    DIM
                },
            )
        })
        .flatten();
    let first = state.offset();
    body.height = count.saturating_sub(first).min(usize::from(body.height)) as u16;
    ListArea {
        body,
        first,
        count,
        scroll,
    }
}

fn scrollbar(
    frame: &mut Frame,
    area: Rect,
    count: usize,
    cursor: usize,
    color: Color,
) -> Option<Rect> {
    if area.height < 4 || area.width < 2 || count < 2 {
        return None;
    }
    let rect = Rect::new(area.right() - 1, area.y + 1, 1, area.height - 2);
    let offset = (cursor as u128 * u128::from(rect.height - 1) / (count - 1) as u128) as u16;
    frame.render_widget(
        Paragraph::new(" ").style(Style::default().bg(color)),
        Rect::new(rect.x, rect.y + offset, 1, 1),
    );
    Some(rect)
}

fn dialog_frame(title: &str) -> Block<'static> {
    Block::bordered()
        .title(if title.is_empty() {
            String::new()
        } else {
            format!("─ {title} ")
        })
        .border_style(Style::default().fg(DIALOG))
        .style(Style::default().fg(TEXT).bg(BAR))
}

fn draw_dialog_list<'a>(
    frame: &mut Frame,
    area: Rect,
    title: &str,
    entries: impl Iterator<Item = &'a str>,
    cursor: usize,
    has_error: bool,
) -> ListArea {
    let entries: Vec<_> = entries.map(ListItem::new).collect();
    let count = entries.len();
    let block = dialog_frame("");
    let inner = block.inner(area);
    frame.render_widget(block, area);
    let [header, _, mut body, _] = Layout::vertical([
        Constraint::Length(1),
        Constraint::Length(1),
        Constraint::Min(0),
        Constraint::Length(2 + u16::from(has_error)),
    ])
    .areas(inner);
    frame.render_widget(Paragraph::new(title).centered(), header);
    body.x += body.width.min(1);
    body.width = body.width.saturating_sub(2);
    let mut state = ListState::default().with_selected((count > 0).then_some(cursor));
    frame.render_stateful_widget(
        List::new(entries).highlight_style(Style::default().fg(BACKGROUND).bg(ACCENT)),
        body,
        &mut state,
    );
    let scroll = if count > usize::from(body.height) {
        scrollbar(
            frame,
            Rect::new(area.x, area.y, area.width, area.height.saturating_sub(2)),
            count,
            cursor,
            DIALOG,
        )
    } else {
        None
    };
    let first = state.offset();
    body.height = count.saturating_sub(first).min(usize::from(body.height)) as u16;
    ListArea {
        body,
        first,
        count,
        scroll,
    }
}

fn list_row_style(selected: bool, playing: bool) -> Style {
    match (selected, playing) {
        (true, true) => Style::default().fg(BACKGROUND).bg(KEY),
        (false, true) => Style::default().fg(KEY).bg(BAR),
        (true, false) => Style::default().fg(BACKGROUND).bg(ACCENT),
        (false, false) => Style::default(),
    }
}

fn option_style(focused: bool) -> Style {
    Style::default().fg(if focused {
        FOCUS
    } else {
        TEXT
    })
}

fn draw_server(
    frame: &mut Frame,
    rect: Rect,
    form: &crate::server::Form,
    error: &str,
    mouse: &mut Mouse,
) {
    use crate::server::Kind;

    let block = dialog_frame("");
    let inner = block.inner(rect);
    frame.render_widget(Clear, rect);
    frame.render_widget(block, rect);
    if inner.height < 4 {
        return;
    }

    frame.render_widget(
        Paragraph::new("server setup").centered().bold(),
        Rect::new(inner.x, inner.y, inner.width, 1),
    );
    let last_row = inner.height - 3 - u16::from(!error.is_empty());
    let offset = form.fields[form.focused].control.row.saturating_sub(last_row);
    for (index, field) in form.fields.iter().enumerate() {
        let control = field.control;
        if control.row <= offset || control.row - offset > last_row {
            continue;
        }
        let row = Rect::new(
            inner.x + control.indent.min(inner.width),
            inner.y + control.row - offset,
            inner.width.saturating_sub(control.indent + 1),
            1,
        );
        let focused = index == form.focused;
        let checkbox = matches!(control.kind, Kind::Checkbox);
        mouse.add(row, Target::ServerField(index, checkbox));
        if checkbox {
            let marker = if field.checked() {
                "x"
            } else {
                " "
            };
            frame.render_widget(
                Paragraph::new(format!("[{marker}] {}", control.label))
                    .style(option_style(focused)),
                row,
            );
            continue;
        }
        let label_width = (control.label.len() as u16 + 1).min(row.width);
        let field_width = match control.kind {
            Kind::Port => 8,
            Kind::Count(width) => width,
            _ => row.width,
        }
        .min(row.width - label_width);
        frame.render_widget(
            Paragraph::new(control.label).style(option_style(focused)),
            Rect::new(row.x, row.y, label_width, 1),
        );
        if field_width == 0 {
            continue;
        }
        let input = Rect::new(row.x + label_width, row.y, field_width, 1);
        let (value, column) = if matches!(control.kind, Kind::Password) {
            let column = if focused {
                field.text[..form.caret].chars().count()
            } else {
                0
            };
            ("*".repeat(field.text.chars().count()), column)
        } else {
            let column = if focused {
                Span::raw(&field.text[..form.caret]).width()
            } else {
                0
            };
            (field.text.clone(), column)
        };
        let column = column.min(u16::MAX as usize) as u16;
        let start = column.saturating_sub(field_width - 1);
        frame.render_widget(borderless_input(&value, input.width, start), input);
        if focused {
            frame.set_cursor_position((input.x + column - start, input.y));
        }
    }
    if error.is_empty() {
        return;
    }
    frame.render_widget(
        Paragraph::new(error).fg(FOCUS),
        Rect::new(inner.x + 1, inner.bottom() - 3, inner.width.saturating_sub(2), 1),
    );
}

fn draw_remote(
    frame: &mut Frame,
    form: &crate::remote::Form,
    message: &str,
    area: Rect,
    mouse: &mut Mouse,
) {
    use crate::remote::PASSWORD;
    const ROWS: [u16; 10] = [1, 2, 3, 4, 6, 7, 9, 10, 11, 13];
    let rect = centered(area, 60, 18 + u16::from(!message.is_empty()));
    let block = dialog_frame("remote connection (Esc to save and close)");
    let inner = block.inner(rect);
    frame.render_widget(Clear, rect);
    frame.render_widget(block, rect);

    let last = inner.height.saturating_sub(3 + u16::from(!message.is_empty()));
    let offset = ROWS[form.focused].saturating_sub(last);
    let labels = ["hostname:", "metadata port:", "audio port:", "password:"];
    let check = |value| {
        if value {
            "[x]"
        } else {
            "[ ]"
        }
    };
    let lower = [
        format!(" {} use tls", check(form.tls)),
        format!(" {} allow untrusted https certificates", check(form.allow_untrusted)),
        format!(" {} transcode audio", check(form.transcode)),
        format!("     > format: {}", form.format),
        format!("     > bitrate: {}", form.bitrate),
        format!(
            " > playback mode: {}",
            if form.remote_playback {
                "remote"
            } else {
                "streaming"
            }
        ),
    ];
    for (index, y) in ROWS.into_iter().enumerate() {
        if y < offset || y - offset > last {
            continue;
        }
        let row = Rect::new(inner.x, inner.y + y - offset, inner.width, 1);
        mouse.add(row, Target::RemoteField(index));
        let focused = index == form.focused && form.choice.is_none() && !form.tls_warning;
        if let Some(label) = labels.get(index) {
            let field_width = if matches!(index, 1 | 2) {
                5
            } else {
                32
            };
            let [label_area, input_area, _] = Layout::horizontal([
                Constraint::Length(15),
                Constraint::Length(field_width),
                Constraint::Min(0),
            ])
            .areas(row);
            frame.render_widget(Paragraph::new(format!("{label:>14} ")), label_area);
            let value = &form.text[index];
            let (text, caret) = if index == PASSWORD {
                (
                    "*".repeat(value.chars().count()),
                    value[..if focused {
                        form.caret
                    } else {
                        value.len()
                    }]
                        .chars()
                        .count(),
                )
            } else {
                (
                    value.clone(),
                    if focused {
                        Span::raw(&value[..form.caret]).width()
                    } else {
                        0
                    },
                )
            };
            let caret = u16::try_from(caret).unwrap_or(u16::MAX);
            let start = if focused {
                caret.saturating_sub(input_area.width.saturating_sub(1))
            } else {
                0
            };
            frame.render_widget(
                borderless_input(&text, input_area.width, start).fg(TEXT),
                input_area,
            );
            if focused && input_area.width > 0 {
                frame.set_cursor_position((input_area.x + caret - start, input_area.y));
            }
        } else {
            frame.render_widget(
                Paragraph::new(lower[index - labels.len()].as_str()).style(option_style(focused)),
                row,
            );
        }
    }
    if !message.is_empty() && inner.height >= 3 {
        frame.render_widget(
            Paragraph::new(message).fg(FOCUS),
            Rect::new(inner.x, inner.bottom() - 3, inner.width, 1),
        );
    }
    draw_commands(frame, rect, &[("ESC", K::Esc, "save and close")], mouse);
    if let Some((choice, cursor)) = form.choice {
        let rect = centered(area, 38, choice.entries().len() as u16 + 6);
        frame.render_widget(Clear, rect);
        mouse.clear_regions();
        let list = draw_dialog_list(
            frame,
            rect,
            choice.title(),
            choice.entries().iter().copied(),
            cursor,
            false,
        );
        mouse.list(rect, Target::RemoteChoice, list);
        draw_commands(frame, rect, SELECT_CANCEL, mouse);
    } else if form.tls_warning {
        mouse.clear_regions();
        let warning = "The musikcube server does not provide TLS by default. Enable this when the server is behind a TLS-terminating proxy.";
        let width = area.width.min(56);
        let rect = centered(area, width, dialog_text_height(warning, width));
        frame.render_widget(Clear, rect);
        draw_dialog_text(frame, rect, "musikcube and tls", warning, 0);
        draw_commands(
            frame,
            rect,
            &[("ENTER", K::Enter, "continue"), ("D", K::Char('d'), "don't show again")],
            mouse,
        );
    }
}
fn draw_overlay(frame: &mut Frame, overlay: &Overlay, area: Rect, mouse: &mut Mouse) {
    let width = area.width.min(match overlay {
        Overlay::Menu {
            ..
        } => 35,
        _ => 78,
    });
    let height = match overlay {
        Overlay::Input {
            ..
        } => 6,
        Overlay::Menu {
            menu,
            ..
        } => menu.labels().len() as u16 + 6,
        Overlay::Text {
            body,
            ..
        } => dialog_text_height(body, width),
        Overlay::Help => dialog_text_height(HELP, width),
        Overlay::Remote(_) => unreachable!(),
    };
    let rect = centered(
        area,
        width,
        if matches!(overlay, Overlay::Help | Overlay::Text { .. }) {
            height.min(area.height.saturating_sub(4)).min(24)
        } else {
            height
        },
    );
    frame.render_widget(Clear, rect);
    match overlay {
        Overlay::Menu {
            menu,
            cursor,
        } => {
            let list = draw_dialog_list(
                frame,
                rect,
                menu.title(),
                menu.labels().iter().copied(),
                *cursor,
                false,
            );
            mouse.list(rect, Target::Menu, list);
            draw_commands(frame, rect, SELECT_CANCEL, mouse);
        }
        Overlay::Help => {
            draw_dialog_text(frame, rect, "keyboard shortcuts", HELP, 0);
            draw_commands(frame, rect, CLOSE, mouse);
        }
        Overlay::Text {
            title,
            body,
            scroll,
        } => {
            mouse.add(rect, Target::Text);
            draw_dialog_text(frame, rect, title, body, *scroll);
            draw_commands(frame, rect, CLOSE, mouse);
        }
        Overlay::Remote(_) => unreachable!(),
        Overlay::Input {
            label,
            value,
            ..
        } => {
            draw_dialog_input(frame, rect, label, value, Some(value.len()));
            draw_commands(
                frame,
                rect,
                &[("ENTER", K::Enter, "submit"), ("ESC", K::Esc, "cancel")],
                mouse,
            );
        }
    }
}

fn dialog_text_height(text: &str, width: u16) -> u16 {
    let lines = Paragraph::new(text.trim_end_matches('\n'))
        .wrap(Wrap {
            trim: false,
        })
        .line_count(width.saturating_sub(2));
    u16::try_from(lines).unwrap_or(u16::MAX).saturating_add(4)
}

fn draw_dialog_text(frame: &mut Frame, rect: Rect, title: &str, text: &str, scroll: u16) {
    let block = dialog_frame(title);
    let mut body = block.inner(rect);
    body.height = body.height.saturating_sub(2);
    frame.render_widget(block, rect);
    let scroll = scroll.min(dialog_text_height(text, rect.width).saturating_sub(4 + body.height));
    frame.render_widget(
        Paragraph::new(text.trim_end_matches('\n'))
            .wrap(Wrap {
                trim: false,
            })
            .scroll((scroll, 0)),
        body,
    );
}

const CLOSE: &[(&str, K, &str)] = &[("ESC", K::Esc, "close")];
const SELECT_CANCEL: &[(&str, K, &str)] =
    &[("ENTER", K::Enter, "select"), ("ESC", K::Esc, "cancel")];

fn draw_commands(frame: &mut Frame, dialog: Rect, items: &[(&str, K, &str)], mouse: &mut Mouse) {
    let inner = dialog_frame("").inner(dialog);
    if inner.height == 0 || inner.width == 0 {
        return;
    }
    let area = Rect::new(inner.x, inner.bottom() - 1, inner.width, 1);
    let total =
        items.iter().map(|(key, _, label)| key.len() + label.len() + 5).sum::<usize>() as u16;
    let mut x = area.right().saturating_sub(total).max(area.x);
    let mut spans = Vec::new();
    for &(key, code, label) in items {
        let width = (key.len() + label.len() + 5) as u16;
        let modifiers = if key.starts_with("M-") {
            M::ALT
        } else {
            M::NONE
        };
        mouse.add(Rect::new(x, area.y, width, 1).intersection(area), Target::Key(code, modifiers));
        x += width;
        spans.push(Span::raw(" "));
        spans.push(Span::styled(format!(" {key} "), Style::default().fg(BACKGROUND).bg(KEY)));
        spans.push(Span::raw(format!(" {label} ")));
    }
    frame.render_widget(Paragraph::new(Line::from(spans)).right_aligned().fg(KEY).bg(BAR), area);
}

fn borderless_input(value: &str, width: u16, start: u16) -> Paragraph<'static> {
    let padding =
        (usize::from(width) + usize::from(start)).saturating_sub(Span::raw(value).width());
    Paragraph::new(format!("{value}{}", "_".repeat(padding))).scroll((0, start))
}

fn draw_dialog_input(
    frame: &mut Frame,
    rect: Rect,
    title: &str,
    value: &str,
    caret: Option<usize>,
) {
    let block = dialog_frame(title);
    let inner = block.inner(rect);
    frame.render_widget(block, rect);
    if inner.width < 3 || inner.height < 4 {
        return;
    }
    let row = Rect::new(inner.x + 1, inner.y + 1, inner.width - 2, 1);
    let column =
        caret.map_or(0, |caret| Span::raw(&value[..caret]).width()).min(u16::MAX as usize) as u16;
    let start = column.saturating_sub(row.width - 1);
    frame.render_widget(borderless_input(value, row.width, start), row);
    if caret.is_some() {
        frame.set_cursor_position((row.x + column - start, row.y));
    }
}

fn centered(area: Rect, width: u16, height: u16) -> Rect {
    let width = width.min(area.width);
    let height = height.min(area.height);
    Rect::new(area.x + (area.width - width) / 2, area.y + (area.height - height) / 2, width, height)
}

fn outline(title: &str, focused: bool) -> Block<'static> {
    let block = Block::bordered().border_style(Style::default().fg(if focused {
        FOCUS
    } else {
        TEXT
    }));
    if title.is_empty() {
        block
    } else {
        block.title(Span::raw(format!("─ {title} ")))
    }
}

fn clock(seconds: f64) -> String {
    let seconds = seconds as u64;
    format!("{}:{:02}", seconds / 60, seconds % 60)
}

const HELP: &str = r#"b  browse     f  filter     t  tracks      n  play queue
s  settings   d  directory  1–5 categories 6  choose category
Tab  change pane   Ctrl+F  category filter   Alt+M  regex

Enter  play selection   Alt+Enter  actions   Alt+S  sort or save queue
z  mark track   a / A   append or play next
Delete  remove entry   Ctrl+Up/Down  move entry
Alt+N / Alt+R  create / rename playlist
I  track information   r  rating   Ctrl+L  lyrics

Space / Ctrl+P  pause/resume   Ctrl+X  stop   j / l  previous / next
i / k  volume   u / o  seek   m  mute   . repeat   , shuffle
Ctrl+E  equalizer   v  spectrum   `  logs   Ctrl+D  quit"#;

#[cfg(test)]
mod tests {
    use super::*;
    use ratatui::{Terminal, backend::TestBackend};

    #[test]
    fn only_borderless_inputs_pad_with_underscores() {
        let mut terminal = Terminal::new(TestBackend::new(16, 4)).unwrap();
        terminal
            .draw(|frame| {
                draw_search(frame, Rect::new(0, 0, 16, 3), "a_b", true, false);
                frame.render_widget(borderless_input("a_b", 16, 0), Rect::new(0, 3, 16, 1));
            })
            .unwrap();
        let buffer = terminal.backend().buffer();
        let row = |y: u16| (0..16).map(|x| buffer[(x, y)].symbol()).collect::<String>();
        assert_eq!(row(1), "│a_b           │");
        assert_eq!(row(3), "a_b_____________");
    }
}
