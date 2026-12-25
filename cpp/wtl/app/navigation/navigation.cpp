#include "navigation.h"
#include "shared/text/encoding.h"
#include "app/settings/localization.h"
#include <algorithm>
#include <shlwapi.h>

bool Navigation::IsSidebarHeading(int row) const {
    return row >= 0 && size_t(row) < sidebarRows.size() && sidebarRows[row].heading;
}

int Navigation::PlaylistIndex(int row) const {
    if (row < 0 || size_t(row) >= sidebarRows.size() || !sidebarRows[row].playlistId) {
        return -1;
    }

    auto found = std::find_if(playlists.begin(), playlists.end(), [&](const auto& playlist) {
        return playlist.id == sidebarRows[row].playlistId;
    });

    return found == playlists.end() ? -1 : static_cast<int>(found - playlists.begin());
}

bool Navigation::CanAddPlaylist(int row) const {
    if (!writable) {
        return false;
    }

    if (row == globalPlaylistRow) {
        return true;
    }

    if (row < 0 || size_t(row) >= sidebarRows.size() || sidebarRows[row].source < 0) {
        return false;
    }

    auto selected = SelectedSource();

    return selected && sourceEntries[sidebarRows[row].source].first == *selected;
}

bool Navigation::CanEditSmartPlaylists() const {
    return writable && smartPlaylists;
}

const musik::core::api::PlaylistEntry* Navigation::FindPlaylist(int64_t id) const {
    auto entry = std::find_if(playlists.begin(), playlists.end(), [id](const auto& item) {
        return item.id == id;
    });

    return entry == playlists.end() ? nullptr : &*entry;
}

bool Navigation::CanEditPlaylistRows() const {
    auto entry = FindPlaylist(selectedPlaylist);
    return writable && entry && entry->kind == MC_PLAYLIST_MANUAL;
}

int Navigation::ActiveRow() const {
    if (searchVisible) {
        return -1;
    }

    if (showQueue) {
        return NowPlayingRow;
    }

    for (size_t i = 0; i < sidebarRows.size(); ++i) {
        int playlist = PlaylistIndex(static_cast<int>(i));

        if (playlist >= 0 && selectedPlaylist == playlists[playlist].id) {
            return (int) i;
        }
    }

    auto source = SelectedSource();

    for (size_t i = 0; i < sidebarRows.size(); ++i) {
        int index = sidebarRows[i].source;

        if (index >= 0 && source == sourceEntries[index].first) {
            return (int) i;
        }
    }

    // A source-specific search keeps its source selected. A library-wide
    // search takes the place of All tracks until the filter is cleared.
    return search.IsWindow() && search.GetWindowTextLength() ? SearchRow : 1;
}

std::wstring Navigation::SearchText() const {
    const int length = search.GetWindowTextLength();
    std::wstring text(length + 1, L'\0');
    text.resize(search.GetWindowText(text.data(), length + 1));
    return text;
}

bool Navigation::BrowseVisible() const {
    if (showQueue || selectedPlaylist) {
        return false;
    }

    auto selected = SelectedSource();

    for (auto& entry : sourceEntries) {
        if (selected == entry.first && (entry.second == L"Audio CDs" || entry.second == L"Audio CD")) {
            return false;
        }
    }

    return true;
}

