#include "app/main-window.h"

void MainWindow::EnableLibraryControls(bool enabled) {
    // Use the pane definitions so detached windows follow the same state
    // as docked panes. The tabs and connection manager stay usable.
    for (int pane = 0; pane < PaneIndex::Count; ++pane) {
        // The transport belongs to the playback session, which can keep
        // playing a different library while the selected tab is offline.
        if (pane == PaneIndex::Playback) {
            continue;
        }

        if (dock.floating[pane]) {
            ::ShowWindow(dock.floating[pane]->window, enabled ? SW_SHOWNOACTIVATE : SW_HIDE);
        }

        for (HWND window : PaneChildren(pane)) {
            if (window) {
                ::EnableWindow(window, enabled);
            }
        }
    }

    for (HWND window : { navigation.sidebar.m_hWnd, navigation.search.m_hWnd, trackList.control.m_hWnd, eqButton.m_hWnd,
             scan.m_hWnd, cancelScan.m_hWnd })
    {
        ::EnableWindow(window, enabled);
    }
}

void MainWindow::SaveLibraryView() {
    // Connections already points at the incoming tab. Navigation still
    // identifies the outgoing one. Skip offline tabs so a failed retry
    // cannot overwrite the last connected view with empty lists.
    if (library) {
        auto& view = savedViews[navigation.BrowsedLibrary()];
        view.categories = categories.TakeView();
        view.tracks = trackList.SaveView();
        view.playlist = navigation.selectedPlaylist;
        view.queue = navigation.showQueue;
        view.search = navigation.SearchText();
    }
}

void MainWindow::RestoreLibraryView() {
    auto saved = savedViews.extract(navigation.BrowsedLibrary());
    if (saved) {
        auto& view = saved.mapped();
        categories.RestoreView(std::move(view.categories));
        trackList.RestoreView(view.tracks);

        // LoadCollection issues the queries immediately. Cancel any
        // debounced search from changing the edit control programmatically.
        navigation.search.SetWindowText(view.search.c_str());
        KillTimer(SearchTimer);
        searchRefreshPending = false;
        navigation.selectedPlaylist = view.playlist;
        navigation.showQueue = view.queue;
    }
    else {
        trackList.RestoreView({});
    }
}

void MainWindow::LoadCollection() {
    SaveLibraryView();

    // Invalidate every outstanding read before releasing the previous view.
    // A queued page, search or playlist reply must not refill an offline tab.
    const auto ticket = ++collectionTicket;
    ++playlistTicket;
    KillTimer(CategoryRetryTimer);
    ResetTrackSearch();
    categories.Reset();
    categorySelectionChanges = {};
    ClearDisplayedResult();
    visibleQueue.reset();
    selectCurrentQueueRow = false;
    library.reset();

    if (navigation.playlistEditor) {
        FinishPlaylistEdit(false);
    }

    navigation.selectedPlaylist = 0;
    navigation.showQueue = false;
    navigation.sourceEntries.clear();
    navigation.playlists.clear();
    navigation.writable = navigation.smartPlaylists = false;
    sourcePlaylistCache.clear();
    navigation.Browse(connections->Active());
    SyncLibraryTabs();

    if (!connections->Ready()) {
        navigation.searchVisible = false;
        navigation.sidebar.ResetContent();
        navigation.sidebarRows.clear();
        PositionSearch();
        EnableLibraryControls(false);
        LayoutBrowse();
        return;
    }

    library = session.musikcore->GetLibrary();
    if (!library) {
        throw std::runtime_error("Library unavailable");
    }

    const auto capabilities = library->GetStatus().capabilities;
    navigation.writable = (capabilities & MC_LIBRARY_CAPABILITY_WRITE) != 0;
    navigation.smartPlaylists = (capabilities & MC_LIBRARY_CAPABILITY_SMART_PLAYLISTS) != 0;
    EnableLibraryControls(true);
    if (const auto desired = navigation.SelectedSource()) {
        library->SelectSources({ *desired });
    }
    else {
        library->ClearScope();
    }

    RestoreLibraryView();
    RebuildSidebar();
    LayoutBrowse();
    UpdatePlayback();
    ReadCover();
    library->ListSources(
        *session.musikcore, [this, ticket](mc_result result, std::vector<api::SourceEntry> entries, std::string_view) {
            if (closing || ticket != collectionTicket) {
                return;
            }

            if (result != MC_OK) {
                Report(result);
                return;
            }

            for (const auto& entry : entries) {
                navigation.sourceEntries.emplace_back(entry.id, wtl::Wide(entry.label));
            }

            RebuildSidebar();
            LayoutBrowse();
        });
    RefreshPlaylists();
    RefreshCategories();

    if (navigation.showQueue) {
        RefreshQueue();
    }
    else if (navigation.selectedPlaylist) {
        OpenSelectedPlaylist();
    }
    else {
        Refresh();
    }
}
