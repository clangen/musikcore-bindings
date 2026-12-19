#include "frame-layout.h"
#include "category-browser.h"
#include "track-list.h"
#include "playback-panel.h"
#include <windowsx.h>
#include <algorithm>
#include <cmath>
#include <vector>
#include "text.h"
#include <musikcore/settings.hpp>

namespace {
    template <typename Move>
    void placeDockedTransport(RECT playback, HWND coverView, HWND visualizer, PlaybackPanel& transport,
        double coverReveal, Move&& move)
    {
        int leftEdge = playback.left, bottom = playback.top;
        int playbackWidth = std::max(0L, playback.right - playback.left);
        int buttonsWidth = std::min(156, playbackWidth / 3);
        HWND top[] { transport.shuffle, transport.repeat, transport.mute, visualizer };
        HWND lower[] { transport.previous, transport.playPause, transport.stop, transport.next };
        if (playbackWidth < 300) {
            int controlsWidth = std::max(0, playbackWidth - 4);
            const int coverSize = std::min(50, controlsWidth / 4);
            const int coverWidth = (int) std::lround(coverSize * coverReveal);
            const int buttonRowWidth = std::max(0, controlsWidth - (int) std::lround((coverSize + 6) * coverReveal));
            for (int i = 0; i < 4; ++i) {
                move(top[i], leftEdge + buttonRowWidth * i / 4, bottom + 3, buttonRowWidth / 4 - 2, 23);
            }
            for (int i = 0; i < 4; ++i) {
                move(lower[i], leftEdge + buttonRowWidth * i / 4, bottom + 28, buttonRowWidth / 4 - 2, 23);
            }
            const int volumeWidth = std::clamp(controlsWidth / 3, 24, 76);
            const int volumeLeft = leftEdge + controlsWidth - volumeWidth - 38;
            const int volumeCenter = bottom + 73;
            move(transport.volumeLabel, volumeLeft - 28, volumeCenter - 8, 24, 16);
            move(transport.volume, volumeLeft, volumeCenter - 10, volumeWidth, 20);
            move(transport.volumePercent, volumeLeft + volumeWidth + 4, volumeCenter - 8, 34, 16);
            move(transport.nowPlaying, leftEdge + 2, (transport.playingId || transport.loadingTrack) ? bottom + 54 : volumeCenter - 8,
                controlsWidth - volumeWidth - 72, 16);
            move(transport.credits, leftEdge + 2, bottom + 71, controlsWidth - volumeWidth - 72, 15, transport.playingId || transport.loadingTrack);
            move(transport.elapsed, leftEdge + 2, bottom + 88, 32, 22);
            move(transport.position, leftEdge + 34, bottom + 88, controlsWidth - 68, 22);
            move(transport.durationLabel, leftEdge + controlsWidth - 34, bottom + 88, 34, 22);
            move(coverView, leftEdge + buttonRowWidth + 4, bottom + 3, coverWidth, coverSize, coverWidth > 0);
            return;
        }
        for (int i = 0; i < 4; ++i) {
            move(top[i], leftEdge + 4 + buttonsWidth * i / 4, bottom + 7, buttonsWidth / 4 - 2, 23);
        }
        for (int i = 0; i < 4; ++i) {
            move(lower[i], leftEdge + 4 + buttonsWidth * i / 4, bottom + 32, buttonsWidth / 4 - 2, 23);
        }
        const int lastButtonRight = leftEdge + 4 + buttonsWidth * 3 / 4 + buttonsWidth / 4 - 2;
        int info = lastButtonRight + 8, right = playback.right - 5;
        const int coverWidth = (int) std::lround(50 * coverReveal);
        move(coverView, info, bottom + 5, coverWidth, 50, coverWidth > 0);
        info += (int) std::lround(58 * coverReveal);
        const int volumeWidth = std::clamp((right - info) / 3, 24, 76);
        const int volumeLeft = right - volumeWidth - 38;
        const int volumeCenter = bottom + 20;
        move(transport.volumeLabel, volumeLeft - 28, volumeCenter - 8, 24, 16);
        move(transport.volume, volumeLeft, volumeCenter - 10, volumeWidth, 20);
        move(transport.volumePercent, volumeLeft + volumeWidth + 4, volumeCenter - 8, 34, 16);
        move(transport.nowPlaying, info, (transport.playingId || transport.loadingTrack) ? bottom + 5 : volumeCenter - 8, volumeLeft - info - 32, 16);
        move(transport.credits, info, bottom + 21, volumeLeft - info - 32, 15, transport.playingId || transport.loadingTrack);
        move(transport.elapsed, info, bottom + 35, 34, 22);
        move(transport.position, info + 34, bottom + 35, right - info - 71, 22);
        move(transport.durationLabel, right - 37, bottom + 35, 37, 22);
    }
}

