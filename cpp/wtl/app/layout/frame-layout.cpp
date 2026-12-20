#include "frame-layout.h"
#include "shared/layout/display-scale.h"
#include "shared/layout/child-layout.h"
#include "app/library/category-browser.h"
#include "app/library/track-list.h"
#include "app/library/summary-bar.h"
#include "app/playback/playback-panel.h"
#include <windowsx.h>
#include <algorithm>
#include <cmath>
#include "shared/text/encoding.h"
#include <musikcore/settings.hpp>
#include "app/playback/transport-layout.h"

namespace {
    constexpr int MinimumSidebarWidth = 158;
    constexpr int MinimumBrowserHeight = 50;
    constexpr int MinimumTracksWidth = 350;
    constexpr int HeadingHeight = 17;
    constexpr int FrameInset = 3;
    constexpr int DividerOffset = 6;
    constexpr int MaximumDockZone = 96;

    int SidebarWidth(int requested, int width) {
        const int preferred = requested ? requested : width * 17 / 100;
        return std::clamp(preferred, MinimumSidebarWidth, std::max(MinimumSidebarWidth, width / 2));
    }

    int BrowserHeight(int requested, int height) {
        const int preferred = requested ? requested : height / 5;
        return std::clamp(preferred, MinimumBrowserHeight, std::max(MinimumBrowserHeight, height / 2));
    }
}

void FrameLayout::EndResize(HWND frame) {
    resizing = false;
    wtl::ChildLayout::FinishPreview(frame, previewBounds);
}

void FrameLayout::ArrangeFloatingPlayback(wtl::ChildLayout& layout, int header, HWND coverView, HWND visualizer,
    PlaybackPanel& transport, double coverReveal) {
    HWND host = layout.Parent();
    RECT bounds {};
    GetClientRect(host, &bounds);
    const RECT playback { 0, Logical(host, header), Logical(host, bounds.right), Logical(host, bounds.bottom) };
    auto move = [&](HWND child, int x, int y, int width, int height, bool visible = true) {
        int left = Pixels(host, x), top = Pixels(host, y);
        layout.Place(child, left, top, Pixels(host, x + std::max(0, width)) - left,
            Pixels(host, y + std::max(0, height)) - top, visible);
    };

    TransportLayout::Arrange(playback, coverView, visualizer, transport, coverReveal, move);
}

int FrameLayout::Pixels(HWND frame, int logical) const {
    return wtl::DisplayScale::For(frame, zoomPercent).Pixels(logical);
}

int FrameLayout::Logical(HWND frame, int pixels) const {
    return wtl::DisplayScale::For(frame, zoomPercent).Logical(pixels);
}

void FrameLayout::Arrange(wtl::ChildLayout& layout, const FrameControls& controls, CategoryBrowser& categories,
    TrackList& trackList, PlaybackPanel& transport, bool browseVisible, bool showGenres, double coverReveal) {
    if (flexible) {
        ArrangeDocked(layout, controls, categories, trackList, transport, browseVisible, showGenres, coverReveal);
        return;
    }

    CWindow frame(layout.Parent());
    RECT client {};
    frame.GetClientRect(&client);
    auto Scale = [&](int v) {
        return Pixels(frame, v);
    };

    int width = Logical(frame, client.right);
    int height = Logical(frame, client.bottom) - ToolbarHeight;
    const int contentTop = LibraryTop();
    int side = SidebarWidth(sideWidth, width);
    sidebarEdge = Scale(sourcesRight ? width - side - DividerOffset : side + DividerOffset);
    const int sourceX = sourcesRight ? width - side - 2 : 4;
    auto move = [&](HWND child, int x, int y, int w, int h, bool visible = true) {
        layout.Place(child, Scale(x), Scale(y + contentTop), Scale(std::max(0, w)), Scale(std::max(0, h)), visible);
    };

    const int bottom = height - ReservedPlaybackHeight();
    move(controls.sourcePane, sourceX, 3, side - 2, bottom - 3);
    int x = sourcesRight ? 4 : side + 10;
    int area = std::max(0, width - side - 14);
    int left = area / (showGenres ? 3 : 2);
    int pane = BrowserHeight(categoryHeight, height);
    categoryEdge = Scale(contentTop + pane + DividerOffset);
    HWND headings[] { categories.genreHeading, categories.artistHeading, categories.albumHeading };
    HWND lists[] { categories.genres, categories.artists, categories.albums };
    int slot = 0;

    for (int category : categoryOrder) {
        if (!showGenres && category == 0) {
            for (HWND child : { headings[category], lists[category] }) {
                if (::GetWindowLongPtrW(child, GWL_STYLE) & WS_VISIBLE) {
                    layout.Place(child, 0, 0, 0, 0, false);
                }
            }

            continue;
        }

        int start = x + slot * left;
        int paneWidth = slot == (showGenres ? 2 : 1) ? x + area - start : left - 2;
        move(headings[category], start, 3, paneWidth, HeadingHeight, browseVisible);
        move(lists[category], start, 20, paneWidth, pane - HeadingHeight, browseVisible);
        ++slot;
    }

    pane = browseVisible ? pane : 0;
    move(controls.status, x, pane + 10, area, 26);
    move(trackList.control, x, pane + 37, area, bottom - pane - 39);
    if (!playbackFloating) {
        ArrangeFixedPlayback(layout, controls, transport, coverReveal);
    }

    layout.Apply(resizing ? &previewBounds : nullptr);

    if (!resizing) {
        trackList.FitColumns(std::max(Scale(MinimumTracksWidth),
            Scale(area) - GetSystemMetricsForDpi(SM_CXVSCROLL, GetDpiForWindow(frame)) - Scale(4)));
    }

    for (auto* list : { &categories.artists, &categories.albums, &categories.genres }) {
        FitCategoryColumn(*list);
    }
}

