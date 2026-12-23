#include "app/main-window.h"
#include "shared/theme/menu.h"
#include "shared/layout/dock-overlay.h"
#include "shared/drawing/panel.h"
#include "shared/drawing/icon-cache.h"

namespace {
    constexpr int DockMargin = 8;
    constexpr int EdgeTargetSize = 27;
    constexpr int MinimumTargetSize = 16;
    constexpr int HeadingMenuWidth = 22;
    constexpr SIZE DockLabelSize { 76, 30 };
}

void MainWindow::CreateDockOverlays() {
    dock.dividerGuide.Create(m_hWnd, rcDefault, nullptr, WS_CHILD | SS_GRAYRECT);

    for (auto& target : dock.targets) {
        target.Create(m_hWnd, rcDefault, L"", WS_CHILD | SS_CENTER | SS_CENTERIMAGE | WS_BORDER);
    }

    dock.dragLabel.Create(m_hWnd, rcDefault, L"", WS_CHILD | SS_CENTER | SS_CENTERIMAGE | WS_BORDER);

    // Let Windows composite the drag visuals above the owner-drawn lists.
    for (auto* overlay : { &dock.dividerGuide, &dock.dragLabel }) {
        wtl::ConfigureDockOverlay(*overlay);
    }

    for (auto& target : dock.targets) {
        wtl::ConfigureDockOverlay(target);
    }
}

