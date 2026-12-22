use musikcore::{
    Context, Request, Result, TrackField, TrackList, TrackPage, TrackRange, track_fields as fields,
};
use std::{
    cell::RefCell,
    collections::{BTreeMap, BTreeSet},
    rc::Rc,
};

type Completion<T> = Rc<RefCell<Option<Result<T>>>>;

pub struct Pending<T> {
    request: Request,
    result: Completion<T>,
}

impl<T: 'static> Pending<T> {
    pub fn start(
        submit: impl FnOnce(Box<dyn FnOnce(Result<T>)>) -> Result<Request>,
    ) -> Result<Self> {
        let result = Completion::default();
        let destination = Rc::clone(&result);
        let request = submit(Box::new(move |value| *destination.borrow_mut() = Some(value)))?;
        Ok(Self {
            request,
            result,
        })
    }

    pub fn finished(&self) -> bool {
        self.result.borrow().is_some()
    }

    pub fn take(slot: &mut Option<Self>) -> Option<Result<T>> {
        let result = slot.as_ref()?.result.borrow_mut().take()?;
        *slot = None;
        Some(result)
    }
}

impl<T> Drop for Pending<T> {
    fn drop(&mut self) {
        if !self.request.is_finished() {
            let _ = self.request.cancel();
        }
    }
}

const COLUMNS: [TrackField<'static>; 11] = [
    fields::TITLE,
    fields::ARTIST,
    fields::ALBUM,
    fields::DURATION,
    fields::RATING,
    fields::TRACK,
    fields::GENRE,
    fields::ALBUM_ARTIST,
    fields::ALBUM_ID,
    fields::VISUAL_ARTIST_ID,
    fields::VISUAL_GENRE_ID,
];
const PAGE: usize = 64;
const CACHE_PAGES: usize = 8;

#[derive(Clone, Copy, Debug, Default, PartialEq, Eq, PartialOrd, Ord)]
pub enum RowKind {
    Album,
    #[default]
    Track,
}

#[derive(Clone, Copy, Debug, Default, PartialEq, Eq, PartialOrd, Ord)]
pub struct Position {
    pub index: usize,
    pub kind: RowKind,
}

impl Position {
    pub fn track(index: usize) -> Self {
        Self {
            index,
            kind: RowKind::Track,
        }
    }
}

pub struct TrackWindow {
    pub tracks: TrackList,
    pub cursor: Position,
    top: Position,
    grouped: bool,
    pub marked: BTreeSet<usize>,
    pages: BTreeMap<usize, Rc<TrackPage>>,
    retained: BTreeMap<i64, (Rc<TrackPage>, usize)>,
    pending: Option<(usize, Pending<TrackPage>)>,
    failed: BTreeSet<usize>,
}

impl TrackWindow {
    pub fn new(tracks: TrackList, grouped: bool) -> Self {
        let mut window = Self {
            tracks,
            grouped,
            cursor: Position::default(),
            top: Position::default(),
            marked: Default::default(),
            pages: Default::default(),
            retained: Default::default(),
            pending: None,
            failed: BTreeSet::new(),
        };
        window.cursor = window.first(0);
        window.top = window.cursor;
        window
    }

    pub fn keep_position(&mut self, previous: &Self, height: usize) {
        self.cursor = self.valid_position(previous.cursor);
        self.top = self.valid_position(previous.top);
        self.fit_cursor(height);
    }

    pub fn retain_library_rows(&mut self, previous: &Self, height: usize) {
        let origin = |list: &TrackList| list.track(0).and_then(|track| track.library()).ok();
        if !matches!((origin(&self.tracks), origin(&previous.tracks)), (Some(a), Some(b)) if a.same_library(&b))
        {
            return;
        }
        // edits can move a track to a different page. preserve the visible
        // metadata by track ID while the new row ranges are being read.
        let mut cached = previous.retained.clone();
        for page in previous.pages.values() {
            for (index, row) in page.rows().enumerate() {
                if row.id() > 0 {
                    cached.insert(row.id(), (Rc::clone(page), index));
                }
            }
        }
        self.retained = self
            .visible(height)
            .filter_map(|position| self.tracks.id(position.index))
            .filter_map(|id| cached.remove(&id).map(|entry| (id, entry)))
            .collect();
    }

    pub fn scroll_position(&self, index: usize) -> Option<Position> {
        (index < self.tracks.len()).then(|| self.first(index))
    }

    fn first(&self, index: usize) -> Position {
        Position {
            index,
            kind: if self.grouped && index < self.tracks.len() && self.tracks.starts_album(index) {
                RowKind::Album
            } else {
                RowKind::Track
            },
        }
    }

    fn valid_position(&self, pos: Position) -> Position {
        let index = pos.index.min(self.tracks.len().saturating_sub(1));
        if pos.kind == RowKind::Album {
            self.first(index)
        } else {
            Position::track(index)
        }
    }

