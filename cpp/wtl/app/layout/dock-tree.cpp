#include "dock-tree.h"

DockTree::DockTree() {
    Reset(false, { 0, 1, 2 });
}

bool DockTree::Restore(const std::wstring& saved, bool& playbackTop) {
    if (!Deserialize(saved)) {
        return false;
    }

    // Older layouts could store Playback inside a split. Keep its nearest
    // top/bottom placement and collapse that branch without resetting siblings.
    auto locate = [&](auto&& self, const Node& node, bool top) -> void {
        if (!node.split) {
            if (node.item == DockItem::Playback) {
                playbackTop = top;
            }
            return;
        }

        self(self, *node.first, node.horizontal ? top : true);
        self(self, *node.second, node.horizontal ? top : false);
    };

    locate(locate, *root, playbackTop);
    Remove(DockItem::Playback);
    return true;
}

void DockTree::Reset(bool sourcesRight, const std::array<int, 3>& order, SIZE stockExtents) {
    constexpr int categoryShare = RatioScale / 3;
    constexpr int browserShare = RatioScale / 5;
    constexpr int sidebarShare = 17 * RatioScale / 100;

    const DockItem categories[] { DockItem::Genres, DockItem::Artists, DockItem::Albums };
    auto categoryRow = Split(true, categoryShare, Leaf(categories[order[0]]),
        Split(true, EqualShare, Leaf(categories[order[1]]), Leaf(categories[order[2]])));
    auto content = Split(false, browserShare, std::move(categoryRow), Leaf(DockItem::Tracks));

    if (stockExtents.cy > 0) {
        content->dropSize = DropSize { stockExtents.cy, true };
    }

    root = sourcesRight ? Split(true, RatioScale - sidebarShare, std::move(content), Leaf(DockItem::Sources))
                        : Split(true, sidebarShare, Leaf(DockItem::Sources), std::move(content));
    if (stockExtents.cx > 0) {
        root->dropSize = DropSize { stockExtents.cx, !sourcesRight };
    }
}

void DockTree::Arrange(RECT bounds, bool showGenres, bool browseVisible) {
    HiddenPanes hidden;
    hidden.set(static_cast<size_t>(DockItem::Genres), !browseVisible || !showGenres);
    hidden.set(static_cast<size_t>(DockItem::Artists), !browseVisible);
    hidden.set(static_cast<size_t>(DockItem::Albums), !browseVisible);

    PaneTree::Arrange(bounds, hidden);
}
