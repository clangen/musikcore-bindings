#include "app/main-window.h"
#include "shared/layout/child-layout.h"

LRESULT MainWindow::OnResizeStart(UINT, WPARAM, LPARAM, BOOL&) {
    frameLayout.BeginResize();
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

void MainWindow::ArrangeChildren() {
    RECT client {};
    GetClientRect(&client);
    int topHeight = Scale(FrameLayout::ToolbarHeight);
    int margin = Scale(3);
    wtl::ChildLayout layout(m_hWnd);
    layout.Place(libraryChoice, 0, 0, client.right, topHeight, {}, HWND_BOTTOM);
    int buttonWidth = Scale(23);

    // Match the gutter's parity so the toolbar has equal space above and below.
    buttonWidth += (TabPaneEdge() - buttonWidth) & 1;
    int buttonTop = (TabPaneEdge() - buttonWidth) / 2;
    const bool foldersEnabled = !navigation.browsingRemote && !connecting;

    if (bool(folders.IsWindowEnabled()) != foldersEnabled) {
        folders.EnableWindow(foldersEnabled);
    }

    HWND tools[] { settingsButton, eqButton, folders };

    for (int i = 0; i < 3; ++i) {
        int x = client.right - margin - buttonWidth * (i + 1) - margin * i;
        layout.Place(tools[i], x, buttonTop, buttonWidth, buttonWidth, {}, HWND_TOP);
    }

    frameLayout.Arrange(layout, { sourcePane.Window(), status, coverView, equalizer, equalizerHeading, visualsButton },
        categories, trackList, transport, navigation.BrowseVisible(), showGenres, cover.Reveal());
    RequestVisible();
}

LRESULT MainWindow::OnDividerCursor(UINT, WPARAM child, LPARAM, BOOL& handled) {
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
    POINT pointer { GET_X_LPARAM(l), GET_Y_LPARAM(l) };
    RECT bounds {};
    GetClientRect(&bounds);

    if (!frameLayout.playbackFloating && !frameLayout.tree.Contains(DockItem::Playback) &&
        (frameLayout.playbackTop ? pointer.y < Scale(FrameLayout::PlaybackHeight)
                                 : pointer.y >= bounds.bottom - Scale(FrameLayout::PlaybackHeight)))
    {
        dock.BeginDockGesture(m_hWnd, DockPane::None, PaneIndex::Playback, pointer);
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
