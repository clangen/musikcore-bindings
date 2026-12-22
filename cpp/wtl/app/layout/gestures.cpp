#include "app/main-window.h"

namespace {
    HCURSOR CopyCursor() {
        // OLE's copy cursor has the arrow and plus badge used by native drops.
        // Windows doesn't expose it as an IDC_* cursor.
        static const auto cursor = [] {
            if (auto ole = GetModuleHandleW(L"ole32.dll")) {
                if (auto copy = LoadCursorW(ole, MAKEINTRESOURCEW(3))) {
                    return copy;
                }
            }
            return LoadCursor(nullptr, IDC_ARROW);
        }();
        return cursor;
    }
}

LRESULT MainWindow::OnMove(UINT, WPARAM, LPARAM l, BOOL&) {
    POINT pointer { GET_X_LPARAM(l), GET_Y_LPARAM(l) };

    if (dock.treeResizing) {
        if (dock.ResizeTree(m_hWnd, frameLayout, pointer)) {
            ArrangeChildren();
        }

        return 0;
    }

    if (dock.pendingDock != DockPane::None || dock.pendingCategory >= 0) {
        int x = std::max(1, GetSystemMetricsForDpi(SM_CXDRAG, GetDpiForWindow(m_hWnd)) / 2);
        int y = std::max(1, GetSystemMetricsForDpi(SM_CYDRAG, GetDpiForWindow(m_hWnd)) / 2);

        if (std::abs(pointer.x - dock.dragOrigin.x) < x && std::abs(pointer.y - dock.dragOrigin.y) < y) {
            return 0;
        }

        if (dock.pendingCategory >= 0) {
            if (!frameLayout.flexible) {
                frameLayout.PrepareDocking(m_hWnd, showGenres, navigation.BrowseVisible());
            }

            dock.categoryDrag = dock.pendingCategory;
            dock.pendingCategory = -1;
            const wchar_t* labels[] { L"Genres", L"Artists", L"Albums", L"Equalizer", L"Sources", L"Playback" };
            dock.dragLabel.SetWindowText(labels[dock.categoryDrag]);
            dock.dragLabel.SetFont(boldFont);
        }
        else {
            auto pane = dock.pendingDock;
            dock.pendingDock = DockPane::None;
            StartDockDrag(pane, pointer);
        }
    }

    if (dock.categoryDrag >= 0) {
        POINT point { GET_X_LPARAM(l), GET_Y_LPARAM(l) };
        UpdatePaneDrop(point);
        dock.PositionDragLabel(m_hWnd, frameLayout, point);
        SetCursor(LoadCursor(nullptr, IDC_SIZEALL));
        return 0;
    }

    if (dock.activePane != DockPane::None) {
        POINT pointer { GET_X_LPARAM(l), GET_Y_LPARAM(l) };
        const auto previousHover = dock.hover;
        dock.hover = frameLayout.DockTarget(m_hWnd, dock.dividerGuide, dock.activePane, pointer);
        dock.PositionDragLabel(m_hWnd, frameLayout, pointer);
        if (previousHover != dock.hover) {
            for (int i = 0; i < 2; ++i) {
                dock.targets[i].Invalidate(FALSE);
            }
        }

        return 0;
    }

    if (dragRow >= 0) {
        auto target = FindDropTarget({ GET_X_LPARAM(l), GET_Y_LPARAM(l) });
        ShowDropTarget(target);
        SetCursor(
            target.sidebarRow >= 0 ? CopyCursor() : LoadCursor(nullptr, target.trackRow >= 0 ? IDC_ARROW : IDC_NO));
    }

    if (dock.draggingDivider != Divider::None) {
        dock.pendingDividerExtent = frameLayout.Preview(m_hWnd, dock.dividerGuide, dock.draggingDivider, l, false);

        if (!dock.dividerTimerPending) {
            dock.dividerTimerPending = SetTimer(DividerTimer, FrameIntervalMs) != 0;

            if (!dock.dividerTimerPending) {
                ApplyDividerExtent();
            }
        }
    }

    return 0;
}

LRESULT MainWindow::OnLostCapture(UINT, WPARAM, LPARAM, BOOL&) {
    if (dock.draggingDivider != Divider::None && dock.pendingDividerExtent) {
        ApplyDividerExtent();
    }

    KillTimer(DividerTimer);
    dock.dividerTimerPending = false;
    dock.pendingDividerExtent.reset();
    if (dragRow >= 0) {
        SetCursor(LoadCursor(nullptr, IDC_ARROW));
    }
    ShowDropTarget({});
    dragRow = -1;
    dragSelection = {};
    draggedPlaylist = 0;
    draggedPlaylistRows.clear();
    categoryTrackDrag = false;

    if (dock.draggingDivider != Divider::None || dock.activePane != DockPane::None) {
        dock.dividerGuide.ShowWindow(SW_HIDE);
    }

    dock.activePane = DockPane::None;
    dock.pendingDock = DockPane::None;
    dock.pendingCategory = -1;
    dock.categoryDrag = -1;
    dock.categoryHover = -1;
    const bool finishResize = dock.FinishResize(m_hWnd, frameLayout);
    dock.itemHover.reset();
    dock.edgeHover.reset();
    dock.rootHover = false;
    dock.dividerGuide.ShowWindow(SW_HIDE);
    dock.hover.reset();
    dock.dragLabel.ShowWindow(SW_HIDE);

    for (auto& target : dock.targets) {
        target.ShowWindow(SW_HIDE);
    }

    for (HWND heading :
        { categories.genreHeading.m_hWnd, categories.artistHeading.m_hWnd, categories.albumHeading.m_hWnd })
    {
        ::InvalidateRect(heading, nullptr, FALSE);
    }

    if (finishResize && !closing) {
        Relayout();
    }

    return 0;
}

