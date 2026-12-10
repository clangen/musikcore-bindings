use crossterm::event::{KeyCode, KeyModifiers, MouseButton, MouseEvent, MouseEventKind};
use ratatui::layout::{Position, Rect};
use std::time::{Duration, Instant};

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum Target {
    Tracks,
    Categories,
    Playlists,
    Directories,
    Search,
    CategoryFilter,
    SettingsFolders,
    SettingsPaths,
    SettingsOptions,
    SettingsList,
    LibraryType,
    ConfigureConnection,
    Menu,
    Text,
    RemoteField(usize),
    RemoteChoice,
    ServerField(usize, bool),
    Key(KeyCode, KeyModifiers),
    Seek,
    Volume,
    Muted,
    Elapsed,
    Shuffle,
    Repeat,
}

#[derive(Clone, Copy)]
pub struct ListArea {
    pub body: Rect,
    pub first: usize,
    pub count: usize,
    pub scroll: Option<Rect>,
}

#[derive(Clone, Copy)]
struct Region {
    area: Rect,
    target: Target,
    list: Option<ListArea>,
}

pub enum Action {
    Click {
        target: Target,
        index: usize,
        fraction: f64,
        button: MouseButton,
        double: bool,
    },
    Scroll {
        target: Target,
        down: bool,
    },
    Move {
        target: Target,
        index: usize,
    },
}

#[derive(Default)]
pub struct Mouse {
    regions: Vec<Region>,
    click: Option<(Target, Position, Instant)>,
    dragging: Option<Target>,
}

impl Mouse {
    pub fn clear_regions(&mut self) {
        self.regions.clear();
    }

    pub fn add(&mut self, area: Rect, target: Target) {
        self.regions.push(Region {
            area,
            target,
            list: None,
        });
    }

    pub fn list(&mut self, area: Rect, target: Target, list: ListArea) {
        self.regions.push(Region {
            area,
            target,
            list: Some(list),
        });
    }

    pub fn event(&mut self, event: MouseEvent) -> Option<Action> {
        let point = Position::new(event.column, event.row);
        let region = match event.kind {
            MouseEventKind::Up(_) => {
                self.dragging = None;
                return None;
            }
            MouseEventKind::Drag(MouseButton::Left) => {
                self.regions.iter().rev().find(|region| Some(region.target) == self.dragging)?
            }
            _ => self.regions.iter().rev().find(|region| region.area.contains(point))?,
        };
        let target = region.target;
        match event.kind {
            MouseEventKind::ScrollUp | MouseEventKind::ScrollDown => {
                self.click = None;
                Some(Action::Scroll {
                    target,
                    down: event.kind == MouseEventKind::ScrollDown,
                })
            }
            MouseEventKind::Down(button @ (MouseButton::Left | MouseButton::Right)) => {
                if button == MouseButton::Left
                    && let Some(list) = region.list
                    && let Some(scroll) = list.scroll
                    && scroll.contains(point)
                {
                    self.click = None;
                    self.dragging = Some(target);
                    return Some(Action::Move {
                        target,
                        index: scroll_index(scroll, list.count, event.row),
                    });
                }
                let index = if let Some(list) = region.list {
                    if !list.body.contains(point) {
                        return None;
                    }
                    list.first + usize::from(event.row - list.body.y)
                } else {
                    0
                };
                let now = Instant::now();
                let double = button == MouseButton::Left
                    && self.click.take().is_some_and(|(last, position, time)| {
                        last == target
                            && point == position
                            && now.duration_since(time) <= Duration::from_millis(400)
                    });
                self.click =
                    (button == MouseButton::Left && !double).then_some((target, point, now));
                if button == MouseButton::Left && matches!(target, Target::Seek | Target::Volume) {
                    self.dragging = Some(target);
                }
                let fraction = horizontal_fraction(region.area, event.column);
                Some(Action::Click {
                    target,
                    index,
                    fraction,
                    button,
                    double,
                })
            }
            MouseEventKind::Drag(MouseButton::Left)
                if matches!(target, Target::Seek | Target::Volume) =>
            {
                Some(Action::Click {
                    target,
                    index: 0,
                    fraction: horizontal_fraction(region.area, event.column),
                    button: MouseButton::Left,
                    double: false,
                })
            }
            MouseEventKind::Drag(MouseButton::Left) => {
                let list = region.list?;
                Some(Action::Move {
                    target,
                    index: scroll_index(list.scroll?, list.count, event.row),
                })
            }
            _ => None,
        }
    }
}

fn horizontal_fraction(area: Rect, column: u16) -> f64 {
    let width = area.width.saturating_sub(1).max(1);
    f64::from(column.saturating_sub(area.x).min(width)) / f64::from(width)
}

fn scroll_index(scroll: Rect, count: usize, row: u16) -> usize {
    let range = usize::from(scroll.height.saturating_sub(1)).max(1);
    let offset = usize::from(row.saturating_sub(scroll.y)).min(range);
    (offset as u128 * count.saturating_sub(1) as u128 / range as u128) as usize
}
