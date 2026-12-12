use super::{ACCENT, DIM, FOCUS, KEY, TEXT, clock};
use crate::{
    app::{App, PlayingTrack, TransportFocus},
    mouse::{Mouse, Target},
};
use musikcore::{
    PlaybackAvailability, PlaybackState, PlaybackTransportState, RepeatMode, StreamState,
};
use ratatui::{
    Frame,
    layout::{Margin, Rect},
    style::Stylize,
    text::{Line, Span},
    widgets::Paragraph,
};
use std::time::{SystemTime, UNIX_EPOCH};

// two rows of controls, then a blank row above the command bar.
pub(super) const HEIGHT: u16 = 3;

pub(super) fn draw(frame: &mut Frame, area: Rect, app: &App, mouse: &mut Mouse) {
    let area = area.inner(Margin::new(1, 0));
    if area.width < 20 || area.height < 2 {
        return;
    }
    let Some(playback_state) = app.playback_state else {
        if let Ok(status) = app.playback.status()
            && status.remote
        {
            let label = if status.availability == PlaybackAvailability::Connecting {
                "connecting to server playback"
            } else {
                "server playback unavailable"
            };
            frame.render_widget(Paragraph::new(label), area);
        }
        return;
    };
    let even_second = SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .is_ok_and(|elapsed| elapsed.as_secs().is_multiple_of(2));
    draw_controls(
        frame,
        area,
        playback_state,
        app.now_playing.as_ref(),
        app.settings.replay_gain_enabled(),
        even_second,
        app.transport_focus,
        mouse,
    );
}

fn state_label(playback_state: PlaybackState) -> &'static str {
    if playback_state.stream == StreamState::Buffering {
        "buffering"
    } else if matches!(
        playback_state.transport_state,
        PlaybackTransportState::Paused | PlaybackTransportState::Prepared
    ) {
        "paused"
    } else if playback_state.stream == StreamState::Buffered {
        "buffering"
    } else if playback_state.transport_state == PlaybackTransportState::Playing {
        "playing"
    } else {
        "playback is stopped"
    }
}

fn track_line<'a>(state: &'static str, track: Option<&'a PlayingTrack>) -> Line<'a> {
    let mut parts = vec![Span::styled(
        state,
        if state == "buffering" {
            KEY
        } else {
            DIM
        },
    )];
    if state != "playback is stopped"
        && let Some(track) = track
    {
        for (separator, value, fallback) in [
            (" ", &track.title, "[song]"),
            (" by ", &track.artist, "[artist]"),
            (" from ", &track.album, "[album]"),
        ] {
            parts.push(separator.fg(DIM));
            parts.push(Span::styled(
                if value.is_empty() {
                    fallback
                } else {
                    value.as_str()
                },
                ACCENT,
            ));
        }
    }
    Line::from(parts)
}

// consume the same cells for drawing and hit testing, including on narrow terminals.
fn take(row: &mut Rect, width: u16) -> Rect {
    let width = width.min(row.width);
    let cells = Rect::new(row.x, row.y, width, row.height);
    row.x += width;
    row.width -= width;
    cells
}

fn rail(width: u16, thumb: u16) -> String {
    (0..width)
        .map(|i| {
            if i == thumb {
                '■'
            } else {
                '─'
            }
        })
        .collect()
}

fn draw_controls(
    frame: &mut Frame,
    area: Rect,
    playback_state: PlaybackState,
    track: Option<&PlayingTrack>,
    replay_gain: bool,
    even_second: bool,
    focus: Option<TransportFocus>,
    mouse: &mut Mouse,
) {
    let mut top = Rect::new(area.x, area.y, area.width, 1);
    let label = "  shuffle";
    let room = top.width.saturating_sub(label.len() as u16);
    let metadata = take(&mut top, room);
    let state = state_label(playback_state);
    let line = track_line(state, track);
    if line.width() > usize::from(metadata.width) {
        let mut cells = metadata;
        let width = cells.width.saturating_sub(3);
        let body = take(&mut cells, width);
        frame.render_widget(line, body);
        let style = frame.buffer_mut()[(body.right().saturating_sub(1), body.y)].style();
        frame.render_widget(Span::styled("...", style), cells);
    } else {
        frame.render_widget(line, metadata);
    }
    frame.render_widget(
        label.fg(if playback_state.shuffled {
            ACCENT
        } else {
            DIM
        }),
        top,
    );
    mouse.add(top, Target::Shuffle);

    let repeat = match playback_state.repeat {
        RepeatMode::List => "  repeat list",
        RepeatMode::Track => "  repeat track",
        _ => "  repeat off",
    };
    let mut row = Rect::new(area.x, area.y + 1, area.width, 1);
    let available = row.width.saturating_sub(repeat.len() as u16);
    let mut controls = take(&mut row, available);
    frame.render_widget(
        repeat.fg(if matches!(playback_state.repeat, RepeatMode::List | RepeatMode::Track) {
            ACCENT
        } else {
            DIM
        }),
        row,
    );
    mouse.add(row, Target::Repeat);

    let volume_color = if focus == Some(TransportFocus::Volume) {
        FOCUS
    } else if playback_state.muted {
        ACCENT
    } else {
        TEXT
    };
    let seek_color = if focus == Some(TransportFocus::Seek) {
        FOCUS
    } else {
        TEXT
    };
    if playback_state.muted {
        let muted = take(&mut controls, 7);
        frame.render_widget("muted".fg(volume_color), muted);
        mouse.add(muted, Target::Muted);
    } else {
        frame.render_widget("vol ".fg(volume_color), take(&mut controls, 4));
        let volume = take(&mut controls, 11);
        let percent = (playback_state.volume.clamp(0., 1.) * 100.).round() as u16;
        frame.render_widget(rail(11, percent / 10).fg(volume_color), volume);
        mouse.add(volume, Target::Volume);
        let label = format!(
            " {percent}%{}",
            if replay_gain {
                " "
            } else {
                "  "
            }
        );
        let cells = take(&mut controls, label.len() as u16);
        frame.render_widget(label.fg(volume_color), cells);
    }
    if replay_gain {
        frame.render_widget("[", take(&mut controls, 1));
        frame.render_widget(
            "rg".fg(if playback_state.has_replay_gain {
                ACCENT
            } else {
                DIM
            }),
            take(&mut controls, 2),
        );
        frame.render_widget("]  ", take(&mut controls, 3));
    }

    let duration = if state == "playback is stopped" {
        0.
    } else {
        playback_state.duration.or_else(|| track.and_then(|t| t.duration)).unwrap_or(0.).floor()
    };
    let position = if duration > 0. {
        playback_state.position.round().clamp(0., duration)
    } else {
        0.
    };
    let current = clock(position);
    let elapsed = take(&mut controls, current.len() as u16);
    if playback_state.transport_state != PlaybackTransportState::Paused || !even_second {
        frame.render_widget(current.fg(seek_color), elapsed);
    }
    mouse.add(elapsed, Target::Elapsed);
    take(&mut controls, 1);
    let total = format!(" {}", clock(duration));
    let width = controls.width.saturating_sub(total.len() as u16);
    let seek = take(&mut controls, width);
    let thumb = if duration > 0. {
        ((position * 100. / duration).floor() * f64::from(width) / 100.) as u16
    } else {
        0
    };
    frame.render_widget(rail(width, thumb.min(width.saturating_sub(1))).fg(seek_color), seek);
    mouse.add(seek, Target::Seek);
    frame.render_widget(total.fg(seek_color), controls);
}