bool MainWindow::CancelDrag() {
    if (dragRow < 0 && dock.draggingDivider == Divider::None && dock.activePane == DockPane::None &&
        dock.categoryDrag < 0 && dock.pendingDock == DockPane::None && dock.pendingCategory < 0)
    {
        return false;
    }

    ReleaseCapture();

    return true;
}

LRESULT MainWindow::OnRelease(UINT, WPARAM, LPARAM l, BOOL&) {
    if (dock.treeResizing) {
        ReleaseCapture();
        CommitDocking();
        return 0;
    }

    if (dock.pendingDock != DockPane::None || dock.pendingCategory >= 0) {
        ReleaseCapture();
        return 0;
    }

    if (dock.categoryDrag >= 0) {
        int from = dock.categoryDrag;
        UpdatePaneDrop({ GET_X_LPARAM(l), GET_Y_LPARAM(l) });
        auto target = dock.itemHover;
        auto edge = dock.edgeHover;
        bool root = dock.rootHover;
        ReleaseCapture();

        if (edge && (target || root)) {
            const SIZE originalSize = this->DockPaneSize(from);
            UnhostPane(from);
            const auto item = PaneItem(from);
            frameLayout.flexible = true;

            if (root) {
                frameLayout.tree.MoveToRoot(item, *edge, originalSize);
            }
            else {
                frameLayout.tree.Move(item, *target, *edge, originalSize);
            }

            CommitDocking();
        }
        else {
            RECT client {};
            GetClientRect(&client);
            POINT point { GET_X_LPARAM(l), GET_Y_LPARAM(l) };

            if (!PtInRect(&client, point)) {
                FloatPane(from, point);
            }
        }

        return 0;
    }

    if (dock.activePane != DockPane::None) {
        auto pane = dock.activePane;
        auto target = frameLayout.DockTarget(m_hWnd, dock.dividerGuide, pane, { GET_X_LPARAM(l), GET_Y_LPARAM(l) });
        ReleaseCapture();

        if (target) {
            if (pane == DockPane::Sources) {
                frameLayout.sourcesRight = *target;

                if (frameLayout.flexible) {
                    frameLayout.tree.Move(DockItem::Sources, DockItem::Tracks,
                        *target ? DockEdge::Right : DockEdge::Left, DockPaneSize(PaneIndex::Sources));
                }
            }
            else {
                UnhostPane(PaneIndex::Playback);
                frameLayout.playbackTop = *target;
            }

            CommitDocking();
        }
        else if (pane == DockPane::Playback) {
            RECT client {};
            GetClientRect(&client);
            const POINT point { GET_X_LPARAM(l), GET_Y_LPARAM(l) };
            if (!PtInRect(&client, point)) {
                FloatPane(PaneIndex::Playback, point);
            }
        }

        return 0;
    }

    if (dock.draggingDivider != Divider::None) {
        dock.pendingDividerExtent = frameLayout.Preview(m_hWnd, dock.dividerGuide, dock.draggingDivider, l, false);
        ApplyDividerExtent();
        ReleaseCapture();
        return 0;
    }

    const int from = dragRow;
    const auto playlist = draggedPlaylist;
    auto target = FindDropTarget({ GET_X_LPARAM(l), GET_Y_LPARAM(l) });
    auto selection = std::move(dragSelection);
    auto movedRows = std::move(draggedPlaylistRows);
    bool wasCategoryDrag = categoryTrackDrag;

    if (GetCapture() == m_hWnd) {
        ReleaseCapture();
    }

    try {
        if (target.trackRow >= 0) {
            int insert = target.trackRow + int(target.after);

            if (navigation.selectedPlaylist) {
                size_t gap = trackList.SourceRow(target.trackRow) + int(target.after);
                MovePlaylistRows(movedRows, gap);
            }
            else {
                MoveRow(from, insert - int(insert > from));
            }
        }
        else if (target.sidebarRow == Navigation::NowPlayingRow) {
            if (playlist) {
                QueuePlaylist(playlist);
            }
            else if (wasCategoryDrag) {
                QueryCategoryTracks([this](api::TrackList tracks) {
                    if (tracks.Size() && CanQueueSelection()) {
                        Report(session.playback->InsertResult(tracks, MC_PLAYBACK_TRACK_APPEND));
                    }
                });
            }
            else {
                QueueSelection(selection, MC_PLAYBACK_TRACK_APPEND);
            }
        }
        else if (target.sidebarRow >= 0) {
            int index = navigation.PlaylistIndex(target.sidebarRow);

            if (index >= 0) {
                if (wasCategoryDrag) {
                    AppendCategoryTracks(navigation.playlists[index]);
                }
                else {
                    AppendSelection(selection, navigation.playlists[index]);
                }
            }
        }
    }
    catch (const api::Error& error) {
        Report(error.Result());
    }

    return 0;
}
