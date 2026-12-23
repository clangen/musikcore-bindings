#include "main-window.h"
#include "app/dialogs/dialogs.h"
#include "entry-points.h"
#include "shared/drawing/panel.h"
#include "shared/theme/caption-theme.h"
#include "shared/layout/window-placement.h"
#include <dwmapi.h>

void MainWindow::ApplyCaptionTheme() {
    wtl::ApplyCaptionTheme(m_hWnd);
}

LRESULT MainWindow::OnCreate(UINT, WPARAM, LPARAM, BOOL&) {
    ApplyCaptionTheme();
    frameLayout.LoadDocking();

    if (!sourcePane.Create(m_hWnd)) {
        return -1;
    }

    navigation.sidebar.Create(sourcePane.Window(), CWindow::rcDefault, nullptr,
        WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_TABSTOP | WS_CLIPCHILDREN | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT |
            LBS_OWNERDRAWFIXED | LBS_HASSTRINGS,
        0, Sidebar);
    SetWindowSubclass(navigation.sidebar, SidebarInput, 1, (DWORD_PTR) this);

    CreateToolbar();
    CreateLibraryControls();
    CreatePlayerControls();
    CreateDockOverlays();

    for (HWND child = ::GetWindow(m_hWnd, GW_CHILD); child; child = ::GetWindow(child, GW_HWNDNEXT)) {
        CWindow(child).ModifyStyle(0, WS_CLIPSIBLINGS);
    }

    transport.toolIcons.Attach(m_hWnd,
        { settingsButton, eqButton, visualsButton, transport.shuffle, transport.repeat, transport.mute,
            transport.previous, transport.playPause, transport.stop, transport.next, connectionsButton });
    SetFonts();
    ApplyTheme();

    try {
        session.Open(m_hWnd, Wake);
        connections = std::make_unique<Connections>(
            *session.musikcore, *session.playback,
            [this] {
                SyncLibraryTabs();
            },
            [this] {
                LoadCollection();
            },
            [this](ServerId id, const std::wstring& error) {
                ConnectionError(id, error);
            });

        ListenForUpdates();

        LoadCollection();

        if (frameLayout.flexible && frameLayout.tree.Contains(DockItem::Equalizer)) {
            equalizer = CreateDockedEqualizer(*session.musikcore, m_hWnd);

            acrylic.Opaque(equalizer);
            if (!equalizer) {
                frameLayout.tree.Remove(DockItem::Equalizer);
            }
        }
    }
    catch (const std::exception& error) {
        MessageBoxA(m_hWnd, error.what(), "musikcore startup failed", MB_OK | MB_ICONERROR);

        return -1;
    }

    return 0;
}

void MainWindow::ListenForUpdates() {
    session.playbackListener = session.playback->RegisterListener([this](const mc_playback_event& notification) {
        this->UpdatePlayback();

        if (notification.type == MC_PLAYBACK_CHANGED_TRACK || notification.type == MC_PLAYBACK_CHANGED_TARGET) {
            this->ReadCover();
        }
    });

    session.queueListener = session.playback->RegisterQueueListener([this](const mc_play_queue_event&) {
        if (queueRemoval.Pending()) {
            try {
                Report(queueRemoval.Continue(*session.playback));
            }
            catch (const api::Error& error) {
                queueRemoval = {};
                Report(error.Result());
            }
        }
        if (navigation.showQueue) {
            this->RefreshQueue();
        }
    });

    session.indexerListener = session.indexer->RegisterListener([this](const mc_indexer_event& notification) {
        if (!library || notification.type > MC_INDEXER_CANCELLED) {
            return;
        }

        auto text = L"Indexing: " + std::to_wstring(notification.payload.updates) + L" tracks processed";
        this->status.SetWindowText(text.c_str());

        if (notification.type == MC_INDEXER_FINISHED || notification.type == MC_INDEXER_CANCELLED) {
            this->RefreshCategories();

            if (navigation.selectedPlaylist && !navigation.BrowsingRemote()) {
                this->OpenSelectedPlaylist();
            }
            else {
                this->Refresh();
            }
        }
    });

    session.playlistListener = session.musikcore->RegisterPlaylistListener([this](const mc_playlist_event& event) {
        if (this->closing || event.type > MC_PLAYLIST_DELETED) {
            return;
        }
        this->RefreshPlaylists();
        if (event.type == MC_PLAYLIST_CONTENTS_CHANGED && this->library && this->navigation.selectedPlaylist &&
            this->navigation.selectedPlaylist == event.payload.playlist_id)
        {
            this->OpenSelectedPlaylist();
        }
    });
}

LRESULT MainWindow::OnMinimum(UINT, WPARAM, LPARAM l, BOOL&) {
    auto* size = reinterpret_cast<MINMAXINFO*>(l);
    constexpr SIZE minimumFrame { 710, 405 };
    size->ptMinTrackSize = { Scale(minimumFrame.cx), Scale(minimumFrame.cy) };
    return 0;
}

LRESULT MainWindow::OnClose(UINT, WPARAM, LPARAM, BOOL&) {
    this->ShowWindow(SW_HIDE);
    this->DestroyWindow();
    return 0;
}

LRESULT MainWindow::OnDestroy(UINT, WPARAM, LPARAM, BOOL&) {
    // Callbacks can still run while panes are being torn down. Make them
    // ignore late results before releasing controls and closing the session.
    closing = true;

    for (int i = 0; i < PaneIndex::Count; ++i) {
        if (dock.floating[i]) {
            DockFloating(i);
        }
    }

    KillTimer(CategoryRetryTimer);
    KillTimer(ArtworkTimer);

    if (session.musikcore) {
        transport.StopTimers(*session.musikcore, m_hWnd);
    }

    cover.Clear();
    ++categories.categoryGeneration;
    ++trackList.generation;
    ResetSummary();
    trackList.window.reset();
    queueRemoval = {};
    visibleQueue.reset();
    library.reset();
    if (connections) {
        connections->Shutdown();
    }

    session.Close();

    connectionMessage.ClearFonts();
    PostQuitMessage(0);
    return 0;
}

