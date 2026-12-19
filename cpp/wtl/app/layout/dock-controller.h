#pragma once
#include "frame-layout.h"
#include "shared/layout/floating-pane.h"

// Floating windows and heading controls share these indices. The three
// category panes come first so they can also index the browser columns.
namespace PaneIndex {
    enum { Genres, Artists, Albums, Equalizer, Sources, Playback, Count };
    constexpr int CategoryCount = 3;
}

// State for a single mouse capture. The frame decides whether a gesture
// starts a pane drag or a splitter resize, and routes capture loss here.
class DockController {
public:
    void BeginDockGesture(HWND frame, DockPane pane, int category, POINT point);
    void PositionDragLabel(HWND frame, const FrameLayout& layout, POINT pointer);
    void BeginResize(CWindow frame, FrameLayout& layout, POINT pointer, bool browseVisible);
    bool ResizeTree(HWND frame, FrameLayout& layout, POINT pointer);
    bool FinishResize(HWND frame, FrameLayout& layout);

    Divider draggingDivider = Divider::None;
    bool dividerTimerPending = false;
    std::optional<int> pendingDividerExtent;

    DockPane activePane = DockPane::None;
    DockPane pendingDock = DockPane::None;
    int pendingCategory = -1;
    POINT dragOrigin {};
    int categoryDrag = -1;
    int categoryHover = -1;
    int hoverDockMenu = -1;
    int pressedDockMenu = -1;

    std::array<std::unique_ptr<wtl::FloatingPane>, PaneIndex::Count> floating;

    static constexpr int EdgeCount = 4;

    // The first set targets a pane, the second the entire frame.
    CStatic targets[2 * EdgeCount];
    CStatic dragLabel;
    std::optional<bool> hover;
    std::optional<DockItem> itemHover;
    std::optional<DockEdge> edgeHover;
    bool rootHover = false;

    bool treeResizing = false;
    wtl::ResizeAxis treeResizeDirection = wtl::ResizeAxis::None;
    POINT treeResizePoint {};
    CStatic dividerGuide;
};
