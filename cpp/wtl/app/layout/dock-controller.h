#pragma once
#include "frame-layout.h"
#include "shared/layout/docking.h"
#include "shared/layout/floating-pane.h"

// Floating windows and heading controls share these indices. The three
// category panes come first so they can also index the browser columns.
namespace PaneIndex {
    enum { Genres, Artists, Albums, Equalizer, Sources, Playback, Count };
    constexpr int CategoryCount = 3;
}

// Player-specific divider settings, pane hosts and heading menu state.
class DockController {
public:
    void BeginResize(CWindow frame, FrameLayout& layout, POINT pointer, bool browseVisible);
    bool FinishResize(HWND frame);

    Divider draggingDivider = Divider::None;
    bool dividerTimerPending = false;
    std::optional<int> pendingDividerExtent;

    wtl::Docking drag;
    int hoverDockMenu = -1;
    int pressedDockMenu = -1;

    std::array<std::unique_ptr<wtl::FloatingPane>, PaneIndex::Count> floating;
};