void FrameLayout::FitCategoryColumn(HWND list) const {
    // Reserve space for the scrollbar before the first async page arrives.
    RECT bounds {};
    GetWindowRect(list, &bounds);
    const int scrollbar = GetSystemMetricsForDpi(SM_CXVSCROLL, GetDpiForWindow(list));
    const int width = std::max(0L, bounds.right - bounds.left - scrollbar - Pixels(list, 4));

    if (ListView_GetColumnWidth(list, 0) != width) {
        ListView_SetColumnWidth(list, 0, width);
    }
}

void FrameLayout::ArrangeFixedPlayback(
    wtl::ChildLayout& layout, const FrameControls& controls, PlaybackPanel& transport, double coverReveal) const {
    HWND frame = layout.Parent();
    RECT client {};
    GetClientRect(frame, &client);
    const int width = Logical(frame, client.right);
    const int top = playbackTop ? ToolbarHeight : Logical(frame, client.bottom) - PlaybackHeight;
    const int side = SidebarWidth(sideWidth, width);
    auto scale = [&](int value) {
        return Pixels(frame, value);
    };

    auto iconRow = [&](std::initializer_list<HWND> buttons, int offset) {
        const int count = static_cast<int>(buttons.size());
        const int spacing = scale(TransportLayout::ButtonGap);
        const int left = scale(4);
        const int usable = scale(side - 2) - (count - 1) * spacing;
        int index = 0;

        for (HWND button : buttons) {
            const int start = usable * index / count;
            const int end = usable * (index + 1) / count;
            layout.Place(button, left + start + index * spacing, scale(top + offset), end - start,
                scale(TransportLayout::ButtonHeight));
            ++index;
        }
    };

    constexpr int firstRow = (PlaybackHeight - 2 * TransportLayout::ButtonHeight - TransportLayout::ButtonGap) / 2;
    constexpr int secondRow = firstRow + TransportLayout::ButtonHeight + TransportLayout::ButtonGap;
    iconRow({ transport.shuffle, transport.repeat, transport.mute, controls.visualizer }, firstRow);
    iconRow({ transport.previous, transport.playPause, transport.stop, transport.next }, secondRow);

    auto move = [&](HWND child, int x, int y, int w, int h, bool visible = true) {
        layout.Place(child, scale(x), scale(y), scale(std::max(0, w)), scale(std::max(0, h)), visible);
    };
    TransportLayout::PlaceDetails(side + 10, top, width - 5, controls.coverView, transport, coverReveal, move);
}

