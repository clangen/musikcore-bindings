/* shared logical geometry keeps layout and hit targets aligned across scaling,
long metadata and narrow windows. no text measurement may expand these budgets. */
use eframe::egui::{Rect, pos2, vec2};
pub const TRANSPORT_HEIGHT: f32 = 84.0;
pub const CONTROL_GROUP_WIDTH: f32 = 238.0;
pub struct Transport {
    pub status: Rect,
    pub artwork: Rect,
    pub metadata: Rect,
    pub center: Rect,
    pub buttons: Rect,
    pub seek: Rect,
    pub volume: Rect,
}
impl Transport {
    pub fn new(rect: Rect, artwork: bool) -> Self {
        let gap = 12.0;
        let available = (rect.width() - 2.0 * gap).max(CONTROL_GROUP_WIDTH);
        let side_budget = (available - CONTROL_GROUP_WIDTH).max(0.0);
        let volume_width = 200.0_f32.min((side_budget * 0.37).max(120.0));
        let status_width = 350.0_f32.min((side_budget - volume_width).max(100.0));
        let status = Rect::from_min_size(rect.min, vec2(status_width, rect.height()));
        let volume = Rect::from_min_size(
            pos2(rect.right() - volume_width, rect.top()),
            vec2(volume_width, rect.height()),
        );
        let center = Rect::from_min_max(
            pos2(status.right() + gap, rect.top()),
            pos2(volume.left() - gap, rect.bottom()),
        );
        let buttons = Rect::from_center_size(
            pos2(center.center().x, rect.top() + 20.0),
            vec2(CONTROL_GROUP_WIDTH, 28.0),
        );
        let seek = Rect::from_min_size(
            pos2(center.left(), rect.top() + 38.0),
            vec2(center.width(), 24.0),
        );
        let artwork_rect = Rect::from_center_size(
            pos2(status.left() + 27.0, status.center().y),
            vec2(54.0, 54.0),
        );
        let metadata = Rect::from_min_max(
            pos2(
                if artwork {
                    artwork_rect.right() + 8.0
                } else {
                    status.left()
                },
                status.top(),
            ),
            status.max,
        );
        Self {
            status,
            artwork: artwork_rect,
            metadata,
            center,
            buttons,
            seek,
            volume,
        }
    }
}
pub struct Header {
    pub title: Rect,
    pub search: Rect,
    pub input: Rect,
    pub clear: Rect,
}
impl Header {
    pub fn new(rect: Rect, search_width: f32, has_text: bool) -> Self {
        let search = Rect::from_center_size(
            pos2(rect.right() - search_width / 2.0, rect.center().y),
            vec2(search_width, 34.0),
        );
        let title = Rect::from_min_max(rect.min, pos2(search.left() - 10.0, rect.bottom()));
        let clear = Rect::from_center_size(
            pos2(search.right() - 14.0, search.center().y),
            vec2(26.0, 30.0),
        );
        let input = Rect::from_min_max(
            pos2(search.left() + 8.0, search.top() + 1.0),
            pos2(
                if has_text {
                    clear.left()
                } else {
                    search.right() - 8.0
                },
                search.bottom() - 1.0,
            ),
        );
        Self {
            title,
            search,
            input,
            clear,
        }
    }
}
