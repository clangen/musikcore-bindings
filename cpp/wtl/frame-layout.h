#pragma once
#include "wtl-controls.h"
#include <optional>
#include <array>

enum class DockPane { None, Sources, Playback };

class TrackList;
class CategoryBrowser;
class PlaybackPanel;

struct FrameControls {
    HWND settingsButton, eqButton, visualsButton, localChoice, remoteChoice;
    HWND search, sidebar, newPlaylist, status, coverView;
};

class FrameLayout {
public:
    static constexpr UINT ResizeTimer = 5;
    void BeginResize() { resizing = true; }
    void EndResize(CWindow frame);
    bool DeferResize(CWindow frame);
    void FinishDeferredResize(CWindow frame);
    void LoadDocking();
    bool SaveDocking() const;
    std::optional<bool> DockTarget(CWindow frame, CWindow guide, DockPane pane, POINT point) const;
    int Pixels(HWND frame, int logical) const;
    int Logical(HWND frame, int pixels) const;
    void Arrange(CWindow frame, const FrameControls& controls, CategoryBrowser& categories, TrackList& trackList,
        PlaybackPanel& transport, bool browseVisible, bool showGenres, bool hasCover);
    int DividerAt(CWindow frame, POINT point, bool browseVisible) const;
    int Preview(CWindow frame, CWindow guide, int divider, LPARAM pointer, bool showGuide = true) const;
    int zoomPercent = 100, sideWidth = 0, categoryHeight = 0;
    bool sourcesRight = false, playbackTop = false;
    std::array<int, 3> categoryOrder { 0, 1, 2 };

private:
    bool resizing = false, layoutQueued = false;
    int sidebarEdge = 0, categoryEdge = 0;
};
