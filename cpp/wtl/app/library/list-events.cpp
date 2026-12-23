#include "app/main-window.h"
#include "track-placeholders.h"
#include "shared/layout/display-scale.h"
#include "shared/drawing/icon-cache.h"
#include <uxtheme.h>
#include <vsstyle.h>
#include <vssym32.h>

namespace {
    void InsetCell(RECT& cell, const wtl::DisplayScale& scale) {
        cell.left += scale.Pixels(4);
        cell.right -= scale.Pixels(3);
    }
}

void MainWindow::CreateLibraryControls() {
    reconnect.Create(m_hWnd, CWindow::rcDefault, Localize(L"reconnect").c_str(), WS_CHILD | WS_TABSTOP | BS_PUSHBUTTON,
        0, IDC_RECONNECT);
    navigation.search.Create(m_hWnd, CWindow::rcDefault, L"", WS_CHILD | ES_MULTILINE | ES_AUTOHSCROLL, 0, Search);
    navigation.search.SetParent(navigation.sidebar);
    SetWindowSubclass(navigation.search, SearchInput, 1, reinterpret_cast<DWORD_PTR>(this));
    sourcePane.SetControls(navigation.sidebar);
    PositionSearch();
    categories.artistHeading.Create(m_hWnd, CWindow::rcDefault, L"Artists",
        WS_CHILD | WS_VISIBLE | SS_LEFT | SS_CENTERIMAGE | SS_NOPREFIX | SS_NOTIFY);
    categories.albumHeading.Create(m_hWnd, CWindow::rcDefault, L"Albums",
        WS_CHILD | WS_VISIBLE | SS_LEFT | SS_CENTERIMAGE | SS_NOPREFIX | SS_NOTIFY);
    categories.artists.Create(m_hWnd, CWindow::rcDefault, nullptr,
        WS_CHILD | WS_VISIBLE | WS_BORDER | LVS_REPORT | LVS_OWNERDATA | LVS_NOCOLUMNHEADER | LVS_SHOWSELALWAYS, 0,
        Artists);
    categories.albums.Create(m_hWnd, CWindow::rcDefault, nullptr,
        WS_CHILD | WS_VISIBLE | WS_BORDER | LVS_REPORT | LVS_OWNERDATA | LVS_NOCOLUMNHEADER | LVS_SHOWSELALWAYS, 0,
        Albums);
    categories.artists.SetExtendedListViewStyle(LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_LABELTIP);
    categories.albums.SetExtendedListViewStyle(LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_LABELTIP);
    categories.genreHeading.Create(
        m_hWnd, CWindow::rcDefault, L"Genres", WS_CHILD | WS_VISIBLE | SS_CENTERIMAGE | SS_NOPREFIX | SS_NOTIFY);
    for (HWND heading :
        { categories.genreHeading.m_hWnd, categories.artistHeading.m_hWnd, categories.albumHeading.m_hWnd })
    {
        SetWindowSubclass(heading, CategoryDockInput, 1, reinterpret_cast<DWORD_PTR>(this));
    }

    categories.genres.Create(m_hWnd, CWindow::rcDefault, nullptr, categories.artists.GetStyle(), 0, Genres);
    categories.genres.SetExtendedListViewStyle(categories.artists.GetExtendedListViewStyle());

    for (HWND list : { categories.genres.m_hWnd, categories.artists.m_hWnd, categories.albums.m_hWnd }) {
        SetWindowSubclass(list, CategoryTyping, 1, reinterpret_cast<DWORD_PTR>(this));
    }

    constexpr int initialColumnWidth = 300;
    categories.genres.InsertColumn(0, L"Genre", LVCFMT_LEFT, initialColumnWidth / 2);
    categories.artists.InsertColumn(0, L"Artist", LVCFMT_LEFT, initialColumnWidth);
    categories.albums.InsertColumn(0, L"Album", LVCFMT_LEFT, initialColumnWidth);
    equalizerHeading.Create(
        m_hWnd, CWindow::rcDefault, L"Equalizer", WS_CHILD | SS_CENTERIMAGE | SS_NOPREFIX | SS_NOTIFY);
    SetWindowSubclass(equalizerHeading, CategoryDockInput, 1, reinterpret_cast<DWORD_PTR>(this));
    trackList.control.Create(m_hWnd, CWindow::rcDefault, nullptr,
        WS_CHILD | WS_VISIBLE | WS_BORDER | LVS_REPORT | LVS_OWNERDATA | LVS_SHOWSELALWAYS, 0, Tracks);
    trackList.control.SetExtendedListViewStyle(
        LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_LABELTIP | LVS_EX_HEADERDRAGDROP);
    trackList.InsertColumns();
    int columnOrder[] = { 0, 1, 3, 2, 4, 6, 5 };
    trackList.control.SetColumnOrderArray(7, columnOrder);
    trackList.libraryLabel = [this](size_t row) -> std::wstring {
        if (!trackList.window || row >= trackList.window->Result().Size()) {
            return {};
        }
        try {
            if (!trackList.window->Result().Id(row)) {
                // Restored local entries have no library handle until the server connects.
                return session.playback->Status().destination == MC_PLAYBACK_DESTINATION_LOCAL
                    ? Localize(L"track_library_offline")
                    : std::wstring {};
            }
            const auto trackLibrary = trackList.window->Result().Ref(row).GetLibrary();
            if (connections) {
                auto label = connections->ServerTitle(trackLibrary);
                if (!label.empty()) {
                    return label;
                }
            }
            const auto status = trackLibrary.GetStatus();
            if (status.kind == MC_LIBRARY_LOCAL) {
                return Localize(L"local");
            }
            return Localize(status.state == MC_LIBRARY_CONNECTED ? L"remote" : L"track_library_offline");
        }
        catch (const api::Error&) {
            return Localize(L"track_library_offline");
        }
    };
}

