#include "shared/controls/icon-button.h"
#include "shared/controls/buffered-static.h"
#include "app/main-window.h"
#include "shared/controls/slider.h"

void MainWindow::CreatePlayerControls() {
    transport.previous.Create(m_hWnd, CWindow::rcDefault, L"Prev", ToolbarStyle, 0, Previous);
    transport.playPause.Create(m_hWnd, CWindow::rcDefault, L"Play", ToolbarStyle, 0, PlayPause);
    transport.stop.Create(m_hWnd, CWindow::rcDefault, L"Stop", ToolbarStyle, 0, Stop);
    transport.next.Create(m_hWnd, CWindow::rcDefault, L"Next", ToolbarStyle, 0, Next);

    for (HWND button : { connectionsButton.m_hWnd, settingsButton.m_hWnd, eqButton.m_hWnd, visualsButton.m_hWnd,
             transport.previous.m_hWnd, transport.playPause.m_hWnd, transport.stop.m_hWnd, transport.next.m_hWnd })
    {
        wtl::ConfigureIconButton(button);
    }

    scan.Create(m_hWnd, CWindow::rcDefault, L"Scan", WS_CHILD, 0, Scan);
    cancelScan.Create(m_hWnd, CWindow::rcDefault, L"Stop scan", WS_CHILD, 0, CancelScan);
    transport.shuffle.Create(m_hWnd, CWindow::rcDefault, L"Shuffle", ToolbarStyle, 0, Shuffle);
    transport.repeat.Create(m_hWnd, CWindow::rcDefault, L"Repeat", ToolbarStyle, 0, Repeat);
    transport.mute.Create(m_hWnd, CWindow::rcDefault, L"Mute", ToolbarStyle, 0, Mute);

    for (HWND button : { transport.shuffle.m_hWnd, transport.repeat.m_hWnd, transport.mute.m_hWnd }) {
        wtl::ConfigureIconButton(button);
    }

    transport.position.Create(
        m_hWnd, CWindow::rcDefault, nullptr, WS_CHILD | WS_VISIBLE | WS_TABSTOP | TBS_HORZ | TBS_NOTICKS, 0, Position);
    transport.volume.Create(
        m_hWnd, CWindow::rcDefault, nullptr, WS_CHILD | WS_VISIBLE | WS_TABSTOP | TBS_HORZ | TBS_NOTICKS, 0, Volume);
    transport.volumeLabel.Create(m_hWnd, CWindow::rcDefault, Localize(L"volume_label").c_str(),
        WS_CHILD | WS_VISIBLE | SS_RIGHT | SS_CENTERIMAGE);
    transport.volumePercent.Create(m_hWnd, CWindow::rcDefault, L"", WS_CHILD | WS_VISIBLE | SS_RIGHT | SS_CENTERIMAGE);
    coverView.Create(m_hWnd, CWindow::rcDefault, nullptr, WS_CHILD | WS_VISIBLE | SS_OWNERDRAW, 0, IDC_COVER);
    transport.elapsed.Create(m_hWnd, CWindow::rcDefault, L"0:00", WS_VISIBLE | WS_CHILD | SS_LEFT | SS_CENTERIMAGE);
    transport.durationLabel.Create(
        m_hWnd, CWindow::rcDefault, L"0:00", WS_VISIBLE | WS_CHILD | SS_RIGHT | SS_CENTERIMAGE);
    transport.position.SetRange(0, PlaybackPanel::SeekSteps);
    transport.volume.SetRange(0, 100);
    wtl::ConfigureSlider(transport.position);
    wtl::ConfigureSlider(transport.volume);
    transport.nowPlaying.Create(m_hWnd, CWindow::rcDefault, L"nothing playing",
        WS_CHILD | WS_VISIBLE | SS_OWNERDRAW | SS_NOTIFY, 0, IDC_NOW_PLAYING);
    transport.credits.Create(m_hWnd, CWindow::rcDefault, L"", WS_CHILD | WS_VISIBLE | SS_OWNERDRAW, 0, IDC_CREDITS);

    for (HWND child : { coverView.m_hWnd, transport.nowPlaying.m_hWnd, transport.credits.m_hWnd }) {
        SetWindowSubclass(child, wtl::BufferedStaticInput, 2, 0);
    }

    for (HWND child : { transport.nowPlaying.m_hWnd, transport.credits.m_hWnd, transport.elapsed.m_hWnd,
             transport.durationLabel.m_hWnd })
    {
        CWindow(child).ModifyStyle(0, SS_NOTIFY);
        SetWindowSubclass(child, PlaybackDockInput, 1, reinterpret_cast<DWORD_PTR>(this));
    }

    status.Create(
        m_hWnd, CWindow::rcDefault, L"Opening library...", WS_CHILD | WS_VISIBLE | SS_OWNERDRAW, 0, IDC_STATUS);
}