    fn next(&self, pos: Position) -> Option<Position> {
        if pos.kind == RowKind::Album {
            Some(Position::track(pos.index))
        } else if pos.index + 1 < self.tracks.len() {
            Some(self.first(pos.index + 1))
        } else {
            None
        }
    }

    fn previous(&self, pos: Position) -> Option<Position> {
        let first = self.first(pos.index);
        if first < pos {
            Some(first)
        } else {
            pos.index.checked_sub(1).map(Position::track)
        }
    }

    pub fn move_cursor(&mut self, key: crossterm::event::KeyCode, height: usize) {
        use crossterm::event::KeyCode as K;
        self.cursor = match key {
            K::Home => self.first(0),
            K::End => Position::track(self.tracks.len().saturating_sub(1)),
            K::Up => self.previous(self.cursor).unwrap_or(self.cursor),
            K::Down => self.next(self.cursor).unwrap_or(self.cursor),
            K::PageUp | K::PageDown => {
                let mut current = self.cursor;
                for _ in 0..height {
                    let step = if key == K::PageUp {
                        self.previous(current)
                    } else {
                        self.next(current)
                    };
                    let Some(step) = step else {
                        break;
                    };
                    current = step;
                }
                current
            }
            _ => self.cursor,
        };
    }

    pub fn visible(&self, height: usize) -> impl Iterator<Item = Position> + '_ {
        std::iter::successors((!self.tracks.is_empty()).then_some(self.top), |pos| self.next(*pos))
            .take(height)
    }

    pub fn invalidate_metadata(&mut self) {
        self.pages.clear();
        self.retained.clear();
        self.pending = None;
        self.failed.clear();
    }

    pub fn row(&self, index: usize) -> Option<musikcore::TrackRow<'_>> {
        self.pages.get(&(index / PAGE * PAGE)).and_then(|page| page.row(index % PAGE)).or_else(
            || {
                let (page, index) = self.retained.get(&self.tracks.id(index)?)?;
                page.row(*index)
            },
        )
    }

    fn fit_cursor(&mut self, height: usize) {
        self.cursor = self.valid_position(self.cursor);
        if self.cursor < self.top {
            self.top = self.cursor;
        } else if !self.visible(height).any(|position| position == self.cursor) {
            let mut top = self.cursor;
            for _ in 1..height {
                let Some(previous) = self.previous(top) else {
                    break;
                };
                top = previous;
            }
            self.top = top;
        }
    }

    pub fn update(&mut self, context: &Context, height: usize) -> Result<()> {
        self.fit_cursor(height);
        if self.pending.as_ref().is_some_and(|(_, pending)| pending.finished()) {
            let (offset, pending) = self.pending.take().expect("page request was present");
            match Pending::take(&mut Some(pending)).expect("page request finished") {
                Ok(page) => {
                    self.pages.insert(offset, Rc::new(page));
                    if self.pages.len() > CACHE_PAGES
                        && let Some(distant) = self
                            .pages
                            .keys()
                            .copied()
                            .filter(|candidate| *candidate != offset)
                            .max_by_key(|candidate| candidate.abs_diff(self.cursor.index))
                    {
                        self.pages.remove(&distant);
                    }
                }
                Err(error) => {
                    self.failed.insert(offset);
                    return Err(error);
                }
            }
        }

        if self.pending.is_none()
            && let Some(end) = self.visible(height.min(PAGE * (CACHE_PAGES - 1))).last()
        {
            let start = self.top.index / PAGE * PAGE;
            let incomplete =
                (start..=end.index).step_by(PAGE).any(|offset| !self.pages.contains_key(&offset));
            if !incomplete {
                self.retained.clear();
            } else if let Some(offset) = (start..=end.index)
                .step_by(PAGE)
                .find(|offset| !self.pages.contains_key(offset) && !self.failed.contains(offset))
            {
                let range = TrackRange {
                    offset,
                    limit: PAGE,
                    fields: &COLUMNS,
                };
                self.pending =
                    Some((offset, Pending::start(|done| self.tracks.read(context, range, done))?));
            }
        }
        Ok(())
    }

    pub fn album_rows(&self, start: usize) -> Vec<usize> {
        let end = (start + 1..self.tracks.len())
            .find(|index| self.tracks.starts_album(*index))
            .unwrap_or(self.tracks.len());
        (start..end).collect()
    }

    pub fn selected_rows(&self) -> Vec<usize> {
        if !self.marked.is_empty() {
            self.marked.iter().copied().collect()
        } else if self.cursor.kind == RowKind::Album {
            self.album_rows(self.cursor.index)
        } else {
            vec![self.cursor.index]
        }
    }
}

pub fn cell<'a>(row: musikcore::TrackRow<'a>, field: TrackField<'_>) -> &'a str {
    row.get_named(field).ok().flatten().unwrap_or("")
}
