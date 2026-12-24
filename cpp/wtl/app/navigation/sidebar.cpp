#include "app/main-window.h"
#include "shared/controls/inline-editor.h"
#include "shared/controls/sidebar.h"
#include "shared/theme/menu.h"

bool MainWindow::ResetTrackSearch() {
    const bool hadSearch = navigation.search.GetWindowTextLength() > 0;

    if (hadSearch) {
        navigation.search.SetWindowText(L"");
    }

    this->KillTimer(SearchTimer);
    searchRefreshPending = false;

    return hadSearch;
}

LRESULT MainWindow::OnSearchChanged(WORD, WORD, HWND, BOOL&) {
    if (navigation.showQueue || navigation.selectedPlaylist) {
        ApplySearch();
    }
    else {
        SetTimer(SearchTimer, SearchDebounceMs);
        searchRefreshPending = true;
    }
    return 0;
}

void MainWindow::ApplySearch() {
    KillTimer(SearchTimer);
    const bool pending = searchRefreshPending;
    searchRefreshPending = false;

    // Enter can reopen an existing query from Now Playing or a playlist
    // without a text change. Switching back to the library runs it once.
    if (navigation.showQueue || navigation.selectedPlaylist) {
        if (!navigation.search.GetWindowTextLength()) {
            return;
        }
        navigation.sidebar.SetCurSel(1);
        SelectSidebar(false);
        navigation.sidebar.SetCurSel(navigation.ActiveRow());
    }
    else if (pending) {
        RefreshCategories();
        Refresh();
    }
}

int MainWindow::SidebarRowAt(POINT point) {
    auto hit = navigation.sidebar.SendMessage(LB_ITEMFROMPOINT, 0, MAKELPARAM(point.x, point.y));
    int row = LOWORD(hit);
    RECT rect {};

    if (HIWORD(hit) || navigation.sidebar.GetItemRect(row, &rect) == LB_ERR || !PtInRect(&rect, point)) {
        return -1;
    }

    return row;
}

void MainWindow::ChangeSidebarHighlight(int& current, int next) {
    if (current == next) {
        return;
    }

    for (int row : { current, next }) {
        RECT rect {};

        if (row >= 0 && navigation.sidebar.GetItemRect(row, &rect) != LB_ERR) {
            navigation.sidebar.InvalidateRect(&rect, FALSE);
        }
    }

    current = next;
}