LRESULT MainWindow::OnWake(UINT, WPARAM, LPARAM, BOOL&) {
    if (session.musikcore) {
        Report(session.musikcore->Dispatch());
    }

    return 0;
}

LRESULT MainWindow::OnTimer(UINT, WPARAM id, LPARAM, BOOL&) {
    switch (id) {
        case ArtworkTimer:
            UpdateArtworkAnimation();
            break;

        case CategoryRetryTimer:
            KillTimer(CategoryRetryTimer);
            categories.RetryPages();
            break;

        case DividerTimer:
            KillTimer(DividerTimer);
            dock.dividerTimerPending = false;
            ApplyDividerExtent();
            break;

        case PlaybackPanel::ClockTimer:
            UpdatePlaybackClock();
            break;

        case PlaybackPanel::SpectrumTimer:
            transport.TickSpectrum(*session.musikcore, m_hWnd, status);
            break;

        case SummaryTimer:
            KillTimer(SummaryTimer);
            ReadSummaryPage();
            break;

        case SearchTimer:
            KillTimer(SearchTimer);
            searchRefreshPending = false;
            RefreshCategories();
            Refresh();
            break;
    }

    return 0;
}

void MainWindow::Report(mc_result result) {
    if (result != MC_OK) {
        session.activityLog.Append(L"musikcore error " + std::to_wstring(result));
    }
}

int RunMainWindow(int show, bool indexer, std::wstring remoteHost) {
    MainWindow window;

    if (!window.Create(nullptr, CWindow::rcDefault, L"musikcube", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN)) {
        return 1;
    }

    constexpr SIZE initialClient { 1000, 650 };
    wtl::SizeInitialWindow(window, initialClient);
    wtl::CenterWindowInWorkArea(window);

    // Hold back the first composed dark frame until the native children have painted.
    BOOL cloak = TRUE;
    const bool cloaked = wtl::Theme::IsDark() && show != SW_HIDE &&
        SUCCEEDED(DwmSetWindowAttribute(window, DWMWA_CLOAK, &cloak, sizeof(cloak)));
    window.ShowWindow(show);

    if (cloaked) {
        constexpr UINT paint = RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN | RDW_UPDATENOW;
        window.RedrawWindow(nullptr, nullptr, paint);
        if (wtl::HasBackdrop(window)) {
            // The lists have separate surfaces. Let the compositor pick up
            // their themed borders, headers and contents before revealing them.
            for (HWND child = GetWindow(window, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
                if ((GetWindowLongPtrW(child, GWL_EXSTYLE) & WS_EX_LAYERED) && IsWindowVisible(child)) {
                    RedrawWindow(child, nullptr, nullptr, paint);
                }
            }
            GdiFlush();
            DwmFlush();
        }
        cloak = FALSE;
        DwmSetWindowAttribute(window, DWMWA_CLOAK, &cloak, sizeof(cloak));
    }

    if (indexer) {
        window.PostMessage(WM_COMMAND, MainWindow::Folders);
    }

    window.RestoreLibrarySelection(remoteHost);

    constexpr int zoomStep = 10;
    constexpr LPARAM keyWasDown = 1L << 30;
    MSG message {};

    while (GetMessage(&message, nullptr, 0, 0) > 0) {
        if (message.message == WM_KEYDOWN || message.message == WM_LBUTTONDOWN || message.message == WM_RBUTTONDOWN ||
            message.message == WM_MBUTTONDOWN || message.message == WM_MOUSEWHEEL)
        {
            window.CancelStartupReveal();
        }

        if (message.message == WM_KEYDOWN && message.wParam == VK_ESCAPE && window.CancelDrag()) {
            continue;
        }

        if (message.message == WM_KEYDOWN && GetKeyState(VK_CONTROL) < 0) {
            if (message.wParam == 'K') {
                if (!(message.lParam & keyWasDown)) {
                    if (GetKeyState(VK_SHIFT) < 0) {
                        window.SendMessage(WM_COMMAND, IDM_REMOTE_LIBRARY);
                    }
                    else {
                        window.RevealPlayingTrack();
                    }
                }

                continue;
            }

            if (message.wParam == 'W' && !(message.lParam & keyWasDown)) {
                window.SendMessage(WM_COMMAND, IDM_CLOSE_CONNECTION);
                continue;
            }

            if (message.wParam == 'A' && window.SelectAll(message.hwnd)) {
                continue;
            }

            if (message.wParam == VK_ADD || message.wParam == VK_OEM_PLUS) {
                window.Zoom(zoomStep);
                continue;
            }

            if (message.wParam == VK_SUBTRACT || message.wParam == VK_OEM_MINUS) {
                window.Zoom(-zoomStep);
                continue;
            }

            if (message.wParam == '0' || message.wParam == VK_NUMPAD0) {
                window.Zoom(0);
                continue;
            }
        }

        if (message.message == WM_KEYDOWN && message.wParam == 'F' && (GetKeyState(VK_CONTROL) < 0)) {
            window.SendMessage(WM_COMMAND, IDM_TOGGLE_SEARCH);
            continue;
        }

        TranslateMessage(&message);
        DispatchMessage(&message);
    }

    return (int) message.wParam;
}
