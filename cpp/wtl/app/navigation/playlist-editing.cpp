#include "app/main-window.h"
#include "shared/controls/inline-editor.h"
#include "app/dialogs/dialogs.h"
#include "app/dialogs/smart-playlist.h"

void MainWindow::AddPlaylistMenu(HMENU menu) const {
    AppendMenuW(menu, MF_STRING, IDM_CREATE_PLAYLIST, Localize(L"new_playlist_action").c_str());
    if (navigation.CanEditSmartPlaylists()) {
        AppendMenuW(menu, MF_STRING, IDM_CREATE_SMART_PLAYLIST, Localize(L"new_smart_playlist_action").c_str());
    }
}

void MainWindow::OpenSavedPlaylist(int64_t id, std::optional<int32_t> source) {
    if (source && navigation.SelectedSource() && navigation.SelectedSource() != source) {
        library->SelectSources({ *source });
        navigation.SelectSource(source);
        categories.constraints.clear();
        categories.ClearFilters();
        ++categories.categoryGeneration;
    }

    ClearDisplayedResult();
    visibleQueue.reset();
    navigation.showQueue = false;
    navigation.selectedPlaylist = id;
    trackList.manualColumn = -1;
    RefreshPlaylists();
    OpenSelectedPlaylist();
    LayoutBrowse();
}

void MainWindow::EditSmartPlaylist(int64_t id, std::optional<int32_t> source) {
    if (!library || !navigation.CanEditSmartPlaylists()) {
        return;
    }

    const auto current = [this, ticket = collectionTicket] {
        return !closing && ticket == collectionTicket;
    };

    try {
        auto result = SmartPlaylistDialog(m_hWnd, *session.musikcore, navigation.sourceEntries, id, source, current);
        if (result.id && current()) {
            OpenSavedPlaylist(result.id, result.sourceId);
        }
    }
    catch (const api::Error& error) {
        Report(error.Result());
    }
}

void MainWindow::CopyPlaylist(int64_t id) {
    auto entry = navigation.FindPlaylist(id);
    if (!entry || navigation.selectedPlaylist != id || !trackList.window) {
        return;
    }

    const auto ticket = collectionTicket;
    const auto generation = trackList.generation;
    auto name = PlaylistName(m_hWnd, wtl::Wide(entry->name) + L" " + Localize(L"playlist_copy"));
    if (!name || closing || ticket != collectionTicket || generation != trackList.generation || !trackList.window) {
        return;
    }

    // Freeze the open result, including the exact membership from when it was evaluated.
    library->SavePlaylist(*session.musikcore, 0, wtl::Utf8(*name), trackList.window->Result(),
        [this, ticket](mc_result result, int64_t saved, std::string_view) {
            if (!closing && ticket == collectionTicket) {
                if (result == MC_OK) {
                    OpenSavedPlaylist(saved, {});
                }
                else {
                    Report(result);
                }
            }
        });
}

void MainWindow::PlaylistWritten(mc_result result) {
    if (closing) {
        return;
    }

    if (result != MC_OK) {
        Report(result);
        return;
    }

    RefreshPlaylists();

    if (navigation.selectedPlaylist) {
        OpenSelectedPlaylist();
    }
}

LRESULT MainWindow::OnPlaylistCommand(WORD, WORD command, HWND, BOOL&) {
    return PlaylistCommand(command, navigation.selectedPlaylist);
}

LRESULT MainWindow::PlaylistCommand(WORD command, int64_t target) {
    if (!library || !navigation.writable) {
        return 0;
    }

    try {
        const auto ticket = collectionTicket;
        auto complete = [this, ticket](mc_result r, int64_t, std::string_view) {
            if (ticket == collectionTicket) {
                PlaylistWritten(r);
            }
        };

        if (command == IDM_CREATE_PLAYLIST) {
            BeginPlaylistEdit(-1, 0, navigation.SelectedSource());
        }
        else if (command == IDM_CREATE_SMART_PLAYLIST) {
            EditSmartPlaylist(0, navigation.SelectedSource());
        }
        else if (target) {
            if (command == IDM_RENAME_PLAYLIST) {
                auto entry = std::find_if(navigation.playlists.begin(), navigation.playlists.end(), [target](auto& p) {
                    return p.id == target;
                });

                if (entry == navigation.playlists.end()) {
                    return 0;
                }

                for (size_t i = 0; i < navigation.sidebarRows.size(); ++i) {
                    if (navigation.PlaylistIndex(static_cast<int>(i)) >= 0 &&
                        navigation.playlists[navigation.PlaylistIndex(static_cast<int>(i))].id == target)
                    {
                        BeginPlaylistEdit(static_cast<int>(i), target, {});
                        break;
                    }
                }
            }
            else if (command == IDM_EDIT_SMART_PLAYLIST) {
                EditSmartPlaylist(target, {});
            }
            else if (command == IDM_COPY_PLAYLIST) {
                CopyPlaylist(target);
            }
            else if (command == IDM_DELETE_PLAYLIST &&
                MessageBox(Localize(L"delete_this_playlist").c_str(), L"musikcube", MB_YESNO | MB_DEFBUTTON2) ==
                    IDYES &&
                ticket == collectionTicket && library)
            {
                library->DeletePlaylist(*session.musikcore, target, complete);
            }
        }
    }
    catch (const api::Error& error) {
        Report(error.Result());
    }

    return 0;
}