LRESULT CALLBACK MainWindow::SidebarInput(HWND hwnd, UINT message, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR data) {
    auto& self = *reinterpret_cast<MainWindow*>(data);

    if (message == WM_COMMAND && (HWND) l == self.navigation.search.m_hWnd) {
        return self.SendMessage(message, w, l);
    }

    if (message == WM_CTLCOLOREDIT &&
        ((HWND) l == self.navigation.playlistEditor || (HWND) l == self.navigation.search.m_hWnd))
    {
        auto dc = (HDC) w;
        bool selected = (HWND) l == self.navigation.playlistEditor &&
            self.navigation.playlistEditRow == self.navigation.sidebar.GetCurSel();
        COLORREF background = selected ? wtl::Theme::Current().surface
            : (HWND) l == self.navigation.playlistEditor &&
                self.navigation.playlistEditRow == self.navigation.hoverSidebarRow
            ? wtl::Theme::Current().hover
            : wtl::Theme::Current().background;
        SetBkColor(dc, background);
        SetTextColor(dc, wtl::Theme::Current().foreground);
        SetDCBrushColor(dc, background);

        return (LRESULT) GetStockObject(DC_BRUSH);
    }

    if (message == WM_SIZE || message == WM_VSCROLL || message == WM_MOUSEWHEEL) {
        LRESULT result = DefSubclassProc(hwnd, message, w, l);
        self.PositionSearch();
        self.PositionPlaylistEditor();

        return result;
    }

    auto heading = [&](int row) {
        return self.navigation.IsSidebarHeading(row);
    };

    if (message == WM_MOUSEMOVE) {
        POINT point { GET_X_LPARAM(l), GET_Y_LPARAM(l) };
        int row = self.SidebarRowAt(point);
        self.ChangeSidebarHighlight(self.navigation.hoverSidebarRow, heading(row) ? -1 : row);
        RECT bounds {};
        bool overAdd = self.navigation.CanAddPlaylist(row) &&
            self.navigation.sidebar.GetItemRect(row, &bounds) != LB_ERR &&
            point.x >= bounds.right - self.frameLayout.Pixels(hwnd, 32);
        self.ChangeSidebarHighlight(self.navigation.hoverAddRow, overAdd ? row : -1);
        TRACKMOUSEEVENT tracking { sizeof(tracking), TME_LEAVE, hwnd, 0 };
        TrackMouseEvent(&tracking);
    }
    else if (message == WM_MOUSELEAVE) {
        self.ChangeSidebarHighlight(self.navigation.hoverSidebarRow, -1);
        self.ChangeSidebarHighlight(self.navigation.hoverAddRow, -1);
    }
    else if (message == WM_CAPTURECHANGED && self.navigation.pressedAddRow >= 0) {
        self.ChangeSidebarHighlight(self.navigation.pressedAddRow, -1);
    }
    else if (message == WM_LBUTTONUP && self.navigation.pressedAddRow >= 0) {
        int pressed = self.navigation.pressedAddRow;
        POINT point { GET_X_LPARAM(l), GET_Y_LPARAM(l) };
        int row = self.SidebarRowAt(point);
        RECT bounds {};
        bool activate = row == pressed && self.navigation.CanAddPlaylist(row) &&
            self.navigation.sidebar.GetItemRect(row, &bounds) != LB_ERR &&
            point.x >= bounds.right - self.frameLayout.Pixels(hwnd, 32);
        self.ChangeSidebarHighlight(self.navigation.pressedAddRow, -1);
        ReleaseCapture();

        if (activate) {
            auto source =
                row == self.navigation.globalPlaylistRow ? std::optional<int32_t> {} : self.navigation.SelectedSource();
            if (self.navigation.CanEditSmartPlaylists()) {
                POINT anchor { bounds.right, bounds.bottom };
                ::ClientToScreen(hwnd, &anchor);
                const auto ticket = self.collectionTicket;
                HMENU menu = CreatePopupMenu();
                self.AddPlaylistMenu(menu);
                int command =
                    wtl::Theme::TrackMenu(menu, TPM_RETURNCMD | TPM_RIGHTALIGN, anchor.x, anchor.y, self.m_hWnd);
                DestroyMenu(menu);
                if (ticket != self.collectionTicket) {
                    return 0;
                }
                if (command == IDM_CREATE_SMART_PLAYLIST) {
                    self.EditSmartPlaylist(0, source);
                    return 0;
                }
                if (command != IDM_CREATE_PLAYLIST) {
                    return 0;
                }
            }
            self.BeginPlaylistEdit(-1, 0, source);
        }

        return 0;
    }

    if (message == WM_CONTEXTMENU) {
        return self.SendMessage(WM_CONTEXTMENU, (WPARAM) hwnd, l);
    }

    if (message == WM_LBUTTONDOWN || message == WM_LBUTTONDBLCLK) {
        RECT bounds {};
        POINT pointer { GET_X_LPARAM(l), GET_Y_LPARAM(l) };
        const int row = self.SidebarRowAt(pointer);

        if (row == Navigation::SearchRow) {
            self.BeginSearch();
            return 0;
        }

        if (row >= 0 && self.navigation.CanAddPlaylist(row) &&
            self.navigation.sidebar.GetItemRect(row, &bounds) != LB_ERR && PtInRect(&bounds, pointer) &&
            pointer.x >= bounds.right - self.frameLayout.Pixels(hwnd, 32))
        {
            self.ChangeSidebarHighlight(self.navigation.hoverAddRow, row);
            self.ChangeSidebarHighlight(self.navigation.pressedAddRow, row);
            ::SetCapture(hwnd);
            return 0;
        }

        if (const int index = self.navigation.PlaylistIndex(row);
            message == WM_LBUTTONDOWN && index >= 0 && self.CanQueueSelection())
        {
            // A drag should leave the current view and its selection alone.
            const auto id = self.navigation.playlists[index].id;
            const auto ticket = self.collectionTicket;
            ::ClientToScreen(hwnd, &pointer);
            const bool drag = ::DragDetect(hwnd, pointer) != FALSE;
            if (self.closing || self.collectionTicket != ticket || self.navigation.PlaylistIndex(row) != index ||
                self.navigation.playlists[index].id != id)
            {
                return 0;
            }
            if (drag) {
                self.draggedPlaylist = id;
                self.dragRow = row;
                self.dragVersion = self.trackList.generation;
                self.SetCapture();
            }
            else {
                self.navigation.sidebar.SetFocus();
                self.navigation.sidebar.SetCurSel(row);
                self.SelectSidebar();
            }
            return 0;
        }

        if (row < 0 || heading(row)) {
            ::MapWindowPoints(hwnd, self.m_hWnd, &pointer, 1);
            self.BeginPaneDrag(PaneIndex::Sources, pointer);
            return 0;
        }
    }

    if (message == WM_KEYDOWN &&
        (w == VK_UP || w == VK_DOWN || w == VK_HOME || w == VK_END || w == VK_PRIOR || w == VK_NEXT))
    {
        int row = self.navigation.sidebar.GetCurSel(), count = self.navigation.sidebar.GetCount();
        int step = (w == VK_UP || w == VK_PRIOR || w == VK_END) ? -1 : 1;
        RECT rect;
        ::GetClientRect(hwnd, &rect);
        int distance = (w == VK_PRIOR || w == VK_NEXT)
            ? std::max(1, (int) rect.bottom / std::max(1, self.navigation.sidebar.GetItemHeight(0)))
            : 1;
        int next = w == VK_HOME ? 0 : w == VK_END ? count - 1 : std::clamp(row + step * distance, 0, count - 1);

        while (next >= 0 && next < count && (heading(next) || next == Navigation::SearchRow)) {
            next += step;
        }

        if (next >= 0 && next < count && next != row) {
            self.navigation.sidebar.SetCurSel(next);
            self.SendMessage(WM_COMMAND, MAKEWPARAM(Sidebar, LBN_SELCHANGE), (LPARAM) hwnd);
        }

        return 0;
    }

    return DefSubclassProc(hwnd, message, w, l);
}

