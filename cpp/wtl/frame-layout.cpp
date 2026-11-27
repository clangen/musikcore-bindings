#include "frame-layout.h"
#include "category-browser.h"
#include "track-list.h"
#include "playback-panel.h"
#include <windowsx.h>
#include <algorithm>
#include <filesystem>
#include "config-path.h"

int FrameLayout::Pixels(HWND frame, int logical) const {
    return MulDiv(logical, GetDpiForWindow(frame) * zoomPercent, 9600);
}

int FrameLayout::Logical(HWND frame, int pixels) const {
    return MulDiv(pixels, 9600, GetDpiForWindow(frame) * zoomPercent);
}

void FrameLayout::Arrange(CWindow frame, const FrameControls& controls, CategoryBrowser& categories,
    TrackList& trackList, PlaybackPanel& transport, bool browseVisible, bool showGenres, bool hasCover) {
    RECT client {};
    frame.GetClientRect(&client);
    auto Scale = [&](int v) {
        return Pixels(frame, v);
    };
    int width = Logical(frame, client.right);
    int height = Logical(frame, client.bottom);
    int contentTop = playbackTop ? 62 : 0;
    int side = std::clamp(sideWidth ? sideWidth : width * 17 / 100, 158, std::max(158, width / 2));
    sidebarEdge = Scale(sourcesRight ? width - side - 6 : side + 6);
    const int sourceX = sourcesRight ? width - side - 2 : 4;
    bool placingTransport = false;
    auto layout = BeginDeferWindowPos(17);
    auto move = [&](HWND child, int x, int y, int w, int h, int visibility = -1) {
        if (layout) {
            RECT current {};
            ::GetWindowRect(child, &current);
            ::MapWindowPoints(nullptr, frame, reinterpret_cast<POINT*>(&current), 2);
            int left = Scale(x), top = Scale(y + (placingTransport ? 0 : contentTop));
            int width = Scale(std::max(0, w)), height = Scale(std::max(0, h));
            bool visible = (::GetWindowLongPtrW(child, GWL_STYLE) & WS_VISIBLE) != 0;
            bool visibilityChanged = visibility >= 0 && visible != (visibility != 0);
            if (current.left != left || current.top != top || current.right - current.left != width ||
                current.bottom - current.top != height || visibilityChanged)
            {
                UINT flags = SWP_NOZORDER | SWP_NOACTIVATE;
                if (visibilityChanged) {
                    flags |= visibility ? SWP_SHOWWINDOW : SWP_HIDEWINDOW;
                }
                layout = ::DeferWindowPos(layout, child, nullptr, left, top, width, height, flags);
            }
        }
    };
    int bottom = height - 62;
    auto iconRow = [&](std::initializer_list<HWND> buttons, int y) {
        const int count = static_cast<int>(buttons.size());
        const int spacing = Scale(2);
        const int left = Scale(placingTransport ? 4 : sourceX);
        const int usable = Scale(side - 2) - (count - 1) * spacing;
        int index = 0;
        for (HWND button : buttons) {
            int start = usable * index / count;
            int end = usable * (index + 1) / count;
            RECT current {};
            ::GetWindowRect(button, &current);
            ::MapWindowPoints(nullptr, frame, reinterpret_cast<POINT*>(&current), 2);
            int newLeft = left + start + index * spacing;
            int newTop = Scale(y + (placingTransport ? 0 : contentTop));
            int newWidth = end - start;
            if (layout &&
                (current.left != newLeft || current.top != newTop || current.right - current.left != newWidth ||
                    current.bottom - current.top != Scale(23)))
            {
                layout = ::DeferWindowPos(layout, button, nullptr, left + start + index * spacing,
                    Scale(y + (placingTransport ? 0 : contentTop)), end - start, Scale(23),
                    SWP_NOZORDER | SWP_NOACTIVATE);
            }
            ++index;
        }
    };
    iconRow({ controls.settingsButton, controls.eqButton, controls.visualsButton }, bottom - 26);
    int x = sourcesRight ? 4 : side + 10;
    int area = std::max(0, width - side - 14);
    int left = area / (showGenres ? 3 : 2);
    int pane = std::clamp(categoryHeight ? categoryHeight : height / 5, 50, std::max(50, height / 2));
    categoryEdge = Scale(contentTop + pane + 6);
    int half = (side - 2) / 2;
    move(controls.localChoice, sourceX, 3, half, 22);
    move(controls.remoteChoice, sourceX + half, 3, side - 2 - half, 22);
    move(controls.search, sourceX, 31, side - 2, 17);
    move(controls.sidebar, sourceX, 54, side - 2, bottom - 107);
    move(controls.newPlaylist, sourceX, bottom - 50, side - 2, 23);
    HWND headings[] { categories.genreHeading, categories.artistHeading, categories.albumHeading };
    HWND lists[] { categories.genres, categories.artists, categories.albums };
    int slot = 0;
    for (int category : categoryOrder) {
        if (!showGenres && category == 0) {
            for (HWND child : { headings[category], lists[category] }) {
                if (layout && (::GetWindowLongPtrW(child, GWL_STYLE) & WS_VISIBLE)) {
                    layout = ::DeferWindowPos(layout, child, nullptr, 0, 0, 0, 0,
                        SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_HIDEWINDOW);
                }
            }
            continue;
        }
        int start = x + slot * left;
        int paneWidth = slot == (showGenres ? 2 : 1) ? x + area - start : left - 2;
        move(headings[category], start, 3, paneWidth, 17, browseVisible);
        move(lists[category], start, 20, paneWidth, pane - 17, browseVisible);
        ++slot;
    }
    pane = browseVisible ? pane : 0;
    move(controls.status, x, pane + 10, area, 26);
    move(trackList.control, x, pane + 37, area, bottom - pane - 39);
    placingTransport = true;
    if (playbackTop) {
        bottom = 0;
    }
    iconRow({ transport.shuffle, transport.repeat, transport.mute }, bottom + 7);
    iconRow({ transport.previous, transport.playPause, transport.stop, transport.next }, bottom + 32);
    int info = side + 10;
    int right = width - 27;
    if (hasCover) {
        move(controls.coverView, right - 50, bottom + 5, 50, 50);
        right -= 55;
    }
    else {
        move(controls.coverView, right, bottom, 0, 0);
    }
    move(transport.nowPlaying, info, bottom + 5, right - info, 16);
    move(transport.credits, info, bottom + 21, right - info, 15);
    move(transport.elapsed, info, bottom + 35, 34, 22);
    move(transport.position, info + 34, bottom + 35, right - info - 71, 22);
    move(transport.durationLabel, right - 37, bottom + 35, 37, 22);
    move(transport.volume, width - 24, bottom + 4, 22, 52);
    if (layout) {
        EndDeferWindowPos(layout);
    }
    if (!resizing) {
        trackList.FitColumns(std::max(Scale(350), Scale(area) - GetSystemMetrics(SM_CXVSCROLL) - 4));
    }
    for (auto* list : { &categories.artists, &categories.albums, &categories.genres }) {
        RECT bounds {};
        list->GetWindowRect(&bounds);
        // Reserve the vertical scrollbar even while an asynchronous category is empty.
        const int width = std::max(0,
            int(bounds.right - bounds.left) - GetSystemMetricsForDpi(SM_CXVSCROLL, GetDpiForWindow(list->m_hWnd)) -
                Scale(4));
        if (list->GetColumnWidth(0) != width) {
            list->SetColumnWidth(0, width);
        }
    }
}

