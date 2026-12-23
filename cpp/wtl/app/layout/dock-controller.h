#pragma once
#include "frame-layout.h"
#include "shared/layout/dock-guide.h"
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
    void BeginDockGesture(HWND frame, int pane, POINT point);
    void BeginResize(CWindow frame, FrameLayout& layout, POINT pointer, bool browseVisible);
    bool ResizeTree(HWND frame, FrameLayout& layout, POINT pointer);
    bool FinishResize(HWND frame);

    Divider draggingDivider = Divider::None;
    bool dividerTimerPending = false;
    std::optional<int> pendingDividerExtent;

    int pendingPane = -1;
    POINT dragOrigin {};
    int draggedPane = -1;
    int hoverDockMenu = -1;
    int pressedDockMenu = -1;

    std::array<std::unique_ptr<wtl::FloatingPane>, PaneIndex::Count> floating;

    struct Drop {
        std::optional<DockTree> tree;
        std::optional<bool> playbackTop;
    };
    Drop drop;
    wtl::DockGuide guide;

    bool treeResizing = false;
    wtl::ResizeAxis treeResizeDirection = wtl::ResizeAxis::None;
    POINT treeResizePoint {};
};
