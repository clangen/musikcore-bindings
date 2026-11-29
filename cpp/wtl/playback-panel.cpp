#include "playback-panel.h"
#include "text.h"
#include <algorithm>
#include <cmath>

namespace api = musik::core::api;

namespace {
    void SetTextIfChanged(CWindow window, const std::wstring& text) {
        int length = window.GetWindowTextLength();
        if (length == static_cast<int>(text.size())) {
            std::wstring current(length + 1, L'\0');
            window.GetWindowText(current.data(), length + 1);
            current.resize(length);
            if (current == text) {
                return;
            }
        }
        window.SetWindowText(text.c_str());
    }
}

std::wstring PlaybackPanel::Time(double seconds) {
    int total = static_cast<int>(std::clamp(seconds, 0., 2147483646.));
    wchar_t text[32] {};
    swprintf_s(text, L"%d:%02d", total / 60, total % 60);
    return text;
}

void PlaybackPanel::DisplayTime(const mc_playback_snapshot& snapshot) {
    if (GetCapture() != position.m_hWnd) {
        SetTextIfChanged(elapsed, Time(snapshot.position));
    }
    SetTextIfChanged(durationLabel, Time(snapshot.duration));
    if (GetCapture() != position.m_hWnd) {
        position.SetPos(snapshot.duration > 0 ? (int) (1000 * snapshot.position / snapshot.duration) : 0);
    }
}

void PlaybackPanel::Update(api::Playback& playback, CWindow frame, CWindow status) {
    auto snapshot = playback.Snapshot();
    if (!snapshot) {
        return;
    }
    auto labelText = snapshot->state == MC_PLAYBACK_PLAYING ? L"Pause" : L"Play";
    if (labelText != playbackLabel) {
        playbackLabel = labelText;
        playPause.SetWindowText(labelText);
    }
    bool playing = snapshot->state == MC_PLAYBACK_PLAYING;
    if (playing != isPlaying) {
        isPlaying = playing;
        status.Invalidate(FALSE);
        if (playing) {
            frame.SetTimer(ClockTimer, 200);
        }
        else {
            frame.KillTimer(ClockTimer);
        }
    }
    if (playing != spectrumActive && mc_visualizer_set_spectrum_enabled(playing) == MC_OK) {
        spectrumActive = playing;
        frame.SetTimer(SpectrumTimer, 67);
    }
    DisplayTime(*snapshot);
    if (GetCapture() != volume.m_hWnd) {
        const int percent = (int) std::lround(snapshot->volume * 100);
        this->volume.SetPos(percent);
        this->DisplayVolume(percent);
    }
    toolIcons.PlaybackState(playing, snapshot->muted, snapshot->repeat == MC_PLAYBACK_REPEAT_TRACK);
    if (shuffleActive != !!snapshot->shuffled) {
        shuffleActive = !!snapshot->shuffled;
        shuffle.Invalidate(FALSE);
    }
    if (muteActive != !!snapshot->muted) {
        muteActive = !!snapshot->muted;
        mute.Invalidate(FALSE);
    }
    bool repeating = snapshot->repeat == MC_PLAYBACK_REPEAT_TRACK || snapshot->repeat == MC_PLAYBACK_REPEAT_LIST;
    if (repeatActive != repeating) {
        repeatActive = repeating;
        repeat.Invalidate(FALSE);
    }
    SetTextIfChanged(mute, snapshot->muted ? L"Unmute" : L"Mute");
    SetTextIfChanged(shuffle, snapshot->shuffled ? L"Shuffle on" : L"Shuffle");
    SetTextIfChanged(repeat,
        snapshot->repeat == MC_PLAYBACK_REPEAT_TRACK      ? L"Repeat 1"
            : snapshot->repeat == MC_PLAYBACK_REPEAT_LIST ? L"Repeat all"
                                                          : L"Repeat");
    auto metadata = playback.CurrentTrackMetadata();
    auto label = metadata ? Wide(metadata->Title()) : L"Nothing playing";
    std::wstring credit;
    if (metadata && !metadata->Artist().empty()) {
        credit = L"by " + Wide(metadata->Artist());
    }
    if (metadata && !metadata->Album().empty()) {
        if (!credit.empty()) {
            credit += L"  ";
        }
        credit += L"from the album " + Wide(metadata->Album());
    }
    if (metadata && playingId != metadata->Id()) {
        playingId = metadata->Id();
        playingArtist = metadata->Artist();
        playingAlbum = metadata->Album();
        playingGenre = metadata->Genre();
    }
    else if (!metadata && playingId) {
        playingId = 0;
        playingArtist.clear();
        playingAlbum.clear();
        playingGenre.clear();
    }
    if (label != songLabel || credit != creditLabel) {
        creditLabel = credit;
        credits.SetWindowText(credit.c_str());
        songLabel = label;
        nowPlaying.SetWindowText(label.c_str());
        frame.SetWindowText(metadata
                ? (L"[" + Wide(metadata->Title()) + L" - " + Wide(metadata->Artist()) + L"] musikcube").c_str()
                : L"musikcube");
    }
}


void PlaybackPanel::TickSpectrum(CWindow frame, CWindow status) {
    RECT bounds {};
    status.GetClientRect(&bounds);
    bool active = spectrum.Update(MulDiv(bounds.right, 96, GetDpiForWindow(frame)), spectrumActive);
    status.Invalidate(FALSE);
    if (!spectrumActive && !active) {
        frame.KillTimer(SpectrumTimer);
    }
}

void PlaybackPanel::StopTimers(CWindow frame) {
    frame.KillTimer(ClockTimer);
    frame.KillTimer(SpectrumTimer);
    if (spectrumActive) {
        mc_visualizer_set_spectrum_enabled(false);
    }
}

void PlaybackPanel::DisplayVolume(int percent) {
    if (this->displayedVolume != percent) {
        this->displayedVolume = percent;
        this->volumePercent.SetWindowText((std::to_wstring(percent) + L"%").c_str());
    }
}