bool MainWindow::IsActiveTrack(int row) const {
    if (!transport.hasActiveTrack || !trackList.window || row < 0 || size_t(row) >= trackList.window->Result().Size()) {
        return false;
    }

    if (navigation.showQueue && visibleQueue) {
        return trackList.SourceRow(row) == visibleQueue->CurrentIndex();
    }

    return transport.playingId && trackList.window->Result().Id(trackList.SourceRow(row)) == transport.playingId;
}

bool MainWindow::IsUnavailable(int row, const std::optional<api::Track>& track) const {
    if (!navigation.showQueue || !trackList.window) {
        return false;
    }

    // A completed read with no fields means this queue entry couldn't be resolved.
    if (track && !track->Title().data() && !track->Artist().data() && !track->Album().data() && !track->Duration() &&
        !track->Value(MC_TRACK_FIELD_SOURCE_ID).data())
    {
        return true;
    }

    // Reconnecting replaces the page cache. Keep the offline tint while the
    // replacement page loads, even when the old metadata is still cached.
    const auto& tracks = trackList.window->Result();
    const auto index = trackList.SourceRow(row);
    try {
        if (!tracks.Id(index)) {
            // Server-controlled queues can include display-only tracks.
            return !track && session.playback->Status().destination == MC_PLAYBACK_DESTINATION_LOCAL;
        }
        return tracks.Ref(index).GetLibrary().GetStatus().state != MC_LIBRARY_CONNECTED;
    }
    catch (const api::Error&) {
        return true;
    }
}

