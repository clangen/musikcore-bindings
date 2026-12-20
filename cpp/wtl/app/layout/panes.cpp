#include "app/main-window.h"
#include "app/playback/transport-layout.h"
#include "shared/theme/caption-theme.h"

std::vector<HWND> MainWindow::PaneChildren(int index) {
    switch (index) {
        case PaneIndex::Genres:
            return { categories.genreHeading, categories.genres };
        case PaneIndex::Artists:
            return { categories.artistHeading, categories.artists };
        case PaneIndex::Albums:
            return { categories.albumHeading, categories.albums };
        case PaneIndex::Equalizer:
            return { equalizerHeading, equalizer };
        case PaneIndex::Sources:
            return { sourcePane.Window() };
        default:
            return { transport.shuffle, transport.repeat, transport.mute, visualsButton, transport.previous,
                transport.playPause, transport.stop, transport.next, transport.nowPlaying, transport.credits,
                transport.elapsed, transport.position, transport.durationLabel, transport.volumeLabel, transport.volume,
                transport.volumePercent, coverView };
    }
}

DockItem MainWindow::PaneItem(int index) {
    const DockItem items[] { DockItem::Genres, DockItem::Artists, DockItem::Albums, DockItem::Equalizer,
        DockItem::Sources, DockItem::Playback };
    return items[index];
}

void MainWindow::UnhostPane(int index) {
    if (!dock.floating[index]) {
        return;
    }

    auto pane = std::move(dock.floating[index]);

    for (auto& child : pane->children) {
        ::SetParent(child.first, m_hWnd);
    }

    ::DestroyWindow(pane->window);
    if (!closing) {
        SetFonts();
    }

    if (index == PaneIndex::Playback) {
        frameLayout.playbackFloating = false;
    }
}

void MainWindow::DockFloating(int index) {
    if (!dock.floating[index]) {
        return;
    }

    if (index == PaneIndex::Playback) {
        UnhostPane(index);
    }
    else {
        const SIZE originalSize = DockPaneSize(index);
        UnhostPane(index);
        frameLayout.tree.Move(PaneItem(index), DockItem::Tracks, DockEdge::Left, originalSize);
    }
    CommitDocking();
}

RECT MainWindow::DockPaneBounds(int index) {
    RECT bounds {};

    for (HWND child : this->PaneChildren(index)) {
        if (!child || !::IsWindowVisible(child)) {
            continue;
        }

        RECT r {};
        ::GetWindowRect(child, &r);
        UnionRect(&bounds, &bounds, &r);
    }

    return bounds;
}

SIZE MainWindow::DockPaneSize(int index) {
    if (!dock.floating[index] && frameLayout.flexible) {
        const RECT bounds = frameLayout.tree.Bounds(PaneItem(index));

        if (!IsRectEmpty(&bounds)) {
            return { bounds.right - bounds.left, bounds.bottom - bounds.top };
        }
    }

    HWND host = m_hWnd;
    RECT bounds = this->DockPaneBounds(index);

    if (const auto& pane = dock.floating[index]) {
        host = pane->window;
        ::GetClientRect(host, &bounds);

        if (pane->heading) {
            bounds.bottom = std::max(bounds.top, bounds.bottom - pane->scale(wtl::FloatingPane::HeaderHeight));
        }
    }

    return { frameLayout.Logical(host, bounds.right - bounds.left),
        frameLayout.Logical(host, bounds.bottom - bounds.top) };
}

