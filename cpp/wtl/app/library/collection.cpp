#include "app/main-window.h"

void MainWindow::UpdateLibraryToggle() {
    libraryChoice.SetCurSel(navigation.browsingRemote ? 1 : 0);
}

LRESULT MainWindow::OnLibraryChoice(int, LPNMHDR, BOOL&) {
    int choice = libraryChoice.GetCurSel();

    if (choice == 0) {
        if (navigation.browsingRemote || connecting) {
            SendMessage(WM_COMMAND, IDM_LOCAL_LIBRARY);
        }
    }
    else if (choice == 1 && !navigation.browsingRemote && !connecting) {
        if ((!server.connectLocal && server.host.empty()) || connectionDraft) {
            SendMessage(WM_COMMAND, IDM_REMOTE_LIBRARY);
        }
        else {
            StartRemote(server);
        }
    }

    UpdateLibraryToggle();
    return 0;
}

LRESULT MainWindow::OnCollection(WORD, WORD command, HWND, BOOL&) {
    try {
        if (command == IDM_LOCAL_LIBRARY) {
            ++connectionTicket;
            connecting = false;
            UpdateLibraryToggle();
            const auto result = session.musikcore->SelectLibrary(MC_LIBRARY_LOCAL);

            if (result != MC_OK) {
                Report(result);
                return 0;
            }

            LoadCollection();
            SaveLibrarySelection();
            return 0;
        }

        auto settings = EditServer(m_hWnd, connectionDraft.value_or(server));

        if (!settings) {
            return 0;
        }

        StartRemote(*settings);
    }
    catch (const api::Error& error) {
        Report(error.Result());
    }

    return 0;
}

void MainWindow::StartRemote(Server settings) {
    connectionDraft = settings;
    Server endpoint = settings;

    if (settings.connectLocal) {
        constexpr auto serverPluginId = "9fc897a3-dfd5-4524-a0fc-b02f46aea4a9";
        const auto fields = api::ReadPluginSettings(*session.musikcore, serverPluginId);

        if (!fields) {
            status.SetWindowText(L"The local server plugin is unavailable.");
            return;
        }

        endpoint = Server {};
        endpoint.host = L"127.0.0.1";

        for (const auto& field : *fields) {
            if (field.key == "use_ipv6" && std::get<bool>(field.value)) {
                endpoint.host = L"localhost";
            }
            else if (field.key == "password") {
                endpoint.password = wtl::Wide(std::get<std::string>(field.value));
            }
            else if (field.key == "websocket_server_port") {
                const auto port = std::get<int32_t>(field.value);

                if (port > 0 && port <= UINT16_MAX) {
                    endpoint.metadata = port;
                }
            }
            else if (field.key == "http_server_port") {
                const auto port = std::get<int32_t>(field.value);

                if (port > 0 && port <= UINT16_MAX) {
                    endpoint.audio = port;
                }
            }
        }
    }

    // The user can switch libraries while a connection is in flight. Only
    // the most recent request may replace the active session or report errors.
    const auto ticket = ++connectionTicket;

    if (remote && connectedEndpoint && connectedEndpoint->MatchesEndpoint(endpoint) &&
        remote->State() == MC_REMOTE_CONNECTED)
    {
        try {
            SelectRemote(remote, settings, endpoint);
        }
        catch (const api::Error& error) {
            ConnectionFailed(endpoint, error.Result(), error.what());
        }

        return;
    }

    connecting = true;
    UpdateLibraryToggle();
    auto notice = L"Connecting to " + endpoint.host + L"...";
    status.SetWindowText(notice.c_str());

    try {
        auto host = wtl::Utf8(endpoint.host), password = wtl::Utf8(endpoint.password);
        mc_remote_options options = MC_REMOTE_OPTIONS_DEFAULT;
        options.host = host.c_str();
        options.password = password.c_str();
        options.websocket_port = (uint16_t) endpoint.metadata;
        options.http_port = (uint16_t) endpoint.audio;
        options.websocket_tls = options.http_tls = endpoint.tls;
        options.http_tls_allow_untrusted_certificate = endpoint.allowUntrusted;
        auto candidate = std::make_shared<api::RemoteSession>(options);
        candidate->Connect(*session.musikcore,
            [this, candidate, ticket, settings, endpoint](mc_result r, mc_remote_state, std::string_view detail) {
                if (closing || ticket != connectionTicket) {
                    return;
                }

                if (r != MC_OK) {
                    ConnectionFailed(endpoint, r, detail);
                    return;
                }

                try {
                    SelectRemote(candidate, settings, endpoint);
                }
                catch (const api::Error& error) {
                    ConnectionFailed(endpoint, error.Result(), error.what());
                }
            });
    }
    catch (const api::Error& error) {
        ConnectionFailed(endpoint, error.Result(), error.what());
    }
}