void FrameLayout::ArrangeFloatingPlayback(HWND host, int header, HWND coverView, HWND visualizer,
    PlaybackPanel& transport, double coverReveal)
{
    RECT bounds {};
    GetClientRect(host, &bounds);
    const RECT playback { 0, Logical(host, header), Logical(host, bounds.right), Logical(host, bounds.bottom) };
    auto layout = BeginDeferWindowPos(17);
    struct Placement { HWND child; RECT rectangle; UINT flags; };
    std::vector<Placement> placements;
    auto move = [&](HWND child, int x, int y, int width, int height, bool visible = true) {
        if (!child || GetParent(child) != host) {
            return;
        }
        RECT next { Pixels(host, x), Pixels(host, y), Pixels(host, x + std::max(0, width)),
            Pixels(host, y + std::max(0, height)) };
        RECT current {};
        GetWindowRect(child, &current);
        MapWindowPoints(nullptr, host, reinterpret_cast<POINT*>(&current), 2);
        const bool shown = (GetWindowLongPtrW(child, GWL_STYLE) & WS_VISIBLE) != 0;
        if (EqualRect(&current, &next) && shown == visible) {
            return;
        }
        const UINT flags = SWP_NOACTIVATE | SWP_NOZORDER | (shown == visible ? 0 : visible ? SWP_SHOWWINDOW : SWP_HIDEWINDOW);
        placements.push_back({ child, next, flags });
        if (layout) {
            layout = DeferWindowPos(layout, child, nullptr, next.left, next.top,
                next.right - next.left, next.bottom - next.top, flags);
        }
    };
    placeDockedTransport(playback, coverView, visualizer, transport, coverReveal, move);
    if (!layout || !EndDeferWindowPos(layout)) {
        for (const auto& placement : placements) {
            const auto& rect = placement.rectangle;
            SetWindowPos(placement.child, nullptr, rect.left, rect.top, rect.right - rect.left,
                rect.bottom - rect.top, placement.flags);
        }
    }
}

int FrameLayout::Pixels(HWND frame, int logical) const {
    return MulDiv(logical, GetDpiForWindow(frame) * zoomPercent, 9600);
}

int FrameLayout::Logical(HWND frame, int pixels) const {
    return MulDiv(pixels, 9600, GetDpiForWindow(frame) * zoomPercent);
}