void MainWindow::ShowDockTargets() {
    RECT bounds {};
    GetClientRect(&bounds);
    const bool isPlayback = dock.activePane == DockPane::Playback;
    const int width = Scale(DockLabelSize.cx);
    const int height = Scale(DockLabelSize.cy);
    const int margin = Scale(DockMargin);

    for (int i = 0; i < 2; ++i) {
        dock.targets[i].SetWindowText(isPlayback ? (i ? L"Bottom" : L"Top") : (i ? L"Right" : L"Left"));
        dock.targets[i].SetFont(boldFont);
        int x = isPlayback ? (bounds.right - width) / 2 : (i ? bounds.right - width - margin : margin);
        int y = isPlayback ? (i ? bounds.bottom - height - margin : margin) : (bounds.bottom - height) / 2;
        dock.targets[i].SetWindowPos(HWND_TOP, x, y, width, height, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    }
}

void MainWindow::StartDockDrag(DockPane pane, POINT point) {
    dock.activePane = pane;
    ShowDockTargets();
    dock.dragLabel.SetWindowText(pane == DockPane::Playback ? L"Playback" : L"Sources");
    dock.dragLabel.SetFont(boldFont);
    dock.PositionDragLabel(m_hWnd, frameLayout, point);
}

void MainWindow::UpdatePaneDrop(POINT point) {
    const auto dragged = PaneItem(dock.categoryDrag);
    frameLayout.ArrangeDockTree(frameLayout.tree, m_hWnd, showGenres, navigation.BrowseVisible());
    std::optional<DockEdge> edge;
    bool root = false;

    for (int i = 7; i >= 0; --i) {
        if (!dock.targets[i].IsWindowVisible()) {
            continue;
        }

        RECT bounds {};
        dock.targets[i].GetWindowRect(&bounds);
        ::MapWindowPoints(nullptr, m_hWnd, reinterpret_cast<POINT*>(&bounds), 2);

        if (PtInRect(&bounds, point)) {
            edge = static_cast<DockEdge>(i % DockController::EdgeCount);
            root = i >= DockController::EdgeCount;
            break;
        }
    }

    if (!edge) {
        POINT logical { frameLayout.Logical(m_hWnd, point.x), frameLayout.Logical(m_hWnd, point.y) };
        dock.itemHover = frameLayout.tree.Hit(logical);

        if (dock.itemHover == dragged) {
            dock.itemHover.reset();
        }

        if (dock.itemHover) {
            edge = DockTree::EdgeAt(frameLayout.tree.Bounds(*dock.itemHover), logical);
        }
    }

    const bool highlightChanged = dock.edgeHover != edge || dock.rootHover != root;
    dock.edgeHover = edge;
    dock.rootHover = root;
    RECT client {};
    GetClientRect(&client);
    const int size = Scale(EdgeTargetSize);
    const int gap = Scale(2);
    const int margin = Scale(DockMargin);
    const wchar_t* labels[] { L"\x25C0", L"\x25B6", L"\x25B2", L"\x25BC" };
    const POINT outer[] { { margin, (client.bottom - size) / 2 },
        { client.right - size - margin, (client.bottom - size) / 2 }, { (client.right - size) / 2, margin },
        { (client.right - size) / 2, client.bottom - size - margin } };
    for (int i = 0; i < DockController::EdgeCount; ++i) {
        auto& target = dock.targets[i + DockController::EdgeCount];

        if (!target.IsWindowVisible()) {
            target.SetWindowText(labels[i]);
            target.SetFont(boldFont);
        }

        wtl::PlaceDockOverlay(target, outer[i].x, outer[i].y, size, size);

        if (highlightChanged) {
            target.Invalidate(FALSE);
        }
    }

    if (!dock.itemHover && !root) {
        for (int i = 0; i < DockController::EdgeCount; ++i) {
            dock.targets[i].ShowWindow(SW_HIDE);
        }

        dock.dividerGuide.ShowWindow(SW_HIDE);
        return;
    }

    RECT target = root ? frameLayout.tree.RootBounds() : frameLayout.tree.Bounds(*dock.itemHover);
    int centerX = Scale((target.left + target.right) / 2);
    int centerY = Scale((target.top + target.bottom) / 2);
    const int paneExtent = Scale(std::min(target.right - target.left, target.bottom - target.top));
    const int innerSize = std::min(size, std::max(0, (paneExtent - 2 * gap) / 3));
    const POINT positions[] { { centerX - 3 * innerSize / 2 - gap, centerY - innerSize / 2 },
        { centerX + innerSize / 2 + gap, centerY - innerSize / 2 },
        { centerX - innerSize / 2, centerY - 3 * innerSize / 2 - gap },
        { centerX - innerSize / 2, centerY + innerSize / 2 + gap } };
    for (int i = 0; i < DockController::EdgeCount && !root; ++i) {
        auto& target = dock.targets[i];

        if (innerSize < Scale(MinimumTargetSize)) {
            target.ShowWindow(SW_HIDE);
            continue;
        }

        if (!target.IsWindowVisible()) {
            target.SetWindowText(labels[i]);
            target.SetFont(boldFont);
        }

        wtl::PlaceDockOverlay(target, positions[i].x, positions[i].y, innerSize, innerSize);

        if (highlightChanged) {
            target.Invalidate(FALSE);
        }
    }

    if (root) {
        for (int i = 0; i < DockController::EdgeCount; ++i) {
            dock.targets[i].ShowWindow(SW_HIDE);
        }
    }

    if (edge) {
        this->PreviewDockSplit(*edge, root);
    }
    else {
        dock.dividerGuide.ShowWindow(SW_HIDE);
    }
}

void MainWindow::PreviewDockSplit(DockEdge edge, bool root) {
    DockTree preview;
    const auto item = PaneItem(dock.categoryDrag);
    const auto size = this->DockPaneSize(dock.categoryDrag);

    if (!preview.Deserialize(frameLayout.tree.Serialize())) {
        dock.dividerGuide.ShowWindow(SW_HIDE);
        return;
    }

    frameLayout.ArrangeDockTree(preview, m_hWnd, showGenres, navigation.BrowseVisible());

    if (!(root ? preview.MoveToRoot(item, edge, size) : preview.Move(item, *dock.itemHover, edge, size))) {
        dock.dividerGuide.ShowWindow(SW_HIDE);
        return;
    }

    frameLayout.ArrangeDockTree(preview, m_hWnd, showGenres, navigation.BrowseVisible());
    const RECT bounds = preview.Bounds(item);
    const int thickness = this->Scale(DockTree::SplitterGap);
    const bool horizontal = edge == DockEdge::Left || edge == DockEdge::Right;
    const int x =
        this->Scale(edge == DockEdge::Left ? bounds.right : bounds.left) - (edge == DockEdge::Right ? thickness : 0);
    const int y =
        this->Scale(edge == DockEdge::Top ? bounds.bottom : bounds.top) - (edge == DockEdge::Bottom ? thickness : 0);
    const int width = horizontal ? thickness : this->Scale(bounds.right) - this->Scale(bounds.left);
    const int height = horizontal ? this->Scale(bounds.bottom) - this->Scale(bounds.top) : thickness;
    wtl::PlaceDockOverlay(dock.dividerGuide, x, y, width, height);
}

int MainWindow::CategoryTarget(POINT point) {
    HWND headings[] { categories.genreHeading, categories.artistHeading, categories.albumHeading };
    HWND lists[] { categories.genres, categories.artists, categories.albums };

    for (int i = 0; i < 3; ++i) {
        if (!::IsWindowVisible(headings[i])) {
            continue;
        }

        RECT rect {};
        ::GetWindowRect(headings[i], &rect);
        ::MapWindowPoints(nullptr, m_hWnd, reinterpret_cast<POINT*>(&rect), 2);
        RECT pane = rect;
        RECT list {};
        ::GetWindowRect(lists[i], &list);
        ::MapWindowPoints(nullptr, m_hWnd, reinterpret_cast<POINT*>(&list), 2);
        pane.bottom = list.bottom;

        if (PtInRect(&pane, point)) {
            dock.dividerGuide.SetWindowPos(HWND_TOP, rect.left, rect.bottom - Scale(3), rect.right - rect.left,
                Scale(3), SWP_NOACTIVATE | SWP_SHOWWINDOW);
            return i;
        }
    }

    dock.dividerGuide.ShowWindow(SW_HIDE);

    return -1;
}

LRESULT CALLBACK MainWindow::CategoryDockInput(HWND hwnd, UINT message, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR data) {
    auto& self = *reinterpret_cast<MainWindow*>(data);
    int category = PaneIndex::Equalizer;

    if (hwnd == self.categories.genreHeading) {
        category = PaneIndex::Genres;
    }
    else if (hwnd == self.categories.artistHeading) {
        category = PaneIndex::Artists;
    }
    else if (hwnd == self.categories.albumHeading) {
        category = PaneIndex::Albums;
    }

    if (message == WM_SETTEXT) {
        // Store the caption without letting the static control draw over our
        // custom heading while the first category counts are coming in.
        const auto result = ::DefWindowProcW(hwnd, message, w, l);
        ::InvalidateRect(hwnd, nullptr, FALSE);
        return result;
    }

    if (message == WM_SIZE || message == WM_WINDOWPOSCHANGED || message == WM_SETFONT || message == WM_SHOWWINDOW) {
        LRESULT result = DefSubclassProc(hwnd, message, w, l);
        ::InvalidateRect(hwnd, nullptr, FALSE);

        return result;
    }

    if (message == WM_ERASEBKGND) {
        return 1;
    }

    if (message == WM_PAINT || message == WM_PRINTCLIENT) {
        PAINTSTRUCT paint {};
        HDC output = message == WM_PAINT ? ::BeginPaint(hwnd, &paint) : reinterpret_cast<HDC>(w);
        RECT bounds {};
        ::GetClientRect(hwnd, &bounds);
        wtl::PaintOpaque(hwnd, output, bounds, [&](HDC dc) {
            const auto& palette = wtl::Theme::Current();
            const bool categoryHeading = category < PaneIndex::CategoryCount;
            SetDCBrushColor(dc, categoryHeading ? palette.sectionHeading : palette.heading);
            FillRect(dc, &bounds, (HBRUSH) GetStockObject(DC_BRUSH));
            SetBkMode(dc, TRANSPARENT);
            const bool filtered =
                categoryHeading && self.categories.HasNameFilter(static_cast<CategoryField>(category));
            SetTextColor(dc, filtered ? palette.filterText : palette.headingText);
            SelectObject(dc, (HFONT)::SendMessageW(hwnd, WM_GETFONT, 0, 0));
            wchar_t title[80] {};
            ::GetWindowTextW(hwnd, title, 80);
            RECT text = bounds;
            text.left += self.frameLayout.Pixels(hwnd, 6);
            text.right -= self.frameLayout.Pixels(hwnd, HeadingMenuWidth);
            DrawTextW(dc, title, -1, &text, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
            RECT button = bounds;
            button.left = std::max(button.left, button.right - self.frameLayout.Pixels(hwnd, 19));

            if (self.dock.hoverDockMenu == category) {
                RECT highlight = button;
                InflateRect(&highlight, -self.frameLayout.Pixels(hwnd, 2), -self.frameLayout.Pixels(hwnd, 2));
                SetDCBrushColor(dc,
                    self.dock.pressedDockMenu == category ? wtl::Theme::Current().dockPressed
                                                          : wtl::Theme::Current().dockHover);
                FillRect(dc, &highlight, (HBRUSH) GetStockObject(DC_BRUSH));
            }

            int cx = (button.left + button.right) / 2;
            int cy = (button.top + button.bottom) / 2;
            const int size = self.frameLayout.Pixels(hwnd, 12);
            DrawIconEx(dc, cx - size / 2, cy - size / 2, wtl::LoadThemedIcon(L"pan-down", size), size, size, 0, nullptr,
                DI_NORMAL);
        });

        if (message == WM_PAINT) {
            ::EndPaint(hwnd, &paint);
        }

        return 0;
    }

    if (message == WM_MOUSEMOVE) {
        RECT bounds {};
        ::GetClientRect(hwnd, &bounds);
        POINT point { GET_X_LPARAM(l), GET_Y_LPARAM(l) };
        bool over =
            PtInRect(&bounds, point) && point.x >= bounds.right - self.frameLayout.Pixels(hwnd, HeadingMenuWidth);
        int next = over ? category : -1;

        if (self.dock.hoverDockMenu != next) {
            self.dock.hoverDockMenu = next;
            ::InvalidateRect(hwnd, nullptr, FALSE);
        }

        TRACKMOUSEEVENT track { sizeof(track), TME_LEAVE, hwnd, 0 };
        TrackMouseEvent(&track);
    }

    if (message == WM_MOUSELEAVE && self.dock.hoverDockMenu == category) {
        self.dock.hoverDockMenu = -1;
        ::InvalidateRect(hwnd, nullptr, FALSE);
    }

    if (message == WM_CAPTURECHANGED && self.dock.pressedDockMenu == category) {
        self.dock.pressedDockMenu = -1;
        ::InvalidateRect(hwnd, nullptr, FALSE);
    }

    if (message == WM_LBUTTONUP && self.dock.pressedDockMenu == category) {
        RECT bounds {};
        ::GetClientRect(hwnd, &bounds);
        POINT pointer { GET_X_LPARAM(l), GET_Y_LPARAM(l) };
        bool activate =
            PtInRect(&bounds, pointer) && pointer.x >= bounds.right - self.frameLayout.Pixels(hwnd, HeadingMenuWidth);
        self.dock.pressedDockMenu = -1;
        ReleaseCapture();
        ::InvalidateRect(hwnd, nullptr, FALSE);

        if (activate) {
            HMENU menu = CreatePopupMenu();
            AppendMenuW(menu, MF_STRING, 1, Localize(L"hide").c_str());
            POINT point { bounds.right, bounds.bottom };
            ::ClientToScreen(hwnd, &point);
            int command = wtl::Theme::TrackMenu(menu, TPM_RETURNCMD | TPM_RIGHTALIGN, point.x, point.y, self);
            DestroyMenu(menu);

            if (command == 1) {
                self.HidePane(category);
            }
        }

        return 0;
    }

    if (message == WM_LBUTTONDOWN) {
        RECT bounds {};
        ::GetClientRect(hwnd, &bounds);

        if (GET_X_LPARAM(l) >= bounds.right - self.frameLayout.Pixels(hwnd, HeadingMenuWidth)) {
            self.dock.hoverDockMenu = self.dock.pressedDockMenu = category;
            ::SetCapture(hwnd);
            ::InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }

        if (self.dock.floating[category]) {
            ReleaseCapture();
            POINT screen {};
            GetCursorPos(&screen);
            ::SendMessageW(
                self.dock.floating[category]->window, WM_NCLBUTTONDOWN, HTCAPTION, MAKELPARAM(screen.x, screen.y));
            return 0;
        }

        POINT pointer { GET_X_LPARAM(l), GET_Y_LPARAM(l) };
        ::MapWindowPoints(hwnd, self.m_hWnd, &pointer, 1);
        self.dock.BeginDockGesture(self.m_hWnd, DockPane::None, category, pointer);
        return 0;
    }

    return DefSubclassProc(hwnd, message, w, l);
}

LRESULT CALLBACK MainWindow::PlaybackDockInput(HWND hwnd, UINT message, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR data) {
    if (message == WM_LBUTTONDOWN) {
        auto& self = *reinterpret_cast<MainWindow*>(data);
        POINT point { GET_X_LPARAM(l), GET_Y_LPARAM(l) };
        ::MapWindowPoints(hwnd, self.m_hWnd, &point, 1);
        self.dock.BeginDockGesture(self.m_hWnd, DockPane::Playback, -1, point);
        return 0;
    }

    return DefSubclassProc(hwnd, message, w, l);
}
