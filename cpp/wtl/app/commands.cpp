#include "main-window.h"
#include "app/dialogs/dialogs.h"
#include "shared/theme/menu.h"

LRESULT MainWindow::OnLog(WORD, WORD, HWND, BOOL&) {
    session.activityLog.Open(m_hWnd, Localize(L"activity_log").c_str());
    return 0;
}

LRESULT MainWindow::OnView(WORD, WORD id, HWND, BOOL&) {
    if (!library) {
        return 0;
    }

    if (id == IDM_TOGGLE_SEARCH) {
        navigation.sidebar.SetTopIndex(0);
        navigation.searchVisible = true;
        PositionSearch();
        navigation.search.SetFocus();
        navigation.sidebar.SetCurSel(-1);
        navigation.search.SetSelAll();
        return 0;
    }

    showGenres = !showGenres;
    LayoutBrowse();
    RECT rc;
    GetClientRect(&rc);
    SendMessage(WM_SIZE, 0, MAKELPARAM(rc.right, rc.bottom));
    return 0;
}

LRESULT MainWindow::OnTools(WORD, WORD id, HWND, BOOL&) {
    if (id == IDC_EQUALIZER) {
        if (!frameLayout.flexible) {
            frameLayout.tree.Reset(frameLayout.sourcesRight, frameLayout.categoryOrder);
            frameLayout.flexible = true;
        }

        if (dock.floating[PaneIndex::Equalizer]) {
            DockFloating(PaneIndex::Equalizer);
        }

        if (frameLayout.tree.Contains(DockItem::Equalizer)) {
            frameLayout.tree.Remove(DockItem::Equalizer);

            if (equalizer) {
                ::DestroyWindow(equalizer);
            }

            equalizer = nullptr;
        }
        else {
            equalizer = CreateDockedEqualizer(*session.musikcore, m_hWnd);

            if (equalizer) {
                frameLayout.tree.Move(DockItem::Equalizer, DockItem::Tracks, DockEdge::Bottom);
            }
        }

        CommitDocking();
        return 0;
    }

    HMENU menu = CreatePopupMenu();
    auto button = id == IDC_SETTINGS ? settingsButton.m_hWnd : visualsButton.m_hWnd;

    try {
        if (id == IDC_SETTINGS) {
            AppendMenuW(menu, MF_STRING, IDM_AUDIO_SETTINGS, Localize(L"audio_settings_action").c_str());
            AppendMenuW(menu, MF_STRING, IDM_SERVER_SETTINGS, Localize(L"server_settings_action").c_str());
            AppendMenuW(menu, MF_STRING, IDM_ADVANCED_SETTINGS, Localize(L"advanced_settings_action").c_str());
            AppendMenuW(menu, MF_STRING, IDM_PLUGINS, Localize(L"plugins_action").c_str());
            AppendMenuW(menu, MF_STRING, IDM_REMOTE_LIBRARY, (Localize(L"connections") + L"...\tCtrl+Shift+K").c_str());
            AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
            UINT flags = MF_STRING | (navigation.BrowsingRemote() ? MF_GRAYED : MF_ENABLED);
            AppendMenuW(menu, flags, Folders, Localize(L"music_folders_action").c_str());
            AppendMenuW(menu, flags, Scan, Localize(L"scan_library").c_str());
            AppendMenuW(menu, flags, CancelScan, Localize(L"stop_scan").c_str());
            AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
            HMENU layout = CreatePopupMenu();
            AppendMenuW(
                layout, MF_STRING | (showGenres ? MF_CHECKED : 0), IDM_TOGGLE_GENRES, Localize(L"genre_pane").c_str());
            const wchar_t* paneNames[] { L"show_genres", L"show_artists", L"show_albums" };

            for (int i = 0; i < 3; ++i) {
                if (frameLayout.flexible && !frameLayout.tree.Contains(PaneItem(i)) && !dock.floating[i]) {
                    AppendMenuW(layout, MF_STRING, IDM_VIEW_GENRES + i, Localize(paneNames[i]).c_str());
                }
            }

            AppendMenuW(layout, MF_STRING | (frameLayout.sourcesRight ? MF_CHECKED : 0), IDM_DOCK_SOURCES,
                Localize(L"dock_sources_on_right").c_str());
            AppendMenuW(layout, MF_STRING | (frameLayout.playbackTop ? MF_CHECKED : 0), IDM_DOCK_PLAYBACK,
                Localize(L"dock_playback_at_top").c_str());
            AppendMenuW(layout, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(layout, MF_STRING, IDM_RESET_LAYOUT, Localize(L"reset_layout").c_str());
            AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(layout), Localize(L"layout").c_str());
            HMENU appearance = CreatePopupMenu();
            const auto mode = wtl::Theme::GetMode();
            AppendMenuW(appearance, MF_STRING | (mode == wtl::Theme::Mode::System ? MF_CHECKED : 0), IDM_THEME_SYSTEM,
                Localize(L"use_windows_setting").c_str());
            AppendMenuW(appearance, MF_STRING | (mode == wtl::Theme::Mode::Light ? MF_CHECKED : 0), IDM_THEME_LIGHT,
                Localize(L"light").c_str());
            AppendMenuW(appearance, MF_STRING | (mode == wtl::Theme::Mode::Dark ? MF_CHECKED : 0), IDM_THEME_DARK,
                Localize(L"dark").c_str());
            AppendMenuW(appearance, MF_STRING | (mode == wtl::Theme::Mode::GruvboxDarkMedium ? MF_CHECKED : 0),
                IDM_THEME_GRUVBOX, Localize(L"gruvbox_dark_medium").c_str());
            AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(appearance), Localize(L"appearance").c_str());
            HMENU languages = CreatePopupMenu();
            availableLocales = api::ReadLocales();
            std::sort(availableLocales.begin(), availableLocales.end());
            const auto selectedLocale = api::ReadSelectedLocale();

            for (size_t i = 0; i < availableLocales.size() && i <= IDM_LANGUAGE_LAST - IDM_LANGUAGE_FIRST; ++i) {
                auto localeName = wtl::Wide(availableLocales[i]);
                std::replace(localeName.begin(), localeName.end(), L'_', L'-');
                wchar_t nativeName[LOCALE_NAME_MAX_LENGTH * 4] {};

                if (!GetLocaleInfoEx(localeName.c_str(), LOCALE_SNATIVEDISPLAYNAME, nativeName, std::size(nativeName)))
                {
                    wcsncpy_s(nativeName, localeName.c_str(), _TRUNCATE);
                }

                AppendMenuW(languages, MF_STRING | (availableLocales[i] == selectedLocale ? MF_CHECKED : 0),
                    IDM_LANGUAGE_FIRST + i, nativeName);
            }

            AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(languages), Localize(L"language").c_str());
            AppendMenuW(menu, MF_STRING, IDM_ACTIVITY_LOG, Localize(L"activity_log").c_str());
        }
        else {
            const auto visualizers = api::ListVisualizers(*session.musikcore);

            if (visualizers.size() == 1) {
                Report(api::ShowVisualizer(*session.musikcore, 0));
                DestroyMenu(menu);
                return 0;
            }

            int index = 0;

            for (const auto& name : visualizers) {
                AppendMenuW(menu, MF_STRING, ++index, wtl::Wide(name).c_str());
            }
        }

        RECT rect {};
        ::GetWindowRect(button, &rect);
        const int command = id == IDC_SETTINGS
            ? wtl::Theme::TrackMenu(
                  menu, TPM_RETURNCMD | TPM_RIGHTALIGN | TPM_TOPALIGN, rect.right, rect.bottom, m_hWnd)
            : wtl::Theme::TrackMenu(menu, TPM_RETURNCMD | TPM_BOTTOMALIGN, rect.left, rect.top, m_hWnd);
        if (command && id == IDC_SETTINGS) {
            PostMessage(WM_COMMAND, command);
        }
        else if (command) {
            Report(api::ShowVisualizer(*session.musikcore, command - 1));
        }
    }
    catch (const api::Error& error) {
        Report(error.Result());
    }

    DestroyMenu(menu);
    return 0;
}