void MainWindow::PositionPlaylistEditor() {
    if (!navigation.playlistEditor || navigation.playlistEditRow < 0) {
        return;
    }

    RECT bounds {};

    if (navigation.sidebar.GetItemRect(navigation.playlistEditRow, &bounds) == LB_ERR) {
        return;
    }

    bounds = InlineEditBounds(bounds);
    InflateRect(&bounds, 0, -frameLayout.Pixels(navigation.sidebar, 2));

    if (navigation.playlistEditRow < navigation.globalPlaylistRow) {
        HDC dc = ::GetDC(navigation.sidebar);
        auto previous =
            SelectObject(dc, FontFor(navigation.sidebar, navigation.playlistEditRow == navigation.sidebar.GetCurSel()));
        SIZE indentation {};
        GetTextExtentPoint32W(dc, L"  ", 2, &indentation);
        SelectObject(dc, previous);
        ::ReleaseDC(navigation.sidebar, dc);
        bounds.left = std::min(bounds.right, bounds.left + indentation.cx);
    }

    RECT current {};
    ::GetWindowRect(navigation.playlistEditor, &current);
    ::MapWindowPoints(nullptr, navigation.sidebar, reinterpret_cast<POINT*>(&current), 2);
    POINT textPosition {};

    if (::SendMessageW(navigation.playlistEditor, EM_POSFROMCHAR, reinterpret_cast<WPARAM>(&textPosition), 0) != -1) {
        bounds.left -= textPosition.x;
    }

    if (!EqualRect(&bounds, &current)) {
        ::SetWindowPos(navigation.playlistEditor, nullptr, bounds.left, bounds.top, bounds.right - bounds.left,
            bounds.bottom - bounds.top, SWP_NOZORDER | SWP_NOACTIVATE);
        wtl::AlignInlineEdit(navigation.playlistEditor, bounds);
    }
}

LRESULT CALLBACK MainWindow::PlaylistEditInput(HWND hwnd, UINT message, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR data) {
    auto& self = *reinterpret_cast<MainWindow*>(data);

    if (wtl::HandleInlineWordDelete(hwnd, message, w)) {
        return 0;
    }

    if (message == WM_KEYDOWN && (w == VK_RETURN || w == VK_ESCAPE)) {
        self.FinishPlaylistEdit(w == VK_RETURN);
        return 0;
    }

    if (message == WM_KILLFOCUS) {
        self.FinishPlaylistEdit(false);
        return 0;
    }

    return DefSubclassProc(hwnd, message, w, l);
}

