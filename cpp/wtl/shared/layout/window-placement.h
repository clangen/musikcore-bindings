#pragma once
#include <windows.h>
#include "display-scale.h"
#include <algorithm>

namespace wtl {
    inline void ApplyDpiBounds(HWND window, LPARAM suggested) {
        const auto& r = *reinterpret_cast<const RECT*>(suggested);
        SetWindowPos(window, nullptr, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOZORDER | SWP_NOACTIVATE);
    }

    // The desired size is a client area in logical pixels. Account for the
    // monitor's actual frame and caption before fitting it to the work area.
    inline void SizeInitialWindow(HWND window, SIZE client) {
        const UINT dpi = GetDpiForWindow(window);
        const DisplayScale scale(dpi);
        RECT outer { 0, 0, scale.Pixels(client.cx), scale.Pixels(client.cy) };
        AdjustWindowRectExForDpi(&outer, GetWindowLongW(window, GWL_STYLE), GetMenu(window) != nullptr,
            GetWindowLongW(window, GWL_EXSTYLE), dpi);
        LONG width = outer.right - outer.left;
        LONG height = outer.bottom - outer.top;
        MONITORINFO info { sizeof(info) };

        if (GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &info)) {
            width = std::min(width, info.rcWork.right - info.rcWork.left);
            height = std::min(height, info.rcWork.bottom - info.rcWork.top);
        }

        SetWindowPos(window, nullptr, 0, 0, width, height, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    }

    inline void CenterWindowInWorkArea(HWND window, HWND owner = nullptr) {
        const HMONITOR monitor = MonitorFromWindow(owner ? owner : window, MONITOR_DEFAULTTONEAREST);
        MONITORINFO info { sizeof(info) };
        RECT windowBounds {};

        if (!GetMonitorInfoW(monitor, &info) || !GetWindowRect(window, &windowBounds)) {
            return;
        }

        RECT anchor = info.rcWork;

        if (owner && !IsIconic(owner)) {
            GetWindowRect(owner, &anchor);
        }

        const LONG width = windowBounds.right - windowBounds.left;
        const LONG height = windowBounds.bottom - windowBounds.top;
        const LONG x = std::clamp(anchor.left + (anchor.right - anchor.left - width) / 2, info.rcWork.left,
            std::max(info.rcWork.left, info.rcWork.right - width));
        const LONG y = std::clamp(anchor.top + (anchor.bottom - anchor.top - height) / 2, info.rcWork.top,
            std::max(info.rcWork.top, info.rcWork.bottom - height));
        SetWindowPos(window, nullptr, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }

    inline void CenterDialog(HWND dialog) {
        if (!(GetWindowLongPtrW(dialog, GWL_STYLE) & WS_CHILD)) {
            HWND owner = GetWindow(dialog, GW_OWNER);
            CenterWindowInWorkArea(dialog, owner ? GetAncestor(owner, GA_ROOTOWNER) : nullptr);
        }
    }
}