LRESULT MainWindow::OnLanguage(WORD, WORD id, HWND, BOOL&) {
    const size_t index = id - IDM_LANGUAGE_FIRST;

    if (index >= availableLocales.size()) {
        return 0;
    }

    auto result = api::SelectLocale(availableLocales[index]);

    if (result != MC_OK) {
        this->Report(result);
        return 0;
    }

    ::MessageBoxW(
        this->m_hWnd, Localize(L"restart_to_apply_language").c_str(), L"musikcube", MB_OK | MB_ICONINFORMATION);
    return 0;
}

LRESULT MainWindow::OnSettings(WORD, WORD id, HWND, BOOL&) {
    if (id == IDM_PLUGINS) {
        ConfigurePlugins(*session.musikcore, m_hWnd);
    }
    else if (id == IDM_SERVER_SETTINGS) {
        ServerSettings(*session.musikcore, m_hWnd);
    }
    else if (id == IDM_ADVANCED_SETTINGS) {
        AdvancedSettings(*session.musikcore, m_hWnd);
    }
    else {
        AudioSettings(*session.musikcore, m_hWnd);
    }

    return 0;
}

LRESULT MainWindow::OnScan(WORD, WORD, HWND, BOOL&) {
    Report(session.indexer->Schedule(MC_INDEXER_SCAN_LOCAL));
    return 0;
}