void MainWindow::SelectRemote(
    const std::shared_ptr<api::RemoteSession>& remoteSession, const Server& settings, const Server& endpoint) {
    auto selected = remoteSession->OpenLibrary();
    const auto destination = settings.controlPlaybackOnServer
        ? session.musikcore->ConfigurePlaybackDestination(selected)
        : session.musikcore->ConfigurePlaybackDestination(MC_PLAYBACK_DESTINATION_LOCAL);
    if (destination != MC_OK) {
        throw api::Error(destination);
    }

    session.musikcore->SetLibrary(selected);
    remote = remoteSession;
    connectedEndpoint = endpoint;
    server = settings;
    connectionDraft.reset();
    LoadCollection();

    try {
        SaveServer(server);
        SaveLibrarySelection();
    }
    catch (const std::exception& error) {
        status.SetWindowText(wtl::Wide(error.what()).c_str());
    }
}

void MainWindow::SaveLibrarySelection() {
    api::Settings settings(MC_SETTINGS_APPLICATION);
    settings.SetBool(RemoteLibrarySelected, navigation.browsingRemote);
    Report(settings.Save());
}

void MainWindow::RestoreLibrarySelection() {
    if (!session.musikcore || (!server.connectLocal && server.host.empty())) {
        return;
    }

    try {
        if (api::Settings(MC_SETTINGS_APPLICATION).GetBool(RemoteLibrarySelected)) {
            StartRemote(server);
        }
    }
    catch (const api::Error& error) {
        Report(error.Result());
    }
}

void MainWindow::ConnectionFailed(const Server& endpoint, mc_result result, std::string_view detail) {
    connecting = false;
    UpdateLibraryToggle();
    const auto message = L"Could not connect to " + endpoint.host + L":" + std::to_wstring(endpoint.metadata);
    session.activityLog.Append(
        message + L". " + (detail.empty() ? L"musikcore error " + std::to_wstring(result) : wtl::Wide(detail)));
    status.SetWindowText((message + L". See Settings > Activity log.").c_str());
}

void MainWindow::ConnectHost(std::wstring host) {
    Server settings;
    settings.host = std::move(host);
    StartRemote(settings);
}

void MainWindow::LoadCollection() {
    connecting = false;
    library = session.musikcore->GetLibrary();

    if (!library) {
        throw std::runtime_error("Library unavailable");
    }

    navigation.browsingRemote = library->GetStatus().kind == MC_LIBRARY_REMOTE;
    UpdateLibraryToggle();
    this->ResetTrackSearch();
    categories.constraints.clear();
    categories.ClearFilters();
    categorySelectionChanges = {};
    ++categories.categoryGeneration;
    auto desired = navigation.SelectedSource();

    if (desired) {
        library->SelectSources({ *desired });
    }
    else {
        library->ClearScope();
    }

    ResetSummary();
    ++trackList.generation;
    trackList.window.reset();
    visibleQueue.reset();
    trackResultReady = false;
    trackList.control.SetItemCountEx(0, 0);
    navigation.selectedPlaylist = 0;
    navigation.showQueue = false;
    navigation.sidebar.SetCurSel(1);
    navigation.search.EnableWindow(TRUE);
    navigation.sourceEntries.clear();
    navigation.playlists.clear();
    sourcePlaylistCache.clear();
    RebuildSidebar();
    const auto ticket = ++collectionTicket;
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
    Refresh();
}
