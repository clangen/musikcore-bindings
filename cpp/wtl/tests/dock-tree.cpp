#include "../dock-tree.h"
#undef NDEBUG
#include <cassert>

int main() {
    DockTree tree;
    tree.Arrange({ 0, 0, 1000, 700 }, true, true);
    assert(tree.Hit({ 50, 50 }) == DockItem::Sources);
    RECT source = tree.Bounds(DockItem::Sources);
    assert(tree.ResizeDirectionAt({ source.right + 1, (source.top + source.bottom) / 2 }) == 1);
    assert(tree.Move(DockItem::Artists, DockItem::Sources, DockEdge::Bottom));
    assert(tree.Move(DockItem::Equalizer, DockItem::Albums, DockEdge::Left));
    tree.Arrange({ 0, 0, 1000, 700 }, true, true);
    RECT sources = tree.Bounds(DockItem::Sources);
    RECT artists = tree.Bounds(DockItem::Artists);
    RECT equalizer = tree.Bounds(DockItem::Equalizer);
    RECT albums = tree.Bounds(DockItem::Albums);
    assert(artists.top > sources.bottom);
    assert(equalizer.right < albums.left);
    assert(tree.Hit({ (equalizer.left + equalizer.right) / 2, (equalizer.top + equalizer.bottom) / 2 }) ==
        DockItem::Equalizer);
    auto saved = tree.Serialize();
    DockTree restored;
    assert(restored.Deserialize(saved));
    assert(restored.Serialize() == saved);
    assert(!restored.Deserialize(L"H5000(0,0)"));
    assert(restored.Serialize() == saved);
    assert(restored.Remove(DockItem::Equalizer));
    assert(!restored.Contains(DockItem::Equalizer));
    restored.Arrange({ 0, 0, 1000, 700 }, false, true);
    auto hidden = restored.Bounds(DockItem::Genres);
    assert(IsRectEmpty(&hidden));
    assert(restored.MoveToRoot(DockItem::Playback, DockEdge::Bottom));
    restored.Arrange({ 0, 0, 1000, 700 }, true, true);
    assert(restored.Bounds(DockItem::Playback).top > restored.Bounds(DockItem::Tracks).top);
    assert(restored.Deserialize(restored.Serialize()));
    assert(restored.Remove(DockItem::Artists));
    assert(restored.Deserialize(restored.Serialize()));
    assert(!restored.Contains(DockItem::Artists));
    assert(restored.Move(DockItem::Artists, DockItem::Tracks, DockEdge::Top));

    DockTree sized;
    const RECT bounds { 0, 0, 1000, 700 };
    sized.Arrange(bounds, true, true);
    const RECT original = sized.Bounds(DockItem::Sources);
    const SIZE originalSize { original.right - original.left, original.bottom - original.top };
    assert(sized.Move(DockItem::Sources, DockItem::Tracks, DockEdge::Right, originalSize));
    sized.Arrange(bounds, true, true);
    const RECT moved = sized.Bounds(DockItem::Sources);
    assert(moved.right - moved.left == originalSize.cx);

    assert(sized.MoveToRoot(DockItem::Equalizer, DockEdge::Bottom, { 450, 120 }));
    sized.Arrange(bounds, true, true);
    const RECT docked = sized.Bounds(DockItem::Equalizer);
    assert(docked.bottom - docked.top == 120);
    assert(sized.Deserialize(sized.Serialize()));
    sized.Arrange(bounds, true, true);
    const RECT reloaded = sized.Bounds(DockItem::Equalizer);
    assert(EqualRect(&docked, &reloaded));
}
