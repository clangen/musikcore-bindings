#include "app/main-window.h"
#include "shared/layout/child-layout.h"

LRESULT MainWindow::OnResizeStart(UINT, WPARAM, LPARAM, BOOL&) {
    frameLayout.BeginResize();
    return 0;
}

LRESULT MainWindow::OnWindowPosChanging(UINT, WPARAM, LPARAM value, BOOL& handled) {
    // WM_SIZE arrives after Windows can already present a resized, blank
    // list surface. Switch to the preview while the old frame is still intact.
    const auto& position = *reinterpret_cast<const WINDOWPOS*>(value);
    if (!(position.flags & SWP_NOSIZE)) {
        frameLayout.PrepareResize(m_hWnd);
    }
    handled = FALSE;
    return 0;
}

LRESULT MainWindow::OnResizeEnd(UINT, WPARAM, LPARAM, BOOL&) {
    frameLayout.EndResize(m_hWnd);
    Relayout();
    return 0;
}

LRESULT MainWindow::OnSize(UINT, WPARAM, LPARAM value, BOOL&) {
    ArrangeChildren();
    return 0;
}

void MainWindow::ArrangeToolbar(wtl::ChildLayout& layout) {
    RECT client {};
    GetClientRect(&client);
    const int topHeight = Scale(FrameLayout::ToolbarHeight);
    constexpr int ToolbarGap = 3;
    const int gap = Scale(ToolbarGap);
    const int rightInset = Scale(4);

    // Derive the square from the already scaled strip. This keeps the top,
    // bottom and inter-button gaps identical even at fractional DPI.
    const int side = TabPaneEdge() - 2 * gap;
    const int stride = side + gap;
    HWND tools[] { settingsButton, eqButton };
    constexpr int count = _countof(tools);

    tabs.Arrange(layout, connectionsButton, client.right - count * stride - rightInset, topHeight);

    for (int i = 0; i < count; ++i) {
        const int x = client.right - rightInset - side - i * stride;
        layout.Place(tools[i], x, gap, side, side, {}, HWND_TOP);
    }
}

void MainWindow::ArrangeChildren() {
    wtl::ChildLayout layout(m_hWnd);
    ArrangeToolbar(layout);

    const FrameControls controls { sourcePane.Window(), status, reconnect, coverView, equalizer, equalizerHeading,
        visualsButton };
    if (connections && !connections->Ready()) {
        // Hide the panes in the same layout batch that expands the status
        // area. ChildLayout skips children owned by floating windows.
        for (int pane = 0; pane < PaneIndex::Count; ++pane) {
            if (pane != PaneIndex::Playback) {
                for (HWND child : PaneChildren(pane)) {
                    layout.Place(child, 0, 0, 0, 0, false);
                }
            }
        }

        layout.Place(trackList.control, 0, 0, 0, 0, false);
        frameLayout.ArrangeDisconnected(layout, controls, transport, cover.Reveal(), connectionMessage);
        return;
    }

    layout.Place(reconnect, 0, 0, 0, 0, false);
    frameLayout.Arrange(
        layout, controls, categories, trackList, transport, navigation.BrowseVisible(), showGenres, cover.Reveal());
    RequestVisible();
}

LRESULT MainWindow::OnDividerCursor(UINT, WPARAM child, LPARAM, BOOL& handled) {
    if (!library) {
        handled = FALSE;
        return 0;
    }

    POINT p {};
    GetCursorPos(&p);
    ScreenToClient(&p);

    if (frameLayout.flexible && (HWND) child == m_hWnd) {
        POINT logical { frameLayout.Logical(m_hWnd, p.x), frameLayout.Logical(m_hWnd, p.y) };
        const auto direction =
            dock.treeResizing ? dock.treeResizeDirection : frameLayout.tree.ResizeDirectionAt(logical);

        if (direction != wtl::ResizeAxis::None) {
            SetCursor(LoadCursor(nullptr, direction == wtl::ResizeAxis::Horizontal ? IDC_SIZEWE : IDC_SIZENS));

            return TRUE;
        }

        handled = FALSE;
        return 0;
    }

    const auto divider = dock.draggingDivider != Divider::None
        ? dock.draggingDivider
        : ((HWND) child == m_hWnd ? frameLayout.DividerAt(m_hWnd, p, navigation.BrowseVisible()) : Divider::None);

    if (divider == Divider::None) {
        handled = FALSE;
        return 0;
    }

    SetCursor(LoadCursor(nullptr, divider == Divider::Sidebar ? IDC_SIZEWE : IDC_SIZENS));

    return TRUE;
}

LRESULT MainWindow::OnSplitter(UINT, WPARAM, LPARAM l, BOOL&) {
    if (!library) {
        return 0;
    }

    POINT pointer { GET_X_LPARAM(l), GET_Y_LPARAM(l) };
    RECT bounds {};
    GetClientRect(&bounds);

    const int top = frameLayout.playbackTop ? Scale(FrameLayout::ToolbarHeight)
                                            : bounds.bottom - Scale(FrameLayout::PlaybackHeight);
    if (!frameLayout.playbackFloating && pointer.y >= top && pointer.y < top + Scale(FrameLayout::PlaybackHeight)) {
        dock.BeginDockGesture(m_hWnd, DockPane::Playback, -1, pointer);
        return 0;
    }

    dock.BeginResize(m_hWnd, frameLayout, pointer, navigation.BrowseVisible());
    return 0;
}

void MainWindow::Relayout() {
    RECT rect {};
    GetClientRect(&rect);
    SendMessage(WM_SIZE, 0, MAKELPARAM(rect.right, rect.bottom));

    if (dock.floating[PaneIndex::Playback]) {
        const auto host = dock.floating[PaneIndex::Playback]->window;
        ::GetClientRect(host, &rect);
        ::SendMessageW(host, WM_SIZE, 0, MAKELPARAM(rect.right, rect.bottom));
    }
}

void MainWindow::ApplyDividerExtent() {
    if (!dock.pendingDividerExtent || dock.draggingDivider == Divider::None) {
        return;
    }

    int& current = dock.draggingDivider == Divider::Sidebar ? frameLayout.sideWidth : frameLayout.categoryHeight;
    int next = *dock.pendingDividerExtent;
    dock.pendingDividerExtent.reset();

    if (current == next) {
        return;
    }

    current = next;
    Relayout();
}
