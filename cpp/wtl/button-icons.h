#pragma once
#include <windows.h>
#include <array>

class ButtonIcons {
public:
    ~ButtonIcons();
    void Attach(HWND parent, std::array<HWND, 10> buttons);
    void Resize(int size);
    void PlaybackState(bool playing, bool muted, bool repeatOne);

private:
    std::array<HWND, 10> buttons {};
    std::array<HICON, 10> icons {};
    int pixels = 0;
    std::array<int, 10> symbols { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9 };
    void Draw(size_t i);
};