int FrameLayout::DividerAt(CWindow frame, POINT p, bool browseVisible) const {
    auto Scale = [&](int v) {
        return Pixels(frame, v);
    };
    RECT bounds {};
    frame.GetClientRect(&bounds);
    if (p.y < (playbackTop ? Scale(62) : 0) || p.y >= bounds.bottom - (playbackTop ? 0 : Scale(62))) {
        return 0;
    }
    if (std::abs(p.x - sidebarEdge) <= Scale(4)) {
        return 1;
    }
    if ((sourcesRight ? p.x < sidebarEdge : p.x > sidebarEdge) && browseVisible &&
        std::abs(p.y - categoryEdge) <= Scale(3))
    {
        return 2;
    }
    return 0;
}
int FrameLayout::Preview(
    CWindow frame, CWindow dividerGuide, int draggingDivider, LPARAM pointer, bool showGuide) const {
    RECT bounds {};
    frame.GetClientRect(&bounds);
    auto Scale = [&](int v) {
        return Pixels(frame, v);
    };
    auto logical = [&](int pixels) {
        return Logical(frame, pixels);
    };
    int thickness = std::max(1, Scale(2));
    if (draggingDivider == 1) {
        int mouseX = GET_X_LPARAM(pointer);
        int width = std::clamp(
            logical(sourcesRight ? bounds.right - mouseX : mouseX) - 6, 158, std::max(158, logical(bounds.right) / 2));
        if (showGuide) {
            dividerGuide.SetWindowPos(HWND_TOP,
                (sourcesRight ? bounds.right - Scale(width + 6) : Scale(width + 6)) - thickness / 2,
                Scale(playbackTop ? 65 : 3), thickness, std::max(0, int(bounds.bottom) - Scale(65)),
                SWP_NOACTIVATE | SWP_SHOWWINDOW);
        }
        return width;
    }
    int height = std::clamp(
        logical(GET_Y_LPARAM(pointer)) - (playbackTop ? 68 : 6), 50, std::max(50, logical(bounds.bottom) / 2));
    int left = sourcesRight ? Scale(4) : sidebarEdge + Scale(4);
    int right = sourcesRight ? sidebarEdge - Scale(4) : int(bounds.right) - Scale(4);
    if (showGuide) {
        dividerGuide.SetWindowPos(HWND_TOP, left, Scale(height + (playbackTop ? 68 : 6)) - thickness / 2,
            std::max(0, right - left), thickness, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    }
    return height;
}

void FrameLayout::LoadDocking() {
    auto file = GuiConfigDirectory() / L"layout.ini";
    sourcesRight = GetPrivateProfileIntW(L"Dock", L"SourcesRight", 0, file.c_str()) != 0;
    playbackTop = GetPrivateProfileIntW(L"Dock", L"PlaybackTop", 0, file.c_str()) != 0;
    int first = GetPrivateProfileIntW(L"Dock", L"CategoryFirst", 0, file.c_str());
    int second = GetPrivateProfileIntW(L"Dock", L"CategorySecond", 1, file.c_str());
    int third = GetPrivateProfileIntW(L"Dock", L"CategoryThird", 2, file.c_str());
    if (first >= 0 && first < 3 && second >= 0 && second < 3 && third >= 0 && third < 3 && first != second &&
        first != third && second != third)
    {
        categoryOrder = { first, second, third };
    }
}

bool FrameLayout::SaveDocking() const {
    auto dir = GuiConfigDirectory();
    std::error_code error;
    std::filesystem::create_directories(dir, error);
    auto file = dir / L"layout.ini";
    return !error && WritePrivateProfileStringW(L"Dock", L"SourcesRight", sourcesRight ? L"1" : L"0", file.c_str()) &&
        WritePrivateProfileStringW(L"Dock", L"PlaybackTop", playbackTop ? L"1" : L"0", file.c_str()) &&
        WritePrivateProfileStringW(
            L"Dock", L"CategoryFirst", std::to_wstring(categoryOrder[0]).c_str(), file.c_str()) &&
        WritePrivateProfileStringW(
            L"Dock", L"CategorySecond", std::to_wstring(categoryOrder[1]).c_str(), file.c_str()) &&
        WritePrivateProfileStringW(L"Dock", L"CategoryThird", std::to_wstring(categoryOrder[2]).c_str(), file.c_str());
}

std::optional<bool> FrameLayout::DockTarget(CWindow frame, CWindow guide, DockPane pane, POINT point) const {
    RECT r {};
    frame.GetClientRect(&r);
    const bool horizontal = pane == DockPane::Playback;
    const int coordinate = horizontal ? point.y : point.x;
    const int extent = horizontal ? r.bottom : r.right;
    const int zone = std::min(extent / 3, Pixels(frame, 96));
    if (!PtInRect(&r, point) || (coordinate >= zone && coordinate < extent - zone)) {
        guide.ShowWindow(SW_HIDE);
        return std::nullopt;
    }
    const bool nearStart = coordinate < zone;
    const int thickness = std::max(2, Pixels(frame, 4));
    if (horizontal) {
        guide.SetWindowPos(
            HWND_TOP, 0, nearStart ? 0 : r.bottom - thickness, r.right, thickness, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    }
    else {
        guide.SetWindowPos(
            HWND_TOP, nearStart ? 0 : r.right - thickness, 0, thickness, r.bottom, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    }
    return horizontal ? nearStart : !nearStart;
}

void FrameLayout::EndResize(CWindow frame) {
    resizing = false;
    FinishDeferredResize(frame);
}

bool FrameLayout::DeferResize(CWindow frame) {
    if (!resizing) {
        return false;
    }
    if (!layoutQueued) {
        layoutQueued = frame.SetTimer(ResizeTimer, 16) != 0;
    }
    return layoutQueued;
}

void FrameLayout::FinishDeferredResize(CWindow frame) {
    frame.KillTimer(ResizeTimer);
    layoutQueued = false;
}