void MainWindow::FloatPane(int index, POINT point) {
    if (dock.floating[index]) {
        return;
    }

    auto children = PaneChildren(index);
    const RECT bounds = this->DockPaneBounds(index);

    if (IsRectEmpty(&bounds)) {
        return;
    }

    auto pane = std::make_unique<wtl::FloatingPane>();
    pane->owner = m_hWnd;
    pane->movingMessage = FloatingMoving;
    pane->movedMessage = FloatingMoved;
    pane->closeMessage = FloatingClose;
    // A detached pane follows its own monitor even when the main frame stays put.
    pane->scale = [this, host = pane.get()](int value) {
        return frameLayout.Pixels(host->window, value);
    };

    pane->font = [this, host = pane.get()] {
        return FontFor(host->window);
    };

    pane->dpiChanged = [this] {
        SetFonts();
    };

    pane->fixedHeading = index < PaneIndex::Sources;

    if (index == PaneIndex::Playback) {
        pane->clientHeight = [this, host = pane.get()](int width) {
            const int logicalWidth = frameLayout.Logical(host->window, width);
            const int height = logicalWidth < TransportLayout::CompactThreshold ? TransportLayout::CompactHeight
                                                                                : FrameLayout::PlaybackHeight;
            return host->scale(wtl::FloatingPane::HeaderHeight + height);
        };

        pane->arrangeContent = [this](wtl::ChildLayout& layout, int header) {
            frameLayout.ArrangeFloatingPlayback(layout, header, coverView, visualsButton, transport, cover.Reveal());
        };
    }

    pane->index = index;
    constexpr SIZE MinimumPane { 180, 70 };
    pane->initial = { std::max<LONG>(Scale(MinimumPane.cx), bounds.right - bounds.left),
        std::max<LONG>(Scale(MinimumPane.cy), bounds.bottom - bounds.top) };
    int extraHeader = index >= PaneIndex::Sources ? Scale(wtl::FloatingPane::HeaderHeight) : 0;
    pane->initial.cy += extraHeader;
    static const wchar_t* titles[] { L"Genres", L"Artists", L"Albums", L"Equalizer", L"Sources", L"Playback" };
    WNDCLASSW wc {};
    wc.lpfnWndProc = wtl::FloatingPane::WindowProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"MusikcubeFloatingPane";
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    RegisterClassW(&wc);
    POINT screen = point;
    ClientToScreen(&screen);
    DWORD style = WS_POPUP | WS_THICKFRAME | WS_CLIPCHILDREN;
    RECT outer { 0, 0, pane->initial.cx, pane->initial.cy };
    AdjustWindowRectExForDpi(&outer, style, FALSE, WS_EX_TOOLWINDOW, GetDpiForWindow(m_hWnd));
    HWND host = CreateWindowExW(WS_EX_TOOLWINDOW, wc.lpszClassName, titles[index], style, screen.x - Scale(40),
        screen.y - Scale(20), outer.right - outer.left, outer.bottom - outer.top, m_hWnd, nullptr, wc.hInstance,
        pane.get());
    if (!host) {
        return;
    }

    wtl::ApplyCaptionTheme(host);

    if (extraHeader) {
        pane->heading = CreateWindowExW(0, L"STATIC", titles[index], WS_CHILD | WS_VISIBLE | SS_NOTIFY, 0, 0,
            pane->initial.cx, extraHeader, host, nullptr, wc.hInstance, nullptr);
        SetWindowSubclass(pane->heading, wtl::FloatingPane::HeadingInput, 1, reinterpret_cast<DWORD_PTR>(pane.get()));
    }

    for (HWND child : children) {
        if (!child) {
            continue;
        }

        RECT r {};
        ::GetWindowRect(child, &r);
        OffsetRect(&r, -bounds.left, -bounds.top + extraHeader);
        pane->children.emplace_back(child, r);
        ::SetParent(child, host);
        ::SetWindowPos(
            child, nullptr, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOZORDER | SWP_NOACTIVATE);
    }

    dock.floating[index] = std::move(pane);
    if (index == PaneIndex::Playback) {
        frameLayout.playbackFloating = true;
    }
    else {
        frameLayout.flexible = true;
        frameLayout.tree.Remove(PaneItem(index));
    }

    SetFonts();
    dock.floating[index]->RefreshLayout();
    ::ShowWindow(host, SW_SHOWNOACTIVATE);
    Relayout();
}

LRESULT MainWindow::OnFloatingMove(UINT, WPARAM index, LPARAM l, BOOL&) {
    const POINT point { GET_X_LPARAM(l), GET_Y_LPARAM(l) };
    if (index == PaneIndex::Playback) {
        if (dock.activePane != DockPane::Playback) {
            dock.activePane = DockPane::Playback;
            ShowDockTargets();
        }

        dock.hover = frameLayout.DockTarget(m_hWnd, dock.dividerGuide, DockPane::Playback, point);
        return 0;
    }

    dock.categoryDrag = static_cast<int>(index);
    UpdatePaneDrop(point);
    return 0;
}

