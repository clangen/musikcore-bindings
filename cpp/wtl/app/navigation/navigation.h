#pragma once
#include "shared/wtl-controls.h"
#include <musikcore/musikcore.hpp>
#include <optional>
#include <vector>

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
    bool IsSidebarHeading(int row) const;
    int PlaylistIndex(int row) const;
    bool CanAddPlaylist(int row) const;
    int ActiveRow() const;
    bool BrowseVisible() const;
    void Rebuild();

    std::optional<int32_t> SelectedSource() const;
    void SelectSource(std::optional<int32_t> source);

    bool browsingRemote = false;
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
    std::optional<int32_t> localSource;
    std::optional<int32_t> remoteSource;
};
