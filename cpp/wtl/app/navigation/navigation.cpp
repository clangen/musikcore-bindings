#include "navigation.h"
#include "shared/text/encoding.h"
#include "app/settings/localization.h"
#include <algorithm>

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
    if (showQueue) {
        return 2;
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

    return 1;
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
    int searchLength = search.GetWindowTextLength();
    std::wstring searchText(searchLength + 1, L'\0');
    search.GetWindowText(searchText.data(), searchLength + 1);
    searchText.resize(searchLength);
    add(searchText.empty() ? Localize(L"search_prompt") : Localize(L"active_search_prefix") + searchText, {});
    add(Localize(L"browse_by_source"), { -1, -1, true });
    auto selectedSource = SelectedSource();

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
            for (size_t j = 0; j < playlists.size(); ++j) {
                if (playlists[j].sourceId == selectedSource) {
                    add(L"  " + wtl::Wide(playlists[j].name), { -1, (int) j, false });
                }
            }
        }
    }

    globalPlaylistRow = static_cast<int>(nextRows.size());
    add(Localize(L"playlists"), { -1, -1, true });

    for (size_t i = 0; i < playlists.size(); ++i) {
        if (!selectedSource || !playlists[i].sourceId) {
            add(wtl::Wide(playlists[i].name), { -1, (int) i, false });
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

    while (sidebar.GetCount() > static_cast<int>(prefix + suffix)) {
        sidebar.DeleteString(static_cast<int>(prefix));
    }

    sidebarRows = std::move(nextRows);

    for (size_t i = prefix; i < labels.size() - suffix; ++i) {
        sidebar.InsertString(static_cast<int>(i), labels[i].c_str());
    }

    sidebar.SetCurSel(searchVisible && ::GetFocus() == search ? -1 : ActiveRow());

    if (top >= 0 && top < sidebar.GetCount()) {
        sidebar.SetTopIndex(top);
    }

    RECT changed {};
    sidebar.GetClientRect(&changed);
    RECT first {};

    if (sidebar.GetItemRect(static_cast<int>(prefix), &first) != LB_ERR) {
        changed.top = std::max(changed.top, first.top);
    }

    sidebar.InvalidateRect(&changed, FALSE);
}

std::optional<int32_t> Navigation::SelectedSource() const {
    const auto entry = selectedSources.find(sourceOwner);
    if (entry == selectedSources.end()) {
        return std::nullopt;
    }

    return entry->second;
}

void Navigation::SelectSource(std::optional<int32_t> source) {
    if (source) {
        selectedSources[sourceOwner] = *source;
    }
    else {
        selectedSources.erase(sourceOwner);
    }
}