void MainWindow::BeginSearch() {
    navigation.searchVisible = true;
    PositionSearch();
    navigation.search.SetFocus();
    navigation.sidebar.SetCurSel(-1);
    RECT row {};
    if (navigation.sidebar.GetItemRect(Navigation::SearchRow, &row) != LB_ERR) {
        navigation.sidebar.InvalidateRect(&row, FALSE);
    }
}

void MainWindow::PositionSearch() {
    if (!navigation.search.IsWindow() || !navigation.sidebar.IsWindow()) {
        return;
    }

    RECT row {}, client {};
    navigation.sidebar.GetClientRect(&client);
    bool visible = navigation.searchVisible && navigation.sidebar.GetItemRect(Navigation::SearchRow, &row) != LB_ERR &&
        row.top >= 0 && row.bottom <= client.bottom;
    if (visible) {
        RECT edit = InlineEditBounds(row);
        const int inset = std::max(1, frameLayout.Pixels(navigation.sidebar, 1));
        edit.top += inset;
        edit.bottom = std::max(edit.top, edit.bottom - inset);
        RECT current {};
        navigation.search.GetWindowRect(&current);
        ::MapWindowPoints(nullptr, navigation.sidebar, reinterpret_cast<POINT*>(&current), 2);
        bool wasVisible = (navigation.search.GetStyle() & WS_VISIBLE) != 0;

        if (!EqualRect(&current, &edit) || !wasVisible) {
            navigation.search.SetWindowPos(nullptr, edit.left, edit.top, edit.right - edit.left, edit.bottom - edit.top,
                SWP_NOZORDER | SWP_NOACTIVATE | (wasVisible ? 0 : SWP_SHOWWINDOW));
            wtl::AlignInlineEdit(navigation.search, edit);
        }
    }
    else if (navigation.search.GetStyle() & WS_VISIBLE) {
        navigation.search.ShowWindow(SW_HIDE);
    }
}

RECT MainWindow::InlineEditBounds(RECT row) const {
    const int iconSize = frameLayout.Pixels(navigation.sidebar, 16);
    row.left += wtl::SidebarMetrics(iconSize).textLeft;
    row.right = std::max(row.left, row.right - frameLayout.Pixels(navigation.sidebar, 4));

    return row;
}

LRESULT CALLBACK MainWindow::SearchInput(HWND hwnd, UINT message, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR data) {
    auto& self = *reinterpret_cast<MainWindow*>(data);

    if (wtl::HandleInlineWordDelete(hwnd, message, w)) {
        return 0;
    }

    // TranslateMessage queues this even when the keydown commits the search.
    if (message == WM_CHAR && (w == VK_RETURN || w == VK_ESCAPE)) {
        return 0;
    }

    if (message == WM_KEYDOWN && (w == VK_ESCAPE || w == VK_RETURN)) {
        if (w == VK_ESCAPE) {
            self.navigation.search.SetWindowText(L"");
        }

        self.ApplySearch();
        self.navigation.sidebar.SetFocus();
        return 0;
    }

    if (message == WM_KILLFOCUS) {
        self.navigation.searchVisible = false;
        ::ShowWindow(hwnd, SW_HIDE);
        self.RebuildSidebar();
        self.navigation.sidebar.Invalidate(FALSE);
    }

    return DefSubclassProc(hwnd, message, w, l);
}