void MainWindow::RevealPlayingTrack() {
    if (!library) {
        return;
    }

    CancelStartupReveal();
    const auto id = transport.hasActiveTrack ? transport.playingId : 0;

    if (!navigation.showQueue && !navigation.selectedPlaylist && !navigation.SelectedSource() &&
        !searchRefreshPending && !navigation.search.GetWindowTextLength() && categories.constraints.empty() &&
        !categories.HasNameFilter(CategoryField::Genre) && !categories.HasNameFilter(CategoryField::Artist) &&
        !categories.HasNameFilter(CategoryField::Album) && trackResultReady && trackList.window &&
        (!id || RevealTrackRow(id)))
    {
        KillTimer(SearchTimer);

        if (id) {
            categories.RevealCategories({ transport.playingGenre, transport.playingArtist, transport.playingAlbum });
        }

        return;
    }

    navigation.sidebar.SetCurSel(1);
    SelectSidebar(true, id);
}

void MainWindow::CancelStartupReveal() {
    revealStartupTrack = false;
}

LRESULT MainWindow::OnPrevious(WORD, WORD, HWND, BOOL&) {
    Report(session.playback->Control(MC_PLAYBACK_PREVIOUS));
    return 0;
}

LRESULT MainWindow::OnPlayPause(WORD, WORD, HWND, BOOL&) {
    Report(session.playback->Control(MC_PLAYBACK_TOGGLE_PAUSE));
    return 0;
}

LRESULT MainWindow::OnStop(WORD, WORD, HWND, BOOL&) {
    const auto result = session.playback->Control(MC_PLAYBACK_STOP);

    if (result == MC_OK) {
        this->cover.Dismiss(this->coverView);
    }

    Report(result);
    return 0;
}

LRESULT MainWindow::OnNext(WORD, WORD, HWND, BOOL&) {
    Report(session.playback->Control(MC_PLAYBACK_NEXT));
    return 0;
}

LRESULT MainWindow::OnShuffle(WORD, WORD, HWND, BOOL&) {
    Report(session.playback->Control(MC_PLAYBACK_TOGGLE_SHUFFLE));
    return 0;
}

LRESULT MainWindow::OnRepeat(WORD, WORD, HWND, BOOL&) {
    Report(session.playback->Control(MC_PLAYBACK_TOGGLE_REPEAT));
    return 0;
}

LRESULT MainWindow::OnMute(WORD, WORD, HWND, BOOL&) {
    Report(session.playback->Control(MC_PLAYBACK_TOGGLE_MUTE));
    return 0;
}

LRESULT MainWindow::OnTransportDraw(int, LPNMHDR header, BOOL&) {
    return wtl::DrawSlider(*reinterpret_cast<NMCUSTOMDRAW*>(header));
}

