#pragma once
#include "shared/wtl-controls.h"
#include "app/settings/server.h"
#include <musikcore/musikcore.hpp>
#include <optional>
#include <vector>
#include <unordered_map>

struct SidebarRow {
    int source = -1;
    int playlist = -1;
    bool heading = false;
    int64_t playlistId = 0;
};

// Sidebar positions change as sources and playlists arrive. Keep the selected
// IDs here so a row can be resolved against the current library snapshot.
class Navigation {
public:
    static constexpr int NowPlayingRow = 2;
    bool IsSidebarHeading(int row) const;
    int PlaylistIndex(int row) const;
    bool CanAddPlaylist(int row) const;
    bool CanEditSmartPlaylists() const;
    bool CanEditPlaylistRows() const;
    const musik::core::api::PlaylistEntry* FindPlaylist(int64_t id) const;
    int ActiveRow() const;
    bool BrowseVisible() const;
    std::wstring SearchText() const;
    void Rebuild();

    std::optional<int32_t> SelectedSource() const;
    void SelectSource(std::optional<int32_t> source);

    void Browse(ServerId id) { sourceOwner = id; }
    void RememberTabView();
    void RestoreTabView(int64_t playlist);
    ServerId BrowsedLibrary() const { return sourceOwner; }
    bool BrowsingRemote() const { return sourceOwner != LocalLibrary; }
    void ForgetSource(ServerId id) { selectedSources.erase(id); }

    bool writable = false;
    bool smartPlaylists = false;
    bool showQueue = false;
    int64_t selectedPlaylist = 0;
    std::vector<musik::core::api::PlaylistEntry> playlists;
    std::vector<std::pair<int32_t, std::wstring>> sourceEntries;
    std::vector<SidebarRow> sidebarRows;
    int globalPlaylistRow = -1;

    CEdit search;
    CListBox sidebar;
    int dropPlaylistRow = -1;
    int hoverSidebarRow = -1, hoverAddRow = -1, pressedAddRow = -1;
    bool sidebarPrinting = false;
    bool sidebarSizing = false;
    HWND playlistEditor = nullptr;
    bool searchVisible = false;
    int playlistEditRow = -1;
    int64_t playlistEditTarget = 0;
    std::optional<int32_t> playlistEditSource;

private:
    enum class TabView { AllTracks, NowPlaying, LibrarySpecific };
    TabView tabView = TabView::AllTracks;

    // Source IDs are scoped to a library. Two servers can both have source 1.
    ServerId sourceOwner = LocalLibrary;
    std::unordered_map<ServerId, int32_t> selectedSources;
};
