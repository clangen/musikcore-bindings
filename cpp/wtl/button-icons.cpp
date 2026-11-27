#include "button-icons.h"
#include <commctrl.h>
#include <algorithm>
#include <cmath>
#include <vector>

namespace {
    // Sample normalized silhouettes at 4x resolution for crisp small toolbar icons.
    bool Stroke(double x, double y, double x1, double y1, double x2, double y2) {
        double dx = x2 - x1, dy = y2 - y1;
        double t = std::clamp(((x - x1) * dx + (y - y1) * dy) / (dx * dx + dy * dy), 0., 1.);
        return std::hypot(x - x1 - t * dx, y - y1 - t * dy) < .095;
    }
    bool Inside(int symbol, double x, double y) {
        if (symbol == 0) {
            double radius = std::hypot(x, y);
            double angle = std::atan2(y, x);
            return radius > .32 && radius < (.75 + .16 * std::clamp(3.0 * std::cos(8 * angle), -1.0, 1.0));
        }
        if (symbol == 1) {
            for (int i = 0; i < 3; ++i) {
                double axis = (i - 1) * .57;
                double knob = i == 1 ? -.38 : i == 0 ? .18 : .42;
                if ((std::abs(x - axis) < .08 && std::abs(y) < .84) ||
                    (std::abs(x - axis) < .23 && std::abs(y - knob) < .14))
                {
                    return true;
                }
            }
        }
        else if (symbol == 2) {
            const double tops[] { .10, -.42, -.88, -.15 };
            for (int i = 0; i < 4; ++i) {
                if (std::abs(x - (-.68 + i * .45)) < .15 && y > tops[i] && y < .72) {
                    return true;
                }
            }
        }
        if (symbol == 3) { // Shuffle
            bool arrows = x > .46 && x < .90 && std::min(std::abs(y - .48), std::abs(y + .48)) < (.90 - x) * .76;
            return arrows || Stroke(x, y, -.80, -.48, -.48, -.48) || Stroke(x, y, -.48, -.48, .42, .48) ||
                Stroke(x, y, .42, .48, .6, .48) || Stroke(x, y, -.80, .48, -.48, .48) ||
                Stroke(x, y, -.48, .48, -.22, .17) || Stroke(x, y, .05, -.12, .42, -.48) ||
                Stroke(x, y, .42, -.48, .6, -.48);
        }
        if (symbol == 4 || symbol == 12) { // Repeat
            bool arrows = (x > .27 && x < .78 && std::abs(y + .47) < (.78 - x) * .66) ||
                (x < -.27 && x > -.78 && std::abs(y - .47) < (x + .78) * .66);
            bool loop = arrows || Stroke(x, y, -.69, -.04, -.69, -.30) || Stroke(x, y, -.69, -.30, -.5, -.47) ||
                Stroke(x, y, -.5, -.47, .46, -.47) || Stroke(x, y, .69, .04, .69, .30) ||
                Stroke(x, y, .69, .30, .5, .47) || Stroke(x, y, .5, .47, -.46, .47);
            return loop || (symbol == 12 && std::abs(x) < .09 && std::abs(y) < .24);
        }
        if (symbol == 5 || symbol == 11) {
            bool speaker =
                (x > -.83 && x < -.48 && std::abs(y) < .30) || (x >= -.48 && x < -.08 && std::abs(y) < x + .8);
            if (symbol == 11) {
                return speaker || Stroke(x, y, .24, -.29, .76, .29) || Stroke(x, y, .24, .29, .76, -.29);
            }
            return speaker ||
                (x > .06 && std::abs(std::atan2(y, x)) < .84 &&
                    (std::abs(std::hypot(x, y) - .36) < .09 || std::abs(std::hypot(x, y) - .72) < .09));
        }
        if (symbol == 6 || symbol == 9) {
            if (symbol == 6) {
                x = -x;
            }
            return (x >= -.69 && x <= .45 && std::abs(y) < (.45 - x) * .59) ||
                (x > .49 && x < .72 && std::abs(y) < .68);
        }
        if (symbol == 7) {
            return x > -.53 && x < .77 && std::abs(y) < (.77 - x) * .56;
        }
        if (symbol == 8) {
            return std::abs(x) < .62 && std::abs(y) < .62;
        }
        if (symbol == 10) {
            return std::abs(std::abs(x) - .33) < .17 && std::abs(y) < .69;
        }
        return false;
    }

    HICON MakeIcon(int symbol, int size) {
        BITMAPINFO info {};
        info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth = size;
        info.bmiHeader.biHeight = -size;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        DWORD* pixels = nullptr;
        HBITMAP color = CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, (void**) &pixels, nullptr, 0);
        if (!color) {
            return nullptr;
        }
        auto ink = GetSysColor(COLOR_BTNTEXT);
        for (int y = 0; y < size; ++y) {
            for (int x = 0; x < size; ++x) {
                unsigned samples = 0;
                for (int j = 0; j < 4; ++j) {
                    for (int i = 0; i < 4; ++i) {
                        samples += Inside(symbol, 2 * (x + (i + .5) / 4) / size - 1, 2 * (y + (j + .5) / 4) / size - 1);
                    }
                }
                unsigned alpha = (samples * 255 + 8) / 16;
                pixels[y * size + x] = (alpha << 24) | ((GetRValue(ink) * alpha / 255) << 16) |
                    ((GetGValue(ink) * alpha / 255) << 8) | (GetBValue(ink) * alpha / 255);
            }
        }
        std::vector<BYTE> bits(((size + 15) / 16) * 2 * size, 0);
        HBITMAP mask = CreateBitmap(size, size, 1, 1, bits.data());
        ICONINFO source { TRUE, 0, 0, mask, color };
        HICON result = mask ? CreateIconIndirect(&source) : nullptr;
        DeleteObject(mask);
        DeleteObject(color);
        return result;
    }
}

ButtonIcons::~ButtonIcons() {
    for (auto icon : icons) {
        if (icon) {
            DestroyIcon(icon);
        }
    }
}

void ButtonIcons::Attach(HWND parent, std::array<HWND, 10> handles) {
    buttons = handles;
    HWND tips = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, nullptr, WS_POPUP | TTS_ALWAYSTIP, CW_USEDEFAULT,
        CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, parent, nullptr, GetModuleHandleW(nullptr), nullptr);
    const wchar_t* labels[] { L"Settings", L"Equalizer", L"Visualizers", L"Shuffle", L"Repeat", L"Mute / unmute",
        L"Previous track", L"Play / pause", L"Stop", L"Next track" };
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
void ButtonIcons::Draw(size_t i) {
    HICON next = MakeIcon(symbols[i], pixels);
    if (!next) {
        return;
    }
    SendMessageW(buttons[i], BM_SETIMAGE, IMAGE_ICON, (LPARAM) next);
    if (icons[i]) {
        DestroyIcon(icons[i]);
    }
    icons[i] = next;
}
void ButtonIcons::PlaybackState(bool playing, bool muted, bool repeatOne) {
    for (auto change :
        { std::pair<int, int> { 7, playing ? 10 : 7 }, { 5, muted ? 11 : 5 }, { 4, repeatOne ? 12 : 4 } })
    {
        if (symbols[change.first] != change.second) {
            symbols[change.first] = change.second;
            Draw(change.first);
        }
    }
}