LRESULT MainWindow::OnScroll(UINT, WPARAM event, LPARAM control, BOOL&) {
    if (control) {
        ::InvalidateRect((HWND) control, nullptr, FALSE);
    }

    if (closing || !session.playback) {
        return 0;
    }

    if ((HWND) control == transport.position.m_hWnd) {
        auto playbackState = session.playback->State();

        if (playbackState && playbackState->duration > 0) {
            double target = playbackState->duration * transport.position.GetPos() / double(PlaybackPanel::SeekSteps);

            if (LOWORD(event) == TB_THUMBTRACK) {
                transport.elapsed.SetWindowText(PlaybackPanel::Time(target).c_str());
            }
            else {
                Report(session.playback->Seek(target));
            }
        }
    }
    else if ((HWND) control == transport.volume.m_hWnd) {
        const int percent = transport.volume.GetPos();
        transport.DisplayVolume(percent);
        this->Report(session.playback->SetVolume(percent / 100.0));
    }

    return 0;
}

void MainWindow::UpdateArtworkAnimation() {
    this->cover.Tick(this->coverView);

    if (this->cover.Reveal() != this->artworkReveal) {
        this->artworkReveal = this->cover.Reveal();
        this->Relayout();
    }

    if (!this->cover.Animating()) {
        this->KillTimer(ArtworkTimer);
    }
}

LRESULT MainWindow::OnCoverReady(UINT, WPARAM, LPARAM, BOOL&) {
    this->cover.Complete(this->coverView);
    this->UpdateArtworkAnimation();

    if (this->cover.Animating()) {
        this->SetTimer(ArtworkTimer, FrameIntervalMs);
    }

    return 0;
}

void MainWindow::ReadCover() {
    if (closing || !session.playback) {
        return;
    }

    try {
        this->cover.Read(*session.musikcore, *session.playback, this->coverView);
    }
    catch (const api::Error& error) {
        this->Report(error.Result());
    }
}

void MainWindow::UpdatePlayback() {
    if (closing || !session.playback) {
        return;
    }

    try {
        auto previousId = transport.playingId;
        auto hadActiveTrack = transport.hasActiveTrack;
        const bool hadTrackLine = transport.hasMetadata || transport.loadingTrack;
        transport.Update(*session.musikcore, *session.playback, m_hWnd, status);

        if ((transport.hasMetadata || transport.loadingTrack) != hadTrackLine) {
            Relayout();
        }

        // Only the library view needs track highlighting and startup selection.
        if (!library) {
            return;
        }

        if (transport.playingId != previousId || transport.hasActiveTrack != hadActiveTrack) {
            for (auto* list : { &trackList.control, &categories.artists, &categories.albums, &categories.genres }) {
                list->Invalidate(FALSE);
            }
        }

        RevealStartupTrack();
    }
    catch (const api::Error& error) {
        Report(error.Result());
    }
}

void MainWindow::PlayLibraryTracks(const api::TrackList& tracks, size_t row) {
    if (!navigation.BrowsingRemote() && session.playback->Status().destination == MC_PLAYBACK_DESTINATION_REMOTE) {
        const auto result = session.musikcore->ConfigurePlaybackDestination(MC_PLAYBACK_DESTINATION_LOCAL);

        if (result != MC_OK) {
            this->Report(result);
            return;
        }
    }

    this->Report(session.playback->Play(tracks, row));
}

void MainWindow::PlaySelection() {
    int row = trackList.control.GetNextItem(-1, LVNI_SELECTED);

    if (row < 0 || !trackList.window) {
        return;
    }

    if (navigation.showQueue) {
        if (visibleQueue) {
            const auto result = session.playback->PlayQueueEntry(*visibleQueue, trackList.SourceRow(row));
            if (result == MC_ERROR_NOT_FOUND) {
                session.activityLog.Append(Localize(L"queue_track_unavailable"));
            }
            else {
                Report(result);
            }
        }
    }
    else {
        PlayLibraryTracks(trackList.window->Result(), trackList.SourceRow(row));
    }
}

void MainWindow::UpdatePlaybackClock() {
    if (closing || !session.playback) {
        return;
    }

    try {
        if (auto state = session.playback->State()) {
            transport.DisplayTime(*state);
        }
    }
    catch (const api::Error& error) {
        Report(error.Result());
    }
}