LRESULT MainWindow::OnFloatingMoveEnd(UINT, WPARAM index, LPARAM, BOOL&) {
    const auto playbackTop = dock.hover;
    auto target = dock.itemHover;
    auto edge = dock.edgeHover;
    bool root = dock.rootHover;
    BOOL handled = FALSE;
    OnLostCapture(0, 0, 0, handled);

    if (index == PaneIndex::Playback) {
        if (playbackTop && dock.floating[index]) {
            frameLayout.playbackTop = *playbackTop;
            DockFloating(PaneIndex::Playback);
        }

        return 0;
    }

    if (index < dock.floating.size() && dock.floating[index] && edge && (target || root)) {
        const SIZE originalSize = this->DockPaneSize(static_cast<int>(index));
        UnhostPane(static_cast<int>(index));

        if (root) {
            frameLayout.tree.MoveToRoot(PaneItem(static_cast<int>(index)), *edge, originalSize);
        }
        else {
            frameLayout.tree.Move(PaneItem(static_cast<int>(index)), *target, *edge, originalSize);
        }

        CommitDocking();
    }

    return 0;
}

LRESULT MainWindow::OnPaneView(WORD, WORD id, HWND, BOOL&) {
    int pane = id - IDM_VIEW_GENRES;

    if (!frameLayout.flexible) {
        frameLayout.tree.Reset(frameLayout.sourcesRight, frameLayout.categoryOrder);
        frameLayout.flexible = true;
    }

    if (pane == PaneIndex::Genres) {
        showGenres = true;
    }

    if (!frameLayout.tree.Contains(PaneItem(pane))) {
        frameLayout.tree.Move(PaneItem(pane), DockItem::Tracks, DockEdge::Top);
    }

    CommitDocking();
    return 0;
}

LRESULT MainWindow::OnResetLayout(WORD, WORD, HWND, BOOL&) {
    for (int i = 0; i < static_cast<int>(dock.floating.size()); ++i) {
        UnhostPane(i);
    }

    if (equalizer) {
        ::DestroyWindow(equalizer);
        equalizer = nullptr;
    }

    equalizerHeading.ShowWindow(SW_HIDE);
    showGenres = true;
    dock.hoverDockMenu = dock.pressedDockMenu = -1;
    frameLayout.ResetDocking();
    CommitDocking();

    for (HWND heading :
        { categories.genreHeading.m_hWnd, categories.artistHeading.m_hWnd, categories.albumHeading.m_hWnd })
    {
        ::InvalidateRect(heading, nullptr, FALSE);
    }

    return 0;
}

void MainWindow::HidePane(int pane) {
    if (dock.floating[pane]) {
        UnhostPane(pane);
    }

    if (!frameLayout.flexible) {
        frameLayout.tree.Reset(frameLayout.sourcesRight, frameLayout.categoryOrder);
        frameLayout.flexible = true;
    }

    frameLayout.tree.Remove(PaneItem(pane));

    if (pane == PaneIndex::Equalizer && equalizer) {
        ::DestroyWindow(equalizer);
        equalizer = nullptr;
    }

    CommitDocking();
}

LRESULT MainWindow::OnDockCommand(WORD, WORD id, HWND, BOOL&) {
    if (id == IDM_DOCK_SOURCES) {
        frameLayout.sourcesRight = !frameLayout.sourcesRight;

        if (frameLayout.flexible) {
            frameLayout.tree.Move(
                DockItem::Sources, DockItem::Tracks, frameLayout.sourcesRight ? DockEdge::Right : DockEdge::Left);
        }
    }
    else {
        frameLayout.playbackTop = !frameLayout.playbackTop;

        UnhostPane(PaneIndex::Playback);
    }

    CommitDocking();
    return 0;
}

void MainWindow::CommitDocking() {
    Relayout();

    const auto isFloating = [](const auto& pane) {
        return bool(pane);
    };

    if (std::any_of(this->dock.floating.begin(), this->dock.floating.end(), isFloating)) {
        return;
    }

    if (!frameLayout.SaveDocking()) {
        session.activityLog.Append(L"Could not save the docking layout.");
    }
}

LRESULT MainWindow::OnFloatingClose(UINT, WPARAM index, LPARAM, BOOL&) {
    if (index < dock.floating.size()) {
        DockFloating(static_cast<int>(index));
    }

    return 0;
}