void FrameLayout::Arrange(CWindow frame, const FrameControls& controls, CategoryBrowser& categories,
    TrackList& trackList, PlaybackPanel& transport, bool browseVisible, bool showGenres, double coverReveal) {
    if (flexible) {
        ArrangeDocked(frame, controls, categories, trackList, transport, browseVisible, showGenres, coverReveal);
        return;
    }
    RECT client {};
    frame.GetClientRect(&client);
    auto Scale = [&](int v) {
        return Pixels(frame, v);
    };
    int width = Logical(frame, client.right);
    int height = Logical(frame, client.bottom) - ToolbarHeight;
    int contentTop = (playbackTop ? 62 : 0) + ToolbarHeight;
    int side = std::clamp(sideWidth ? sideWidth : width * 17 / 100, 158, std::max(158, width / 2));
    sidebarEdge = Scale(sourcesRight ? width - side - 6 : side + 6);
    const int sourceX = sourcesRight ? width - side - 2 : 4;
    bool placingTransport = false;
    struct Placement {
        HWND child;
        int x, y, width, height;
        UINT flags;
    };
    std::vector<Placement> pending;
    pending.reserve(32);
    auto layout = BeginDeferWindowPos(17);
    auto replay = [&] {
        for (const auto& item : pending) {
            ::SetWindowPos(item.child, nullptr, item.x, item.y, item.width, item.height, item.flags);
        }
    };
    auto place = [&](HWND child, int x, int y, int width, int height, UINT flags) {
        pending.push_back({ child, x, y, width, height, flags });
        if (layout) {
            layout = ::DeferWindowPos(layout, child, nullptr, x, y, width, height, flags);
            if (!layout) {
                replay();
            }
        }
        else {
            ::SetWindowPos(child, nullptr, x, y, width, height, flags);
        }
    };
    auto move = [&](HWND child, int x, int y, int w, int h, int visibility = -1) {
        if (child && ::GetParent(child) == frame.m_hWnd) {
            RECT current {};
            ::GetWindowRect(child, &current);
            ::MapWindowPoints(nullptr, frame, reinterpret_cast<POINT*>(&current), 2);
            int left = Scale(x), top = Scale(y + (placingTransport ? ToolbarHeight : contentTop));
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
                place(child, left, top, width, height, flags);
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
            if (::GetParent(button) != frame.m_hWnd) {
                ++index;
                continue;
            }
            int start = usable * index / count;
            int end = usable * (index + 1) / count;
            RECT current {};
            ::GetWindowRect(button, &current);
            ::MapWindowPoints(nullptr, frame, reinterpret_cast<POINT*>(&current), 2);
            int newLeft = left + start + index * spacing;
            int newTop = Scale(y + (placingTransport ? ToolbarHeight : contentTop));
            int newWidth = end - start;
            if (current.left != newLeft || current.top != newTop || current.right - current.left != newWidth ||
                current.bottom - current.top != Scale(23))
            {
                place(button, left + start + index * spacing, Scale(y + (placingTransport ? ToolbarHeight : contentTop)),
                    end - start, Scale(23), SWP_NOZORDER | SWP_NOACTIVATE);
            }
            ++index;
        }
    };
    move(controls.sourcePane, sourceX, 3, side - 2, bottom - 3);
    int x = sourcesRight ? 4 : side + 10;
    int area = std::max(0, width - side - 14);
    int left = area / (showGenres ? 3 : 2);
    int pane = std::clamp(categoryHeight ? categoryHeight : height / 5, 50, std::max(50, height / 2));
    categoryEdge = Scale(contentTop + pane + 6);
    HWND headings[] { categories.genreHeading, categories.artistHeading, categories.albumHeading };
    HWND lists[] { categories.genres, categories.artists, categories.albums };
    int slot = 0;
    for (int category : categoryOrder) {
        if (!showGenres && category == 0) {
            for (HWND child : { headings[category], lists[category] }) {
                if (::GetWindowLongPtrW(child, GWL_STYLE) & WS_VISIBLE) {
                    place(child, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_HIDEWINDOW);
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
    iconRow({ transport.shuffle, transport.repeat, transport.mute, controls.visualizer }, bottom + 7);
    iconRow({ transport.previous, transport.playPause, transport.stop, transport.next }, bottom + 32);
    int info = side + 10;
    int right = width - 5;
    const int coverWidth = (int) std::lround(50 * coverReveal);
    move(controls.coverView, info, bottom + 5, coverWidth, 50, coverWidth > 0);
    info += (int) std::lround(58 * coverReveal);
    const int volumeWidth = std::clamp((right - info) / 3, 24, 76);
    const int volumeLeft = right - volumeWidth - 38;
    const int volumeCenter = bottom + 20;
    move(transport.volumeLabel, volumeLeft - 28, volumeCenter - 8, 24, 16);
    move(transport.volume, volumeLeft, volumeCenter - 10, volumeWidth, 20);
    move(transport.volumePercent, volumeLeft + volumeWidth + 4, volumeCenter - 8, 34, 16);
    move(transport.nowPlaying, info, (transport.playingId || transport.loadingTrack) ? bottom + 5 : volumeCenter - 8, volumeLeft - info - 32, 16);
    move(transport.credits, info, bottom + 21, volumeLeft - info - 32, 15, transport.playingId || transport.loadingTrack);
    move(transport.elapsed, info, bottom + 35, 34, 22);
    move(transport.position, info + 34, bottom + 35, right - info - 71, 22);
    move(transport.durationLabel, right - 37, bottom + 35, 37, 22);
    if (layout && !EndDeferWindowPos(layout)) {
        replay();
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

void FrameLayout::PrepareDocking(CWindow frame, bool showGenres, bool browseVisible) {
    if (!this->flexible) {
        RECT client {};
        frame.GetClientRect(&client);
        const int width = this->Logical(frame, client.right);
        const int height = this->Logical(frame, client.bottom) - ToolbarHeight;
        const int source = std::clamp(this->sideWidth ? this->sideWidth : width * 17 / 100, 158,
            std::max(158, width / 2)) - 2;
        const int category = std::clamp(this->categoryHeight ? this->categoryHeight : height / 5, 50,
            std::max(50, height / 2));
        this->tree.Reset(this->sourcesRight, this->categoryOrder, { source, category });
    }
    this->ArrangeDockTree(this->tree, frame, showGenres, browseVisible);
}

void FrameLayout::ArrangeDockTree(DockTree& layout, CWindow frame, bool showGenres, bool browseVisible) const {
    RECT client {};
    frame.GetClientRect(&client);
    int width = Logical(frame, client.right);
    int height = Logical(frame, client.bottom);
    bool dockedPlayback = this->playbackFloating || layout.Contains(DockItem::Playback);
    layout.Arrange({ 4, ToolbarHeight + (dockedPlayback || !this->playbackTop ? 3L : 65L), std::max(4, width - 4),
                     std::max(3, height - (dockedPlayback || this->playbackTop ? 3 : 65)) },
        showGenres, browseVisible);
}

void FrameLayout::ArrangeDocked(CWindow frame, const FrameControls& controls, CategoryBrowser& categories,
    TrackList& trackList, PlaybackPanel& transport, bool browseVisible, bool showGenres, double coverReveal) {
    PrepareDocking(frame, showGenres, browseVisible);
    auto scale = [&](int v) {
        return Pixels(frame, v);
    };
    struct Placement {
        HWND child;
        RECT rect;
        UINT flags;
    };
    std::vector<Placement> pending;
    pending.reserve(32);
    HDWP layout = BeginDeferWindowPos(32);
    auto move = [&](HWND child, int x, int y, int w, int h, bool visible = true) {
        if (!child || GetParent(child) != frame.m_hWnd) {
            return;
        }
        RECT old {};
        GetWindowRect(child, &old);
        MapWindowPoints(nullptr, frame, reinterpret_cast<POINT*>(&old), 2);
        RECT next { scale(x), scale(y), scale(x + std::max(0, w)), scale(y + std::max(0, h)) };
        bool wasVisible = (GetWindowLongPtrW(child, GWL_STYLE) & WS_VISIBLE) != 0;
        if (!EqualRect(&old, &next) || wasVisible != visible) {
            UINT flags = SWP_NOZORDER | SWP_NOACTIVATE;
            if (visible != wasVisible) {
                flags |= visible ? SWP_SHOWWINDOW : SWP_HIDEWINDOW;
            }
            pending.push_back({ child, next, flags });
            if (layout) {
                layout = DeferWindowPos(
                    layout, child, nullptr, next.left, next.top, next.right - next.left, next.bottom - next.top, flags);
                if (!layout) {
                    for (const auto& item : pending) {
                        SetWindowPos(item.child, nullptr, item.rect.left, item.rect.top,
                            item.rect.right - item.rect.left, item.rect.bottom - item.rect.top, item.flags);
                    }
                }
            }
            else {
                SetWindowPos(
                    child, nullptr, next.left, next.top, next.right - next.left, next.bottom - next.top, flags);
            }
        }
    };
    auto source = tree.Bounds(DockItem::Sources);
    int sourceWidth = std::max(0L, source.right - source.left);
    int sourceHeight = std::max(0L, source.bottom - source.top);
    move(controls.sourcePane, source.left, source.top, sourceWidth, sourceHeight);
    HWND headings[] { categories.genreHeading, categories.artistHeading, categories.albumHeading };
    HWND lists[] { categories.genres, categories.artists, categories.albums };
    const DockItem items[] { DockItem::Genres, DockItem::Artists, DockItem::Albums };
    for (int i = 0; i < 3; ++i) {
        RECT r = tree.Bounds(items[i]);
        bool visible = !IsRectEmpty(&r);
        int w = std::max(0L, r.right - r.left), h = std::max(0L, r.bottom - r.top);
        move(headings[i], r.left, r.top, w, std::min(17, h), visible);
        move(lists[i], r.left, r.top + 17, w, h - 17, visible);
    }
    auto tracks = tree.Bounds(DockItem::Tracks);
    int trackWidth = std::max(0L, tracks.right - tracks.left), trackHeight = std::max(0L, tracks.bottom - tracks.top);
    move(controls.status, tracks.left, tracks.top, trackWidth, 26);
    move(trackList.control, tracks.left, tracks.top + 28, trackWidth, trackHeight - 28);
    auto equalizer = tree.Bounds(DockItem::Equalizer);
    bool eqVisible = !IsRectEmpty(&equalizer);
    int eqWidth = std::max(0L, equalizer.right - equalizer.left),
        eqHeight = std::max(0L, equalizer.bottom - equalizer.top);
    move(controls.equalizerHeading, equalizer.left, equalizer.top, eqWidth, std::min(17, eqHeight), eqVisible);
    move(controls.equalizer, equalizer.left, equalizer.top + 17, eqWidth, eqHeight - 17, eqVisible);

    auto finish = [&] {
        if (layout && !EndDeferWindowPos(layout)) {
            for (const auto& item : pending) {
                SetWindowPos(item.child, nullptr, item.rect.left, item.rect.top, item.rect.right - item.rect.left,
                    item.rect.bottom - item.rect.top, item.flags);
            }
        }
        for (int i = 0; i < 3; ++i) {
            RECT r = tree.Bounds(items[i]);
            if (IsRectEmpty(&r) || GetParent(lists[i]) != frame.m_hWnd) {
                continue;
            }
            int column = std::max(0,
                scale(r.right - r.left) - GetSystemMetricsForDpi(SM_CXVSCROLL, GetDpiForWindow(lists[i])) - scale(4));
            if (ListView_GetColumnWidth(lists[i], 0) != column) {
                ListView_SetColumnWidth(lists[i], 0, column);
            }
        }
        if (!resizing) {
            trackList.FitColumns(std::max(scale(350), scale(trackWidth) - GetSystemMetrics(SM_CXVSCROLL) - 4));
        }
    };

    if (playbackFloating) {
        finish();
        return;
    }
    RECT client {};
    frame.GetClientRect(&client);
    int width = Logical(frame, client.right), height = Logical(frame, client.bottom);
    RECT playback = tree.Contains(DockItem::Playback)
        ? tree.Bounds(DockItem::Playback)
        : RECT { 0, playbackTop ? long(ToolbarHeight) : long(height - 62), long(width), playbackTop ? long(ToolbarHeight + 62) : long(height) };
    placeDockedTransport(playback, controls.coverView, controls.visualizer, transport, coverReveal, move);
    finish();
}

int FrameLayout::DividerAt(CWindow frame, POINT p, bool browseVisible) const {
    auto Scale = [&](int v) {
        return Pixels(frame, v);
    };
    RECT bounds {};
    frame.GetClientRect(&bounds);
    if (p.y < (Scale(ToolbarHeight + (playbackTop ? 62 : 0))) || p.y >= bounds.bottom - (playbackTop ? 0 : Scale(62))) {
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
                Scale(ToolbarHeight + (playbackTop ? 65 : 3)), thickness, std::max(0, int(bounds.bottom) - Scale(ToolbarHeight + 65)),
                SWP_NOACTIVATE | SWP_SHOWWINDOW);
        }
        return width;
    }
    int height = std::clamp(
        logical(GET_Y_LPARAM(pointer)) - (ToolbarHeight + (playbackTop ? 68 : 6)), 50, std::max(50, logical(bounds.bottom) / 2));
    int left = sourcesRight ? Scale(4) : sidebarEdge + Scale(4);
    int right = sourcesRight ? sidebarEdge - Scale(4) : int(bounds.right) - Scale(4);
    if (showGuide) {
        dividerGuide.SetWindowPos(HWND_TOP, left, Scale(height + (ToolbarHeight + (playbackTop ? 68 : 6))) - thickness / 2,
            std::max(0, right - left), thickness, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    }
    return height;
}

void FrameLayout::ResetDocking() {
    sourcesRight = false;
    playbackTop = false;
    playbackFloating = false;
    sideWidth = 0;
    categoryHeight = 0;
    categoryOrder = { 0, 1, 2 };
    tree.Reset(sourcesRight, categoryOrder);
    flexible = false;
}

namespace {
    namespace api = musik::core::api;
    constexpr auto SourcesRightKey = "WtlDockSourcesRight";
    constexpr auto PlaybackTopKey = "WtlDockPlaybackTop";
    constexpr auto CategoryOrderKeys = std::array { "WtlDockCategoryFirst", "WtlDockCategorySecond", "WtlDockCategoryThird" };
    constexpr auto PanesKey = "WtlDockPanes";
}

void FrameLayout::LoadDocking() {
    this->ResetDocking();
    try {
        const api::Settings settings(MC_SETTINGS_APPLICATION);
        const std::array order { settings.GetInt(CategoryOrderKeys[0], 0),
            settings.GetInt(CategoryOrderKeys[1], 1), settings.GetInt(CategoryOrderKeys[2], 2) };
        const bool sourcesRight = settings.GetBool(SourcesRightKey);
        const bool playbackTop = settings.GetBool(PlaybackTopKey);
        const auto saved = settings.GetString(PanesKey);

        this->sourcesRight = sourcesRight;
        this->playbackTop = playbackTop;
        auto sorted = order;
        std::sort(sorted.begin(), sorted.end());
        if (sorted == std::array { 0, 1, 2 }) {
            this->categoryOrder = order;
        }
        this->tree.Reset(this->sourcesRight, this->categoryOrder);
        this->flexible = !saved.empty() && this->tree.Deserialize(Wide(saved));
    }
    catch (const api::Error&) {
        // Keep the stock layout if the settings provider is unavailable.
    }
}

bool FrameLayout::SaveDocking() const {
    try {
        api::Settings settings(MC_SETTINGS_APPLICATION);
        const auto panes = this->flexible ? Utf8(this->tree.Serialize()) : std::string {};
        settings.Write({
            api::Setting(SourcesRightKey, this->sourcesRight),
            api::Setting(PlaybackTopKey, this->playbackTop),
            api::Setting(CategoryOrderKeys[0], this->categoryOrder[0]),
            api::Setting(CategoryOrderKeys[1], this->categoryOrder[1]),
            api::Setting(CategoryOrderKeys[2], this->categoryOrder[2]),
            api::Setting(PanesKey, std::string_view(panes)),
        });
        return settings.Save() == MC_OK;
    }
    catch (const api::Error&) {
        return false;
    }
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