LRESULT MainWindow::OnStripe(int, LPNMHDR hdr, BOOL&) {
    auto* draw = reinterpret_cast<NMLVCUSTOMDRAW*>(hdr);

    if (draw->nmcd.dwDrawStage == CDDS_PREPAINT) {
        return CDRF_NOTIFYITEMDRAW | CDRF_NOTIFYPOSTPAINT;
    }

    if (draw->nmcd.dwDrawStage == CDDS_POSTPAINT) {
        if (hdr->idFrom == Tracks) {
            trackList.PaintGutter(
                draw->nmcd.hdc, this->dropTrackRow, this->dropAfter, this->Scale(2), [this](int row, bool selected) {
                    return TrackList::RowColor(
                        row, IsActiveTrack(row), selected, IsUnavailable(row, trackList.DisplayRow(row)));
                });
        }
        else {
            PaintEmptyListArea(hdr->hwndFrom, draw->nmcd.hdc);
        }

        return CDRF_DODEFAULT;
    }

    if (draw->nmcd.dwDrawStage == CDDS_ITEMPREPAINT) {
        CListViewCtrl list(hdr->hwndFrom);
        int row = (int) draw->nmcd.dwItemSpec;
        RECT line {}, client {};

        if (!list.GetItemRect(row, &line, LVIR_BOUNDS)) {
            return CDRF_DODEFAULT;
        }

        list.GetClientRect(&client);
        line.left = 0;
        line.right = client.right;
        bool selected = (list.GetItemState(row, LVIS_SELECTED) & LVIS_SELECTED) != 0;
        bool playing = false;
        bool unavailable = false;
        std::optional<api::Track> track;

        if (hdr->idFrom == Tracks) {
            playing = IsActiveTrack(row);
            if (trackList.window) {
                track = trackList.DisplayRow(row);
                if (!track) {
                    RequestVisible();
                }
                unavailable = IsUnavailable(row, track);
                if (unavailable) {
                    track.reset();
                }
            }
        }
        else if (row > 0) {
            auto& name = hdr->idFrom == Artists ? transport.playingArtist
                : hdr->idFrom == Albums         ? transport.playingAlbum
                                                : transport.playingGenre;
            auto field = hdr->idFrom == Artists ? CategoryField::Artist
                : hdr->idFrom == Albums         ? CategoryField::Album
                                                : CategoryField::Genre;
            const auto* value = categories.Entry(field, row);
            playing = transport.hasActiveTrack && value && !name.empty() && value->value == name;
        }

        HDC dc = draw->nmcd.hdc;
        const auto& palette = wtl::Theme::Current();
        const auto bg = TrackList::RowColor(hdr->idFrom == Tracks ? row : 0, playing, selected, unavailable);
        SetDCBrushColor(dc, bg);
        FillRect(dc, &line, (HBRUSH) GetStockObject(DC_BRUSH));
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, playing ? palette.activeRowText : selected ? palette.selectionText : palette.foreground);
        const bool bold = playing || (hdr->idFrom != Tracks && row == 0);
        auto savedFont = SelectObject(dc, FontFor(list, bold));
        const auto scale = wtl::DisplayScale::For(list, frameLayout.zoomPercent);
        auto header = list.GetHeader();
        std::optional<TrackPlaceholders> placeholders;
        if (hdr->idFrom == Tracks && !track) {
            placeholders.emplace(row, scale);
        }

        for (int column = 0; column < header.GetItemCount(); ++column) {
            RECT cell {};
            header.GetItemRect(column, &cell);
            ::MapWindowPoints(header, list, (POINT*) &cell, 2);
            cell.top = line.top;
            cell.bottom = line.bottom;
            InsetCell(cell, scale);

            // Keep the library label visible while metadata is loading or offline.
            if (placeholders && column != TrackSortRows::LibraryColumn) {
                placeholders->Add(column, cell);
                continue;
            }

            if (track && column == RatingColumn) {
                const auto rating = track->Rating().value_or(0);
                const int width = this->RatingSlotPixels(cell.right - cell.left);

                for (int star = 0; star < 5 && width > 0; ++star) {
                    RECT slot { cell.left, cell.top, cell.left + width, cell.bottom };
                    DrawTextW(dc, star < rating ? L"\u2605" : L"\u00b7", 1, &slot,
                        DT_CENTER | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
                    cell.left += width;
                }

                continue;
            }

            wchar_t label[1024] {};

            if (hdr->idFrom == Tracks) {
                const auto text = trackList.CellText(row, column, track);
                wcsncpy_s(label, text.c_str(), _TRUNCATE);
            }
            else {
                NMLVDISPINFOW info {};
                info.hdr = *hdr;
                info.item.mask = LVIF_TEXT;
                info.item.iItem = row;
                info.item.iSubItem = column;
                info.item.pszText = label;
                info.item.cchTextMax = static_cast<int>(std::size(label));
                BOOL handled = FALSE;
                OnCategoryDisplayInfo(0, &info.hdr, handled);
            }

            const auto align = hdr->idFrom == Tracks && column == TrackSortRows::TimeColumn ? DT_RIGHT : DT_LEFT;
            DrawTextW(dc, label, -1, &cell, align | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
        }

        if (placeholders) {
            placeholders->Draw(dc);
        }

        if (selected && ::GetFocus() == list && list.GetItemState(row, LVIS_FOCUSED) &&
            !(list.SendMessage(WM_QUERYUISTATE) & UISF_HIDEFOCUS))
        {
            DrawFocusRect(dc, &line);
        }

        if (hdr->idFrom == Tracks && row == dropTrackRow) {
            RECT marker = line;

            if (dropAfter) {
                marker.top = marker.bottom - Scale(2);
            }
            else {
                marker.bottom = marker.top + Scale(2);
            }

            SetDCBrushColor(dc, wtl::Theme::Current().dropBorder);
            FillRect(dc, &marker, (HBRUSH) GetStockObject(DC_BRUSH));
        }

        SelectObject(dc, savedFont);

        return CDRF_SKIPDEFAULT;
    }

    return CDRF_DODEFAULT;
}

LRESULT MainWindow::OnCategoryDisplayInfo(int, LPNMHDR header, BOOL&) {
    auto* info = reinterpret_cast<NMLVDISPINFOW*>(header);

    if (!(info->item.mask & LVIF_TEXT) || info->item.iItem < 0) {
        return 0;
    }

    auto field = header->idFrom == Genres ? CategoryField::Genre
        : header->idFrom == Artists       ? CategoryField::Artist
                                          : CategoryField::Album;
    std::wstring label;

    if (info->item.iItem == 0) {
        label = Localize(header->idFrom == Genres ? L"all_genres"
                : header->idFrom == Artists       ? L"all_artists"
                                                  : L"all_albums");
    }
    else if (const auto* entry = categories.Entry(field, info->item.iItem)) {
        label = wtl::Wide(entry->value);

        if (label.find_first_not_of(L" \t\n\r\f\v") == std::wstring::npos) {
            label = Localize(L"unknown");
        }
    }
    else {
        label = L"...";
        RequestCategoryPages();
    }

    wcsncpy_s(info->item.pszText, info->item.cchTextMax, label.c_str(), _TRUNCATE);
    return 0;
}

LRESULT MainWindow::OnDisplayInfo(int, LPNMHDR header, BOOL&) {
    auto* info = reinterpret_cast<NMLVDISPINFOW*>(header);

    if (!(info->item.mask & LVIF_TEXT) || !trackList.window) {
        return 0;
    }

    const auto track = trackList.DisplayRow(info->item.iItem);
    // Keep the unavailable status readable by assistive technology.
    const auto text = info->item.iSubItem == 1 && IsUnavailable(info->item.iItem, track)
        ? Localize(L"track_unavailable")
        : trackList.CellText(info->item.iItem, info->item.iSubItem, track);
    wcsncpy_s(info->item.pszText, info->item.cchTextMax, text.c_str(), _TRUNCATE);

    if (!track) {
        RequestVisible();
    }

    return 0;
}

LRESULT MainWindow::OnCacheHint(int, LPNMHDR, BOOL&) {
    RequestVisible();
    return 0;
}

LRESULT MainWindow::OnCategoryCacheHint(int, LPNMHDR, BOOL&) {
    RequestCategoryPages();
    return 0;
}

void MainWindow::RequestCategoryPages() {
    if (!categoryPagesQueued) {
        categoryPagesQueued = PostMessage(LoadCategoryPages) != FALSE;
    }
}

LRESULT MainWindow::OnLoadCategoryPages(UINT, WPARAM, LPARAM, BOOL&) {
    categoryPagesQueued = false;
    categories.LoadVisible();
    return 0;
}

void MainWindow::RequestVisible() {
    if (!visibleQueued) {
        visibleQueued = PostMessage(LoadVisible) != FALSE;
    }
}

LRESULT MainWindow::OnLoadVisible(UINT, WPARAM, LPARAM, BOOL&) {
    visibleQueued = false;
    auto result = trackList.LoadVisible();

    if (result != MC_OK && result != MC_ERROR_BUSY && result != MC_ERROR_QUEUE_FULL) {
        Report(result);
    }

    return 0;
}

int MainWindow::RatingSlotPixels(int available) const {
    return std::clamp(available / 5, 0, this->Scale(RatingSlotWidth));
}

LRESULT MainWindow::OnTrackClick(int, LPNMHDR header, BOOL&) {
    const auto& click = *reinterpret_cast<NMITEMACTIVATE*>(header);

    if (click.iItem < 0 || click.iSubItem != RatingColumn || !trackList.window) {
        return 0;
    }

    const auto row = trackList.DisplayRow(click.iItem);

    if (!row || IsUnavailable(click.iItem, row)) {
        return 0;
    }

    auto columnHeader = trackList.control.GetHeader();
    RECT cell {};

    if (!columnHeader.GetItemRect(RatingColumn, &cell)) {
        return 0;
    }

    ::MapWindowPoints(columnHeader, trackList.control, reinterpret_cast<POINT*>(&cell), 2);
    InsetCell(cell, wtl::DisplayScale::For(trackList.control, frameLayout.zoomPercent));
    const int width = this->RatingSlotPixels(cell.right - cell.left);
    const int offset = click.ptAction.x - cell.left;

    if (offset < 0 || offset >= width * 5) {
        return 0;
    }

    const uint32_t slot = offset / width + 1;
    const uint32_t rating = row->Rating().value_or(0) == slot ? 0 : slot;

    try {
        auto track = trackList.window->Result().Ref(trackList.SourceRow(click.iItem));
        track.SetRating(*session.musikcore, rating, [this](mc_result result, std::string_view) {
            if (this->closing) {
                return;
            }

            if (result != MC_OK) {
                this->Report(result);
            }
            else if (navigation.showQueue) {
                this->RefreshQueue(QueueRefresh::Metadata);
            }
            else if (navigation.selectedPlaylist) {
                this->OpenSelectedPlaylist();
            }
            else {
                this->Refresh();
            }
        });
    }
    catch (const api::Error& error) {
        this->Report(error.Result());
    }

    return 0;
}

LRESULT MainWindow::OnActivate(int, LPNMHDR header, BOOL&) {
    if (reinterpret_cast<NMITEMACTIVATE*>(header)->iSubItem == RatingColumn) {
        return 0;
    }

    PlaySelection();
    return 0;
}

LRESULT MainWindow::OnKeyDown(int, LPNMHDR header, BOOL&) {
    const auto key = reinterpret_cast<NMLVKEYDOWN*>(header)->wVKey;

    if (header->idFrom == Tracks && key == VK_DELETE && (navigation.showQueue || navigation.CanEditPlaylistRows())) {
        try {
            RemoveSelectedRows(trackList.control.GetNextItem(-1, LVNI_SELECTED));
        }
        catch (const api::Error& error) {
            Report(error.Result());
        }
    }

    if (header->idFrom == Tracks && key == VK_RETURN) {
        PlaySelection();
    }

    return 0;
}

LRESULT MainWindow::OnColumnClick(int, LPNMHDR header, BOOL&) {
    int column = reinterpret_cast<NMLISTVIEW*>(header)->iSubItem;

    if ((navigation.showQueue || navigation.selectedPlaylist) && trackList.manualColumn == column &&
        trackList.manualDescending)
    {
        trackList.manualColumn = -1;
        trackList.manualDescending = false;
    }
    else if (!trackList.SelectSort(column, navigation.showQueue || navigation.selectedPlaylist)) {
        return 0;
    }

    if (navigation.showQueue) {
        visibleQueue.reset();
        RefreshQueue();
    }
    else if (navigation.selectedPlaylist) {
        OpenSelectedPlaylist();
    }
    else {
        Refresh();
    }

    return 0;
}

CategoryField MainWindow::CategoryFor(UINT_PTR controlId) {
    return controlId == Genres ? CategoryField::Genre
        : controlId == Artists ? CategoryField::Artist
                               : CategoryField::Album;
}

bool MainWindow::SelectAll(HWND target) {
    if (target == trackList.control) {
        trackList.control.SetItemState(-1, LVIS_SELECTED, LVIS_SELECTED);

        return true;
    }

    if (target != categories.artists && target != categories.genres && target != categories.albums) {
        return false;
    }

    categories.updatingCategories = true;
    CListViewCtrl(target).SetItemState(-1, LVIS_SELECTED, LVIS_SELECTED);
    categories.updatingCategories = false;
    QueueCategorySelection(CategoryFor(::GetDlgCtrlID(target)), -1);

    return true;
}