void MainWindow::BeginPlaylistEdit(int row, int64_t target, std::optional<int32_t> source) {
    if (!library) {
        return;
    }

    if (navigation.playlistEditor) {
        FinishPlaylistEdit(false);
    }

    if (!target) {
        row = navigation.globalPlaylistRow;

        if (source) {
            for (size_t i = 0; i < navigation.sidebarRows.size(); ++i) {
                int index = navigation.sidebarRows[i].source;

                if (index >= 0 && navigation.sourceEntries[index].first == *source) {
                    row = static_cast<int>(i);
                    break;
                }
            }
        }

        if (row < 0) {
            return;
        }

        ++row;
        navigation.sidebar.InsertString(row, L"");
        navigation.sidebarRows.insert(navigation.sidebarRows.begin() + row, SidebarRow {});

        if (row <= navigation.globalPlaylistRow) {
            ++navigation.globalPlaylistRow;
        }
    }

    RECT bounds {};

    if (navigation.sidebar.GetItemRect(row, &bounds) == LB_ERR) {
        return;
    }

    RECT client {};
    navigation.sidebar.GetClientRect(&client);

    if (bounds.top < 0 || bounds.bottom > client.bottom) {
        navigation.sidebar.SetTopIndex(row);
    }

    PositionSearch();
    navigation.sidebar.GetItemRect(row, &bounds);
    bounds = InlineEditBounds(bounds);
    InflateRect(&bounds, 0, -frameLayout.Pixels(navigation.sidebar, 2));

    if (row < navigation.globalPlaylistRow) {
        HDC dc = ::GetDC(navigation.sidebar);
        auto previous = SelectObject(dc, FontFor(navigation.sidebar, row == navigation.sidebar.GetCurSel()));
        SIZE indentation {};
        GetTextExtentPoint32W(dc, L"  ", 2, &indentation);
        SelectObject(dc, previous);
        ::ReleaseDC(navigation.sidebar, dc);
        bounds.left = std::min(bounds.right, bounds.left + indentation.cx);
    }

    std::wstring text = target ? L"" : L"New Playlist";

    if (target) {
        auto entry = std::find_if(navigation.playlists.begin(), navigation.playlists.end(), [target](const auto& item) {
            return item.id == target;
        });

        if (entry == navigation.playlists.end()) {
            return;
        }

        text = wtl::Wide(entry->name);
    }

    navigation.playlistEditRow = row;
    navigation.playlistEditTarget = target;
    navigation.playlistEditSource = source;
    navigation.playlistEditor = CreateWindowExW(0, L"EDIT", text.c_str(), WS_CHILD | ES_MULTILINE | ES_AUTOHSCROLL,
        bounds.left, bounds.top, std::max(0L, bounds.right - bounds.left), std::max(0L, bounds.bottom - bounds.top),
        navigation.sidebar, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!navigation.playlistEditor) {
        FinishPlaylistEdit(false);
        return;
    }

    RECT rowBounds {};

    if (navigation.sidebar.GetItemRect(row, &rowBounds) != LB_ERR) {
        ::InvalidateRect(navigation.sidebar, &rowBounds, FALSE);
    }

    wtl::Theme::ApplyNativeControl(navigation.playlistEditor);
    HFONT editFont = FontFor(navigation.sidebar, row == navigation.sidebar.GetCurSel());
    ::SendMessageW(navigation.playlistEditor, WM_SETFONT, (WPARAM) editFont, TRUE);
    wtl::AlignInlineEdit(navigation.playlistEditor, bounds);
    PositionPlaylistEditor();
    SetWindowSubclass(navigation.playlistEditor, PlaylistEditInput, 1, reinterpret_cast<DWORD_PTR>(this));
    wtl::Frame::Opaque(navigation.playlistEditor);
    ::ShowWindow(navigation.playlistEditor, SW_SHOWNA);
    ::SetFocus(navigation.playlistEditor);
    ::SendMessageW(navigation.playlistEditor, EM_SETSEL, 0, -1);
}

void MainWindow::FinishPlaylistEdit(bool accept) {
    HWND editor = navigation.playlistEditor;
    navigation.playlistEditor = nullptr;
    int row = navigation.playlistEditRow;
    auto target = navigation.playlistEditTarget;
    auto source = navigation.playlistEditSource;
    navigation.playlistEditRow = -1;
    std::wstring name;

    if (editor) {
        int length = ::GetWindowTextLengthW(editor);
        name.resize(length + 1);
        ::GetWindowTextW(editor, name.data(), length + 1);
        name.resize(length);
        ::DestroyWindow(editor);
    }

    if (!target && row >= 0 && row < navigation.sidebar.GetCount()) {
        navigation.sidebar.DeleteString(row);
        navigation.sidebarRows.erase(navigation.sidebarRows.begin() + row);
    }

    RebuildSidebar();

    if (!closing) {
        RefreshPlaylists();
    }

    if (!accept || name.empty() || !library || !session.musikcore) {
        return;
    }

    try {
        auto utf8 = wtl::Utf8(name);

        if (target) {
            library->RenamePlaylist(
                *session.musikcore, target, utf8, [this](mc_result result, int64_t, std::string_view) {
                    PlaylistWritten(result);
                });
        }
        else {
            mc_playlist_create_options options = MC_PLAYLIST_CREATE_OPTIONS_DEFAULT;
            options.name = utf8.c_str();

            if (source) {
                options.ownership = MC_PLAYLIST_SOURCE;
                options.source_id = *source;
            }

            library->CreatePlaylist(
                *session.musikcore, options, {},
                [](mc_result result, int64_t, const mc_error*, void* user) {
                    static_cast<MainWindow*>(user)->PlaylistWritten(result);
                },
                this);
        }
    }
    catch (const api::Error& error) {
        Report(error.Result());
    }
}