LRESULT MainWindow::OnCancelScan(WORD, WORD, HWND, BOOL&) {
    Report(session.indexer->Cancel());
    return 0;
}

LRESULT MainWindow::OnContextMenu(UINT, WPARAM control, LPARAM coordinates, BOOL&) {
    if (!library) {
        return 0;
    }

    POINT point { GET_X_LPARAM(coordinates), GET_Y_LPARAM(coordinates) };
    bool keyboard = point.x == -1 && point.y == -1;

    if ((HWND) control == navigation.sidebar) {
        int row = navigation.sidebar.GetCurSel();

        if (keyboard) {
            RECT r {};
            navigation.sidebar.GetItemRect(row, &r);
            point = { r.left + 12, r.bottom };
            navigation.sidebar.ClientToScreen(&point);
        }
        else {
            POINT local = point;
            navigation.sidebar.ScreenToClient(&local);
            auto hit = navigation.sidebar.SendMessage(LB_ITEMFROMPOINT, 0, MAKELPARAM(local.x, local.y));
            row = HIWORD(hit) ? -1 : LOWORD(hit);
            RECT r {};

            if (row >= 0 && (navigation.sidebar.GetItemRect(row, &r) == LB_ERR || !PtInRect(&r, local))) {
                row = -1;
            }
        }

        int index = navigation.PlaylistIndex(row);
        int64_t target =
            index >= 0 && (size_t) index < navigation.playlists.size() ? navigation.playlists[index].id : 0;
        if (!navigation.writable) {
            return 0;
        }

        HMENU popup = CreatePopupMenu();
        AddPlaylistMenu(popup);

        if (target) {
            AppendMenuW(popup, MF_SEPARATOR, 0, nullptr);
            if (navigation.playlists[index].kind == MC_PLAYLIST_SMART) {
                if (navigation.CanEditSmartPlaylists()) {
                    AppendMenuW(popup, MF_STRING, IDM_EDIT_SMART_PLAYLIST, Localize(L"edit_rules_action").c_str());
                }
                if (target == navigation.selectedPlaylist && trackList.window) {
                    AppendMenuW(popup, MF_STRING, IDM_COPY_PLAYLIST, Localize(L"copy_playlist_action").c_str());
                }
            }
            AppendMenuW(popup, MF_STRING, IDM_RENAME_PLAYLIST, Localize(L"rename_playlist_action").c_str());
            AppendMenuW(popup, MF_STRING, IDM_DELETE_PLAYLIST, Localize(L"delete_playlist_action").c_str());
        }

        auto ticket = collectionTicket;
        int command = wtl::Theme::TrackMenu(popup, TPM_RETURNCMD | TPM_RIGHTBUTTON, point.x, point.y, m_hWnd);
        DestroyMenu(popup);

        if (command && ticket == collectionTicket) {
            PlaylistCommand(command, target);
        }

        return 0;
    }

    if ((HWND) control != trackList.control.m_hWnd || !trackList.window || !session.playback) {
        return 0;
    }

    int row = trackList.control.GetNextItem(-1, LVNI_SELECTED);

    if (!keyboard) {
        LVHITTESTINFO hit {};
        hit.pt = point;
        trackList.control.ScreenToClient(&hit.pt);
        row = trackList.control.HitTest(&hit);
    }

    if (row < 0 || (size_t) row >= trackList.window->Result().Size()) {
        return 0;
    }

    if (keyboard) {
        RECT r {};
        trackList.control.GetItemRect(row, &r, LVIR_BOUNDS);
        point = { r.left + 12, r.bottom };
        trackList.control.ClientToScreen(&point);
    }

    auto revision = trackList.generation;
    HMENU menu = CreatePopupMenu();

    enum TrackAction { PlayTrack = 1, PlayNext, Enqueue, RemoveTrack, MoveUp, MoveDown, FirstPlaylist = 1000 };

    AppendMenuW(menu, MF_STRING, PlayTrack, Localize(L"play").c_str());
    {
        AppendMenuW(menu, MF_STRING, PlayNext, Localize(L"play_next").c_str());
        AppendMenuW(menu, MF_STRING, Enqueue, Localize(L"add_to_queue").c_str());
    }

    if (navigation.showQueue || navigation.CanEditPlaylistRows()) {
        AppendMenuW(
            menu, MF_STRING, RemoveTrack, navigation.showQueue ? L"Remove from queue" : L"Remove from playlist");

        if (row > 0) {
            AppendMenuW(menu, MF_STRING, MoveUp, Localize(L"move_up").c_str());
        }

        if ((size_t) (row + 1) < trackList.window->Result().Size()) {
            AppendMenuW(menu, MF_STRING, MoveDown, Localize(L"move_down").c_str());
        }
    }

    auto targets = navigation.playlists;
    PlaylistSelection selection;

    targets.erase(std::remove_if(targets.begin(), targets.end(),
                      [](const auto& entry) {
                          return entry.kind != MC_PLAYLIST_MANUAL;
                      }),
        targets.end());

    if (navigation.writable && !navigation.showQueue && !targets.empty()) {
        selection = CollectSelection(row);
        auto submenu = CreatePopupMenu();

        for (size_t i = 0; i < targets.size(); ++i) {
            AppendMenuW(submenu, MF_STRING | (selection.Accepts(targets[i]) ? MF_ENABLED : MF_GRAYED),
                FirstPlaylist + i, wtl::Wide(targets[i].name).c_str());
        }

        AppendMenuW(menu, MF_POPUP, (UINT_PTR) submenu, Localize(L"add_to_playlist").c_str());
    }

    auto action = wtl::Theme::TrackMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, point.x, point.y, m_hWnd);
    DestroyMenu(menu);

    if (revision != trackList.generation || !trackList.window) {
        return 0;
    }

    try {
        if (action >= FirstPlaylist && (size_t) (action - FirstPlaylist) < targets.size()) {
            AppendSelection(selection, targets[action - FirstPlaylist]);
        }

        if (action == PlayTrack) {
            if (navigation.showQueue && visibleQueue) {
                Report(session.playback->PlayQueueEntry(*visibleQueue, trackList.SourceRow(row)));
            }
            else {
                PlayLibraryTracks(trackList.window->Result(), trackList.SourceRow(row));
            }
        }

        if (action == PlayNext || action == Enqueue) {
            auto track = trackList.window->Result().Ref(trackList.SourceRow(row));
            Report(session.playback->UseTrack(
                track, action == PlayNext ? MC_PLAYBACK_TRACK_PLAY_NEXT : MC_PLAYBACK_TRACK_APPEND));
        }

        if (action == RemoveTrack) {
            if (navigation.showQueue) {
                if (visibleQueue && !writePending) {
                    Report(session.playback->Remove(*visibleQueue, trackList.SourceRow(row)));
                }
            }
            else {
                RemovePlaylistRows(row);
            }
        }

        if (action == MoveUp) {
            MoveRow(row, row - 1);
        }

        if (action == MoveDown) {
            MoveRow(row, row + 1);
        }
    }
    catch (const api::Error& error) {
        Report(error.Result());
    }

    return 0;
}

LRESULT MainWindow::OnFolders(WORD, WORD, HWND, BOOL&) {
    ManageFolders(m_hWnd, *session.indexer);
    return 0;
}