void FrameLayout::ArrangeDisconnected(wtl::ChildLayout& layout, const FrameControls& controls, PlaybackPanel& transport,
    double coverReveal, const ConnectionMessage& message) {
    // The empty view is temporary. Leave the user's dock tree and splitter
    // extents untouched so a reconnect restores the exact previous layout.
    const HWND frame = layout.Parent();
    RECT body {};
    GetClientRect(frame, &body);
    body.top = Pixels(frame, ToolbarHeight);

    if (!playbackFloating) {
        const int width = Logical(frame, body.right);
        const int height = Logical(frame, body.bottom);
        const int top = playbackTop ? ToolbarHeight : height - PlaybackHeight;
        if (flexible) {
            const RECT strip { 0, top, width, top + PlaybackHeight };
            auto move = [&](HWND child, int x, int y, int w, int h, bool visible = true) {
                const int left = Pixels(frame, x);
                const int upper = Pixels(frame, y);
                layout.Place(child, left, upper, Pixels(frame, x + std::max(0, w)) - left,
                    Pixels(frame, y + std::max(0, h)) - upper, visible);
            };

            TransportLayout::Arrange(strip, controls.coverView, controls.visualizer, transport, coverReveal, move);
        }
        else {
            ArrangeFixedPlayback(layout, controls, transport, coverReveal);
        }

        if (playbackTop) {
            body.top = Pixels(frame, top + PlaybackHeight);
        }
        else {
            body.bottom = Pixels(frame, top);
        }
    }

    // Keep the text centered between the toolbar and transport, independent
    // of the button's visibility or the number of wrapped detail lines.
    constexpr int HorizontalInset = 24;
    constexpr int ButtonHeight = 28;
    constexpr int ButtonWidth = 104;
    constexpr int ButtonGap = 14;
    const int inset = Pixels(frame, HorizontalInset);
    const int width = std::max(1L, body.right - 2 * inset);
    const int gap = Pixels(frame, ButtonGap);
    const int buttonHeight = Pixels(frame, ButtonHeight);
    const int buttonWidth = Pixels(frame, ButtonWidth);
    const int room = std::max(0L, body.bottom - body.top - 2 * (gap + buttonHeight));
    const int height = std::min(room, message.Height(controls.status, width));
    const int y = body.top + (body.bottom - body.top - height) / 2;
    layout.Place(controls.status, inset, y, width, height, true);
    layout.Place(controls.reconnect, (body.right - buttonWidth) / 2, y + height + gap, buttonWidth, buttonHeight,
        !message.connecting);
    layout.Apply(resizing ? &previewBounds : nullptr);
}

void FrameLayout::PrepareDocking(CWindow frame, bool showGenres, bool browseVisible) {
    if (!this->flexible) {
        RECT client {};
        frame.GetClientRect(&client);
        const int width = this->Logical(frame, client.right);
        const int height = this->Logical(frame, client.bottom) - ToolbarHeight;
        const int source = SidebarWidth(sideWidth, width) - 2;
        const int category = BrowserHeight(categoryHeight, height);
        this->tree.Reset(this->sourcesRight, this->categoryOrder, { source, category });
    }

    this->ArrangeDockTree(this->tree, frame, showGenres, browseVisible);
}

void FrameLayout::ArrangeDockTree(DockTree& layout, CWindow frame, bool showGenres, bool browseVisible) const {
    RECT client {};
    frame.GetClientRect(&client);
    int width = Logical(frame, client.right);
    int height = Logical(frame, client.bottom);
    const int top = LibraryTop() + FrameInset;
    const int bottom = LibraryBottomInset() + FrameInset;
    constexpr int side = 4;

    layout.Arrange(
        { side, top, std::max(side, width - side), std::max(FrameInset, height - bottom) }, showGenres, browseVisible);
}

void FrameLayout::ArrangeDocked(wtl::ChildLayout& layout, const FrameControls& controls, CategoryBrowser& categories,
    TrackList& trackList, PlaybackPanel& transport, bool browseVisible, bool showGenres, double coverReveal) {
    CWindow frame(layout.Parent());
    PrepareDocking(frame, showGenres, browseVisible);
    auto scale = [&](int v) {
        return Pixels(frame, v);
    };

    auto move = [&](HWND child, int x, int y, int w, int h, bool visible = true) {
        int left = scale(x), top = scale(y);
        layout.Place(child, left, top, scale(x + std::max(0, w)) - left, scale(y + std::max(0, h)) - top, visible);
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
        move(headings[i], r.left, r.top, w, std::min(HeadingHeight, h), visible);
        move(lists[i], r.left, r.top + HeadingHeight, w, h - HeadingHeight, visible);
    }

    auto tracks = tree.Bounds(DockItem::Tracks);
    int trackWidth = std::max(0L, tracks.right - tracks.left), trackHeight = std::max(0L, tracks.bottom - tracks.top);
    move(controls.status, tracks.left, tracks.top, trackWidth, 26);
    move(trackList.control, tracks.left, tracks.top + 28, trackWidth, trackHeight - 28);
    auto equalizer = tree.Bounds(DockItem::Equalizer);
    bool eqVisible = !IsRectEmpty(&equalizer);
    int eqWidth = std::max(0L, equalizer.right - equalizer.left),
        eqHeight = std::max(0L, equalizer.bottom - equalizer.top);
    move(controls.equalizerHeading, equalizer.left, equalizer.top, eqWidth, std::min(HeadingHeight, eqHeight),
        eqVisible);
    move(controls.equalizer, equalizer.left, equalizer.top + HeadingHeight, eqWidth, eqHeight - HeadingHeight,
        eqVisible);

    // Apply all pane moves before measuring list columns. Fitting every track
    // column during the drag would trigger another full list repaint per move.
    auto finish = [&] {
        layout.Apply(resizing ? &previewBounds : nullptr);

        for (int i = 0; i < 3; ++i) {
            RECT r = tree.Bounds(items[i]);

            if (IsRectEmpty(&r) || GetParent(lists[i]) != frame.m_hWnd) {
                continue;
            }

            FitCategoryColumn(lists[i]);
        }

        if (!resizing) {
            trackList.FitColumns(std::max(scale(MinimumTracksWidth),
                scale(trackWidth) - GetSystemMetricsForDpi(SM_CXVSCROLL, GetDpiForWindow(frame)) - scale(4)));
        }
    };

    if (playbackFloating) {
        finish();
        return;
    }

    RECT client {};
    frame.GetClientRect(&client);
    int width = Logical(frame, client.right), height = Logical(frame, client.bottom);
    const int top = playbackTop ? ToolbarHeight : height - PlaybackHeight;
    const RECT playback { 0, top, width, top + PlaybackHeight };
    TransportLayout::Arrange(playback, controls.coverView, controls.visualizer, transport, coverReveal, move);
    finish();
}