void Navigation::Rebuild() {
    if (playlistEditor) {
        return;
    }

    int top = sidebar.GetTopIndex();
    std::vector<SidebarRow> nextRows;
    std::vector<std::wstring> labels;
    auto add = [&](const std::wstring& label, SidebarRow row) {
        if (row.playlist >= 0 && size_t(row.playlist) < playlists.size()) {
            row.playlistId = playlists[row.playlist].id;
        }

        nextRows.push_back(row);
        labels.push_back(label);
    };

    add(Localize(L"library"), { -1, -1, true });
    add(Localize(L"all_tracks"), {});
    add(Localize(L"now_playing"), {});
    const auto searchText = SearchText();
    add(searchText.empty() ? Localize(L"search_prompt") : Localize(L"active_search_prefix") + searchText, {});
    add(Localize(L"browse_by_source"), { -1, -1, true });
    auto selectedSource = SelectedSource();

    // Sort display labels once, keeping the original indices for selection,
    // drag targets and context menus. Cached and freshly loaded rows use
    // the same order, including when a rename moves the selected playlist.
    struct PlaylistLabel {
        int index;
        std::wstring name;
    };
    std::vector<PlaylistLabel> ordered;
    ordered.reserve(playlists.size());

    for (size_t i = 0; i < playlists.size(); ++i) {
        ordered.push_back({ static_cast<int>(i), wtl::Wide(playlists[i].name) });
    }

    std::sort(ordered.begin(), ordered.end(), [&](const PlaylistLabel& a, const PlaylistLabel& b) {
        const auto& left = playlists[a.index];
        const auto& right = playlists[b.index];

        if (left.kind != right.kind) {
            return left.kind == MC_PLAYLIST_SMART;
        }

        const int comparison = StrCmpLogicalW(a.name.c_str(), b.name.c_str());
        return comparison == 0 ? left.id < right.id : comparison < 0;
    });

    for (size_t i = 0; i < sourceEntries.size(); ++i) {
        const auto& sourceLabel = sourceEntries[i].second;
        const wchar_t* sourceKey = sourceLabel == L"Music files" ? L"music_files"
            : sourceLabel == L"Audio CDs"                        ? L"audio_cds"
            : sourceLabel == L"Audio CD"                         ? L"audio_cd"
            : sourceLabel == L"Tracker modules"                  ? L"tracker_modules"
            : sourceLabel == L"Game music"                       ? L"game_music"
                                                                 : nullptr;
        add(sourceKey ? Localize(sourceKey) : sourceLabel, { (int) i, -1, false });

        if (selectedSource && *selectedSource == sourceEntries[i].first) {
            for (const auto& item : ordered) {
                if (playlists[item.index].sourceId == selectedSource) {
                    add(L"  " + item.name, { -1, item.index, false });
                }
            }
        }
    }

    globalPlaylistRow = static_cast<int>(nextRows.size());
    add(Localize(L"playlists"), { -1, -1, true });

    for (const auto& item : ordered) {
        if (!selectedSource || !playlists[item.index].sourceId) {
            add(item.name, { -1, item.index, false });
        }
    }

    // Keep unchanged rows in the list box so a partial refresh preserves
    // the scroll position and the current selection.
    auto matches = [&](size_t oldIndex, size_t newIndex) {
        if (oldIndex >= sidebarRows.size() || newIndex >= nextRows.size()) {
            return false;
        }

        const auto& before = sidebarRows[oldIndex];
        const auto& after = nextRows[newIndex];
        int length = sidebar.GetTextLen(static_cast<int>(oldIndex));

        if (length < 0) {
            return false;
        }

        std::wstring text(length + 1, L'\0');
        sidebar.GetText(static_cast<int>(oldIndex), text.data());
        text.resize(length);

        return before.source == after.source && before.playlistId == after.playlistId &&
            before.heading == after.heading && text == labels[newIndex];
    };

    size_t prefix = 0;

    while (prefix < sidebarRows.size() && prefix < nextRows.size() && matches(prefix, prefix)) {
        ++prefix;
    }

    size_t suffix = 0;

    while (suffix < sidebarRows.size() - prefix && suffix < nextRows.size() - prefix &&
        matches(sidebarRows.size() - suffix - 1, nextRows.size() - suffix - 1))
    {
        ++suffix;
    }

    bool unchanged = prefix == sidebarRows.size() && prefix == nextRows.size();
    /* A failed or partially constructed list must be rebuilt from the actual control state. */
    if (sidebar.GetCount() != static_cast<int>(sidebarRows.size())) {
        prefix = suffix = 0;
        unchanged = false;
    }

    if (unchanged) {
        sidebarRows = std::move(nextRows);
        int active = ActiveRow();

        if (sidebar.GetCurSel() != active) {
            sidebar.SetCurSel(active);
        }

        return;
    }

    hoverSidebarRow = hoverAddRow = pressedAddRow = dropPlaylistRow = -1;

    // The list box can draw synchronously after each deletion. Paint once
    // when the new tab's rows, selection and scroll position agree.
    const bool redraw = (sidebar.GetStyle() & WS_VISIBLE) != 0;
    if (redraw) {
        sidebar.SetRedraw(FALSE);
    }

    while (sidebar.GetCount() > static_cast<int>(prefix + suffix)) {
        sidebar.DeleteString(static_cast<int>(prefix));
    }

    sidebarRows = std::move(nextRows);

    for (size_t i = prefix; i < labels.size() - suffix; ++i) {
        sidebar.InsertString(static_cast<int>(i), labels[i].c_str());
    }

    sidebar.SetCurSel(ActiveRow());

    if (top >= 0 && top < sidebar.GetCount()) {
        sidebar.SetTopIndex(top);
    }

    if (redraw) {
        sidebar.SetRedraw(TRUE);
        sidebar.RedrawWindow(nullptr, nullptr, RDW_INVALIDATE | RDW_FRAME | RDW_NOERASE);
    }
}

void Navigation::RememberTabView() {
    if (showQueue) {
        tabView = TabView::NowPlaying;
    }
    else {
        tabView = selectedPlaylist || SelectedSource() ? TabView::LibrarySpecific : TabView::AllTracks;
    }
}

void Navigation::RestoreTabView(int64_t playlist) {
    // Only the two built-in rows can follow the user to another library.
    showQueue = tabView == TabView::NowPlaying;
    selectedPlaylist = tabView == TabView::LibrarySpecific ? playlist : 0;
    if (tabView == TabView::AllTracks) {
        SelectSource(std::nullopt);
    }
}

std::optional<int32_t> Navigation::SelectedSource() const {
    const auto entry = selectedSources.find(sourceOwner);
    if (entry == selectedSources.end()) {
        return std::nullopt;
    }

    return entry->second;
}

void Navigation::SelectSource(std::optional<int32_t> source) {
    if (source == SelectedSource()) {
        return;
    }

    if (source) {
        selectedSources[sourceOwner] = *source;
    }
    else {
        selectedSources.erase(sourceOwner);
    }

    // The list box can paint the selection before it tells us the source
    // changed. Move the + button even when every row label stays the same.
    if (sidebar.IsWindow()) {
        sidebar.Invalidate(FALSE);
    }
}
