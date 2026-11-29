#pragma once
#include <windows.h>
#include <array>

class ButtonIcons {
public:
    void Attach(HWND parent, std::array<HWND, 11> buttons);
    void Resize(int size);
    void Refresh();
    void PlaybackState(bool playing, bool muted, bool repeatOne);

private:
    std::array<HWND, 11> buttons {};
    int pixels = 0;
    std::array<const wchar_t*, 11> symbols { L"configure", L"equalizer", L"view-media-visualization",
        L"media-playlist-shuffle", L"media-playlist-repeat", L"audio-volume-high", L"media-skip-backward",
        L"media-playback-start", L"media-playback-stop", L"media-skip-forward", L"folder-music" };
    void Draw(size_t i);
};