Divider FrameLayout::DividerAt(CWindow frame, POINT p, bool browseVisible) const {
    auto Scale = [&](int v) {
        return Pixels(frame, v);
    };

    RECT bounds {};
    frame.GetClientRect(&bounds);

    if (p.y < Scale(LibraryTop()) || p.y >= bounds.bottom - Scale(LibraryBottomInset())) {
        return Divider::None;
    }

    if (std::abs(p.x - sidebarEdge) <= Scale(4)) {
        return Divider::Sidebar;
    }

    if ((sourcesRight ? p.x < sidebarEdge : p.x > sidebarEdge) && browseVisible &&
        std::abs(p.y - categoryEdge) <= Scale(3))
    {
        return Divider::Categories;
    }

    return Divider::None;
}

int FrameLayout::Preview(
    CWindow frame, CWindow dividerGuide, Divider draggingDivider, LPARAM pointer, bool showGuide) const {
    RECT bounds {};
    frame.GetClientRect(&bounds);
    auto Scale = [&](int v) {
        return Pixels(frame, v);
    };

    auto logical = [&](int pixels) {
        return Logical(frame, pixels);
    };

    int thickness = std::max(1, Scale(2));

    if (draggingDivider == Divider::Sidebar) {
        int mouseX = GET_X_LPARAM(pointer);
        int width = std::clamp(logical(sourcesRight ? bounds.right - mouseX : mouseX) - DividerOffset,
            MinimumSidebarWidth, std::max(MinimumSidebarWidth, logical(bounds.right) / 2));

        if (showGuide) {
            dividerGuide.SetWindowPos(HWND_TOP,
                (sourcesRight ? bounds.right - Scale(width + DividerOffset) : Scale(width + DividerOffset)) -
                    thickness / 2,
                Scale(LibraryTop() + FrameInset), thickness,
                std::max(0, int(bounds.bottom) - Scale(ToolbarHeight + ReservedPlaybackHeight() + FrameInset)),
                SWP_NOACTIVATE | SWP_SHOWWINDOW);
        }

        return width;
    }

    int height = std::clamp(logical(GET_Y_LPARAM(pointer)) - (LibraryTop() + DividerOffset), MinimumBrowserHeight,
        std::max(MinimumBrowserHeight, logical(bounds.bottom) / 2));
    int left = sourcesRight ? Scale(4) : sidebarEdge + Scale(4);
    int right = sourcesRight ? sidebarEdge - Scale(4) : int(bounds.right) - Scale(4);

    if (showGuide) {
        dividerGuide.SetWindowPos(HWND_TOP, left, Scale(height + (LibraryTop() + DividerOffset)) - thickness / 2,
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
    constexpr auto CategoryOrderKeys =
        std::array { "WtlDockCategoryFirst", "WtlDockCategorySecond", "WtlDockCategoryThird" };
    constexpr auto PanesKey = "WtlDockPanes";
}

void FrameLayout::LoadDocking() {
    this->ResetDocking();

    try {
        const api::Settings settings(MC_SETTINGS_APPLICATION);
        const std::array order { settings.GetInt(CategoryOrderKeys[0], 0), settings.GetInt(CategoryOrderKeys[1], 1),
            settings.GetInt(CategoryOrderKeys[2], 2) };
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
        this->flexible = !saved.empty() && this->tree.Restore(wtl::Wide(saved), this->playbackTop);
    }
    catch (const api::Error&) {
        // Keep the stock layout if the settings provider is unavailable.
    }
}

bool FrameLayout::SaveDocking() const {
    try {
        api::Settings settings(MC_SETTINGS_APPLICATION);
        const auto panes = this->flexible ? wtl::Utf8(this->tree.Serialize()) : std::string {};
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
    const int zone = std::min(extent / 3, Pixels(frame, MaximumDockZone));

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
