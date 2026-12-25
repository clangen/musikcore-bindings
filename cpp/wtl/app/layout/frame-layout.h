#pragma once
#include "shared/wtl-controls.h"
#include "dock-tree.h"
#include "shared/layout/child-layout.h"
#include "shared/layout/docking.h"
#include <optional>
#include <array>

enum class Divider { None, Sidebar, Categories };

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
    static constexpr int HeadingHeight = 17;
    static constexpr int ListTextInset = 4;

    void LoadDocking();
    void ResetDocking();
    bool SaveDocking(bool includePanes) const;
    wtl::DockBar TabBar(HWND frame) const;
    wtl::DockBar PlaybackBar(HWND frame) const;
    int Pixels(HWND frame, int logical) const;
    int Logical(HWND frame, int pixels) const;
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
    int DividerExtent(CWindow frame, Divider divider, LPARAM pointer) const;
    int zoomPercent = 100, sideWidth = 0, categoryHeight = 0;
    bool sourcesRight = false, playbackTop = false, tabsBottom = false;
    std::array<int, 3> categoryOrder { 0, 1, 2 };

private:
    int ReservedPlaybackHeight() const { return playbackFloating ? 0 : PlaybackHeight; }
    // The tab strip always occupies the outside edge. Playback goes inside it.
    int TopInset() const { return tabsBottom ? 0 : ToolbarHeight; }
    int BottomInset() const { return tabsBottom ? ToolbarHeight : 0; }
    int LibraryTop() const { return TopInset() + (playbackTop ? ReservedPlaybackHeight() : 0); }
    int LibraryBottomInset() const { return BottomInset() + (playbackTop ? 0 : ReservedPlaybackHeight()); }
    int PlaybackY(int height) const { return playbackTop ? TopInset() : height - BottomInset() - PlaybackHeight; }

    void ArrangeFixedPlayback(
        wtl::ChildLayout& layout, const FrameControls& controls, PlaybackPanel& transport, double coverReveal) const;
    int sidebarEdge = 0, categoryEdge = 0;
};