void MainWindow::LayoutBrowse() {
    trackList.ShowLibraryColumn(navigation.showQueue);
    Relayout();
}

void MainWindow::RebuildSidebar() {
    if (library) {
        navigation.Rebuild();
    }
    PositionSearch();
}

LRESULT MainWindow::OnSidebar(WORD, WORD, HWND, BOOL&) {
    return this->SelectSidebar();
}

LRESULT MainWindow::SelectSidebar(bool resetSearch, int64_t revealTrack) {
    int row = navigation.sidebar.GetCurSel();

    if (row == Navigation::SearchRow) {
        BeginSearch();
        return 0;
    }

    if (!library || row < 0 || size_t(row) >= navigation.sidebarRows.size() || navigation.IsSidebarHeading(row)) {
        navigation.sidebar.SetCurSel(navigation.ActiveRow());
        return 0;
    }

    try {
        // Capture the outgoing view before the queue changes the columns
        // and the category panels move out of the way.
        std::optional<wtl::Frame::ScopedUpdate> update;
        if (navigation.showQueue != (row == Navigation::NowPlayingRow)) {
            update.emplace(frame);
        }

        // Keep the unfiltered result only for a round trip through Now Playing.
        // Keep loaded pages, but don't let a pending read repaint the queue.
        if (row == Navigation::NowPlayingRow && ShowingAllTracks()) {
            if (trackList.window->Pending()) {
                trackList.window->Clear();
            }
            previousAllTracks = std::move(trackList.window);
        }
        else if (row != 1 || !navigation.showQueue || !resetSearch) {
            previousAllTracks.reset();
        }

        // A delayed search must not switch back from a newly selected playlist.
        KillTimer(SearchTimer);
        searchRefreshPending = false;

        // A playlist load is asynchronous. Retire its predecessor before changing the edit target.
        ClearDisplayedResult();
        visibleQueue.reset();
        trackList.manualColumn = -1;

        if (row == Navigation::NowPlayingRow) {
            navigation.selectedPlaylist = 0;
            navigation.showQueue = true;
            selectCurrentQueueRow = true;
            RefreshQueue();
        }
        else if (navigation.PlaylistIndex(row) >= 0) {
            navigation.showQueue = false;
            navigation.selectedPlaylist = navigation.playlists.at(navigation.PlaylistIndex(row)).id;
            OpenSelectedPlaylist();
        }
        else {
            auto source = row == 1
                ? std::optional<int32_t> {}
                : std::optional<int32_t> { navigation.sourceEntries.at(navigation.sidebarRows[row].source).first };
            if (source) {
                library->SelectSources({ *source });
            }
            else {
                library->ClearScope();
            }

            const bool sourceChanged = navigation.SelectedSource() != source;
            navigation.SelectSource(source);
            navigation.selectedPlaylist = 0;
            navigation.showQueue = false;
            categories.constraints.clear();
            categories.ClearFilters();
            categorySelectionChanges = {};
            const bool searchCleared = row == 1 && resetSearch && this->ResetTrackSearch();
            ++categories.categoryGeneration;
            ++playlistTicket;

            if (sourceChanged) {
                // Reuse the last list for this source while its refreshed list is loading.
                navigation.playlists.erase(std::remove_if(navigation.playlists.begin(), navigation.playlists.end(),
                                               [](const auto& playlist) {
                                                   return playlist.sourceId.has_value();
                                               }),
                    navigation.playlists.end());
                if (source) {
                    auto cached = sourcePlaylistCache.find(*source);

                    if (cached != sourcePlaylistCache.end()) {
                        navigation.playlists.insert(
                            navigation.playlists.end(), cached->second.begin(), cached->second.end());
                    }
                }
            }

            if (sourceChanged || searchCleared) {
                RebuildSidebar();
            }

            // Always run a fresh search. In the meantime, the first frame
            // can already show the library rows under the restored headers.
            if (previousAllTracks) {
                trackList.window = std::move(previousAllTracks);
                trackList.ShowWindowRows();
                trackList.UpdateSortHeader(trackList.sortColumn, trackList.reverseOrder);
                status.SetWindowText(summary.Caption(trackList.window->Result().Size()).c_str());
            }
            pendingSourceRefresh = true;
            Refresh(revealTrack);

            if (revealTrack) {
                FinishSourceRefresh(revealTrack);
            }
        }

        LayoutBrowse();
    }
    catch (const api::Error& error) {
        navigation.sidebar.SetCurSel(navigation.ActiveRow());
        Report(error.Result());
    }

    return 0;
}
