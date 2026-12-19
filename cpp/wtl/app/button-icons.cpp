#include "button-icons.h"
#include "shared/drawing/icon-cache.h"
#include <commctrl.h>

void ButtonIcons::Attach(HWND parent, std::array<HWND, 11> handles) {
    buttons = handles;
    HWND tips = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, nullptr, WS_POPUP | TTS_ALWAYSTIP, CW_USEDEFAULT,
        CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, parent, nullptr, GetModuleHandleW(nullptr), nullptr);
    const wchar_t* labels[] { L"Settings", L"Equalizer", L"Visualizers", L"Shuffle", L"Repeat", L"Mute / unmute",
        L"Previous track", L"Play / pause", L"Stop", L"Next track", L"Music folders" };
    for (size_t i = 0; i < buttons.size(); ++i) {
        TOOLINFOW tool { sizeof(tool) };
        tool.hwnd = parent;
        tool.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
        tool.uId = (UINT_PTR) buttons[i];
        tool.lpszText = const_cast<wchar_t*>(labels[i]);
        SendMessageW(tips, TTM_ADDTOOLW, 0, (LPARAM) &tool);
    }
}

void ButtonIcons::Resize(int size) {
    if (size == pixels) {
        return;
    }

    pixels = size;

    for (size_t i = 0; i < buttons.size(); ++i) {
        Draw(i);
    }
}

void ButtonIcons::Refresh() {
    for (size_t i = 0; i < this->buttons.size(); ++i) {
        this->Draw(i);
    }
}

void ButtonIcons::Draw(size_t i) {
    HICON icon = wtl::LoadThemedIcon(this->symbols[i], this->pixels);
    SendMessageW(this->buttons[i], BM_SETIMAGE, IMAGE_ICON, reinterpret_cast<LPARAM>(icon));
}

void ButtonIcons::PlaybackState(bool playing, bool muted, bool repeatOne) {
    auto update = [&](size_t index, const wchar_t* name) {
        if (wcscmp(this->symbols[index], name) != 0) {
            this->symbols[index] = name;
            this->Draw(index);
        }
    };

    update(7, playing ? L"media-playback-pause" : L"media-playback-start");
    update(5, muted ? L"audio-volume-muted" : L"audio-volume-high");
    update(4, repeatOne ? L"media-playlist-repeat-song" : L"media-playlist-repeat");
}
