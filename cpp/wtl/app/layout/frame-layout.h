#pragma once
#include "shared/wtl-controls.h"
#include "dock-tree.h"
#include "shared/layout/child-layout.h"
#include <optional>
#include <array>

enum class Divider { None, Sidebar, Categories };

enum class DockPane { None, Sources, Playback };

class TrackList;

class CategoryBrowser;

class PlaybackPanel;
struct ConnectionMessage;

struct FrameControls {
    HWND sourcePane, status, reconnect, coverView, equalizer, equalizerHeading, visualizer;
};

class FrameLayout {
public:
    static constexpr int ToolbarHeight = 34;
    static constexpr int PlaybackHeight = 62;

    void BeginResize() { resizing = true; }
    void PrepareResize(HWND frame) {
        if (resizing) {
            wtl::ChildLayout::BeginPreview(frame, previewBounds);
        }
    }
    void EndResize(HWND frame);
    void LoadDocking();
    void ResetDocking();
    bool SaveDocking() const;
    std::optional<bool> DockTarget(CWindow frame, CWindow guide, DockPane pane, POINT point) const;
    int Pixels(HWND frame, int logical) const;
    int Logical(HWND frame, int pixels) const;
    void FitCategoryColumn(HWND list) const;
    void Arrange(wtl::ChildLayout& layout, const FrameControls& controls, CategoryBrowser& categories,
        TrackList& trackList, PlaybackPanel& transport, bool browseVisible, bool showGenres, double coverReveal);
    void ArrangeDisconnected(wtl::ChildLayout& layout, const FrameControls& controls, PlaybackPanel& transport,
        double coverReveal, const ConnectionMessage& message);
    void ArrangeFloatingPlayback(wtl::ChildLayout& layout, int header, HWND coverView, HWND visualizer,
        PlaybackPanel& transport, double coverReveal);
    void PrepareDocking(CWindow frame, bool showGenres, bool browseVisible);
    void ArrangeDockTree(DockTree& layout, CWindow frame, bool showGenres, bool browseVisible) const;
    void ArrangeDocked(wtl::ChildLayout& layout, const FrameControls& controls, CategoryBrowser& categories,
        TrackList& trackList, PlaybackPanel& transport, bool browseVisible, bool showGenres, double coverReveal);
    DockTree tree;
    bool flexible = false;
    bool playbackFloating = false;
    Divider DividerAt(CWindow frame, POINT point, bool browseVisible) const;
    int Preview(CWindow frame, CWindow guide, Divider divider, LPARAM pointer, bool showGuide = true) const;
    int zoomPercent = 100, sideWidth = 0, categoryHeight = 0;
    bool sourcesRight = false, playbackTop = false;
    std::array<int, 3> categoryOrder { 0, 1, 2 };

private:
    int ReservedPlaybackHeight() const { return playbackFloating ? 0 : PlaybackHeight; }
    int LibraryTop() const { return ToolbarHeight + (playbackTop ? ReservedPlaybackHeight() : 0); }
    int LibraryBottomInset() const { return playbackTop ? 0 : ReservedPlaybackHeight(); }

    void ArrangeFixedPlayback(
        wtl::ChildLayout& layout, const FrameControls& controls, PlaybackPanel& transport, double coverReveal) const;
    bool resizing = false;
    RECT previewBounds {};
    int sidebarEdge = 0, categoryEdge = 0;
};
