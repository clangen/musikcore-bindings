#include "track-list.h"
#include "shared/theme/theme.h"
#include "shared/drawing/buffered-paint.h"
#include "shared/text/encoding.h"
#include "app/settings/localization.h"
#include <algorithm>
#include <windowsx.h>

namespace api = musik::core::api;

namespace {
    constexpr size_t SortPageSize = 512;

    LRESULT CALLBACK HeaderPaint(HWND window, UINT message, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR data) {
        if (message == WM_MOUSEMOVE && wtl::Theme::IsDark() && GetCapture() != window) {
            TRACKMOUSEEVENT tracking { sizeof(tracking), TME_LEAVE, window, 0 };
            TrackMouseEvent(&tracking);
            HDHITTESTINFO hit {};
            hit.pt = { GET_X_LPARAM(l), GET_Y_LPARAM(l) };
            const auto item = SendMessageW(window, HDM_HITTEST, 0, reinterpret_cast<LPARAM>(&hit));

            // A pointer moving within one cell does not change its appearance.
            const auto hot = static_cast<DWORD_PTR>(item + 1);

            if (hot != data) {
                SetWindowSubclass(window, HeaderPaint, 1, hot);
                InvalidateRect(window, nullptr, FALSE);
            }
        }

        if (message == WM_MOUSELEAVE && data != 0) {
            SetWindowSubclass(window, HeaderPaint, 1, 0);
            InvalidateRect(window, nullptr, FALSE);
        }

        if (message == WM_CAPTURECHANGED) {
            const auto result = DefSubclassProc(window, message, w, l);
            InvalidateRect(window, nullptr, FALSE);
            InvalidateRect(GetParent(window), nullptr, FALSE);

            return result;
        }

        if (wtl::Theme::IsDark() && message == WM_ERASEBKGND) {
            return 1;
        }

        if (wtl::Theme::IsDark() && (message == WM_PAINT || message == WM_PRINTCLIENT)) {
            PAINTSTRUCT paint {};
            HDC output = message == WM_PAINT ? BeginPaint(window, &paint) : reinterpret_cast<HDC>(w);
            RECT bounds {};
            GetClientRect(window, &bounds);
            wtl::PaintBuffered(output, bounds, [&](HDC dc) {
                const auto& palette = wtl::Theme::Current();
                HBRUSH brush = static_cast<HBRUSH>(GetStockObject(DC_BRUSH));
                SetDCBrushColor(dc, palette.panel);
                FillRect(dc, &bounds, brush);
                SetBkMode(dc, TRANSPARENT);
                SetTextColor(dc, palette.foreground);
                SelectObject(dc, reinterpret_cast<HFONT>(SendMessageW(window, WM_GETFONT, 0, 0)));
                POINT cursor {};
                GetCursorPos(&cursor);
                ScreenToClient(window, &cursor);

                for (int i = 0; i < Header_GetItemCount(window); ++i) {
                    RECT item {};

                    if (!Header_GetItemRect(window, i, &item)) {
                        continue;
                    }

                    if (PtInRect(&item, cursor) && GetCapture() != window) {
                        SetDCBrushColor(dc, palette.hover);
                        FillRect(dc, &item, brush);
                    }

                    RECT separator { item.right - 1, item.top + 4, item.right, item.bottom - 4 };
                    SetDCBrushColor(dc, palette.border);
                    FillRect(dc, &separator, brush);
                    wchar_t label[256] {};
                    HDITEMW data {};
                    data.mask = HDI_TEXT | HDI_FORMAT;
                    data.pszText = label;
                    data.cchTextMax = static_cast<int>(std::size(label));
                    Header_GetItem(window, i, &data);
                    RECT text = item;
                    text.left += 5;
                    text.right -= 5;

                    if (data.fmt & (HDF_SORTUP | HDF_SORTDOWN)) {
                        const int middle = (item.top + item.bottom) / 2;
                        const int x = item.right - 9;
                        POINT arrow[3] { { x - 3, middle + 2 }, { x + 3, middle + 2 }, { x, middle - 2 } };

                        if (data.fmt & HDF_SORTDOWN) {
                            arrow[0].y = arrow[1].y = middle - 2;
                            arrow[2].y = middle + 2;
                        }

                        SelectObject(dc, GetStockObject(NULL_PEN));
                        SetDCBrushColor(dc, palette.foreground);
                        SelectObject(dc, brush);
                        Polygon(dc, arrow, 3);
                        text.right -= 10;
                    }

                    DrawTextW(dc, label, -1, &text, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
                }
            });

            if (message == WM_PAINT) {
                EndPaint(window, &paint);
            }

            return 0;
        }

        return DefSubclassProc(window, message, w, l);
    }

    struct Column {
        const wchar_t* labelKey;
        int width;
        mc_track_search_order order;
        size_t placeholderWidth = 0;
    };

    constexpr Column columns[] = { { L"track_number_column", 6, MC_TRACK_SEARCH_ALBUM, 2 },
        { L"title", 30, MC_TRACK_SEARCH_TITLE }, { L"artist", 19, MC_TRACK_SEARCH_ARTIST },
        { L"album", 19, MC_TRACK_SEARCH_ALBUM }, { L"genre", 10, MC_TRACK_SEARCH_GENRE },
        { L"time", 7, MC_TRACK_SEARCH_DURATION, 5 }, { L"rating", 9, MC_TRACK_SEARCH_RATING_ASC, 5 } };
}

TrackList::View TrackList::SaveView(bool queue) const {
    if (queue) {
        return { {}, order, reverseOrder, sortColumn };
    }

    // The result can still be in flight when the user switches tabs again.
    const auto position = pendingPosition ? *pendingPosition : wtl::ListPosition::Capture(control);
    return { position, order, reverseOrder, sortColumn, manualColumn, manualDescending };
}

void TrackList::RestoreView(const View& view, bool queue) {
    order = view.order;
    reverseOrder = view.reverseOrder;
    sortColumn = view.sortColumn;
    // The displayed queue keeps its own sort and scroll position across tabs.
    if (!queue) {
        manualColumn = view.manualColumn;
        manualDescending = view.manualDescending;
        pendingPosition = view.position;
    }
}

void TrackList::InsertColumns() {
    static_assert(std::size(columns) == TrackSortRows::LibraryColumn);
    for (int i = 0; i < std::size(columns); ++i) {
        control.InsertColumn(i, Localize(columns[i].labelKey).c_str(), LVCFMT_LEFT, columns[i].width);
    }

    SetWindowSubclass(control, PaintInput, 1, reinterpret_cast<DWORD_PTR>(this));
    SetWindowSubclass(control.GetHeader(), HeaderPaint, 1, 0);
}

RECT TrackList::Gutter() const {
    RECT client {};
    control.GetClientRect(&client);
    auto header = control.GetHeader();

    if (header.IsWindow() && header.IsWindowVisible()) {
        RECT bounds {};
        header.GetWindowRect(&bounds);
        ::MapWindowPoints(nullptr, control, reinterpret_cast<POINT*>(&bounds), 2);
        client.top = std::clamp(static_cast<int>(bounds.bottom), 0, static_cast<int>(client.bottom));
    }

    int edge = 0;

    for (int i = 0; i < header.GetItemCount(); ++i) {
        RECT column {};

        if (header.GetItemRect(i, &column)) {
            ::MapWindowPoints(header, control, reinterpret_cast<POINT*>(&column), 2);
            edge = std::max(edge, static_cast<int>(column.right));
        }
    }

    client.left = std::clamp(edge, 0, static_cast<int>(client.right));

    return client;
}

LRESULT CALLBACK TrackList::PaintInput(HWND window, UINT message, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR data) {
    if (message == WM_PAINT && GetCapture() != ListView_GetHeader(window)) {
        auto& self = *reinterpret_cast<TrackList*>(data);
        RECT dirty {};
        if (GetUpdateRect(window, &dirty, FALSE)) {
            // Extend only the damaged rows into the unoccupied strip. Invalidating
            // the full height turns a one-row scroll into a full list repaint.
            RECT gutter = self.Gutter();
            gutter.top = std::max(gutter.top, dirty.top);
            gutter.bottom = std::min(gutter.bottom, dirty.bottom);
            if (!IsRectEmpty(&gutter)) {
                InvalidateRect(window, &gutter, FALSE);
            }
        }
    }

    return DefSubclassProc(window, message, w, l);
}

void PaintEmptyListArea(HWND window, HDC dc, int contentTop) {
    CListViewCtrl control(window);
    RECT client {};
    control.GetClientRect(&client);
    const int count = control.GetItemCount();
    const int firstVisible = std::max(0, control.GetTopIndex());
    const int lastVisible = std::min(count, firstVisible + control.GetCountPerPage() + 1);
    RECT empty = client;

    if (count == 0) {
        empty.top = contentTop;
    }
    else if (lastVisible == count) {
        RECT last {};

        if (control.GetItemRect(count - 1, &last, LVIR_BOUNDS)) {
            empty.top = std::clamp(
                static_cast<int>(last.bottom), static_cast<int>(contentTop), static_cast<int>(client.bottom));
        }
        else {
            empty.top = client.bottom;
        }
    }
    else {
        empty.top = client.bottom;
    }

    if (!IsRectEmpty(&empty)) {
        // Column dividers belong to the header, not the empty content area.
        SetDCBrushColor(dc, wtl::Theme::Current().surface);
        FillRect(dc, &empty, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    }
}

void TrackList::PaintGutter(HDC dc, int dropRow, bool dropAfter, int markerThickness,
    const std::function<COLORREF(int, bool)>& rowColor) const {
    RECT gutter = Gutter();
    PaintEmptyListArea(control, dc, gutter.top);

    if (IsRectEmpty(&gutter)) {
        return;
    }

    const int saved = SaveDC(dc);
    IntersectClipRect(dc, gutter.left, gutter.top, gutter.right, gutter.bottom);
    const int first = std::max(0, control.GetTopIndex());
    const int end = std::min(control.GetItemCount(), first + control.GetCountPerPage() + 1);

    for (int row = first; row < end; ++row) {
        RECT line {};

        if (!control.GetItemRect(row, &line, LVIR_BOUNDS)) {
            continue;
        }

        const RECT strip { gutter.left, line.top, gutter.right, line.bottom };
        if (!RectVisible(dc, &strip)) {
            continue;
        }
        line.left = 0;
        line.right = gutter.right;
        const bool selected = (control.GetItemState(row, LVIS_SELECTED) & LVIS_SELECTED) != 0;
        SetDCBrushColor(dc, rowColor(row, selected));
        FillRect(dc, &line, (HBRUSH) GetStockObject(DC_BRUSH));

        if (selected && ::GetFocus() == control && control.GetItemState(row, LVIS_FOCUSED) &&
            !(::SendMessageW(control, WM_QUERYUISTATE, 0, 0) & UISF_HIDEFOCUS))
        {
            DrawFocusRect(dc, &line);
        }

        if (row == dropRow) {
            RECT marker = line;

            if (dropAfter) {
                marker.top = marker.bottom - markerThickness;
            }
            else {
                marker.bottom = marker.top + markerThickness;
            }

            SetDCBrushColor(dc, wtl::Theme::Current().dropBorder);
            FillRect(dc, &marker, (HBRUSH) GetStockObject(DC_BRUSH));
        }
    }

    RestoreDC(dc, saved);
}

void TrackList::ShowLibraryColumn(bool show) {
    constexpr int column = TrackSortRows::LibraryColumn;
    if (show == (control.GetHeader().GetItemCount() > column)) {
        return;
    }

    if (show) {
        control.InsertColumn(column, Localize(L"library").c_str(), LVCFMT_LEFT, appliedWidths[column]);
    }
    else {
        control.DeleteColumn(column);
    }

    // Refit the new set of columns while keeping the user's relative widths.
    if (previousWidth) {
        FitColumns(previousWidth, true);
    }
}

void TrackList::FitColumns(int available, bool columnsChanged) {
    if (!columnsChanged && previousWidth == available) {
        return;
    }

    auto current = appliedWidths;
    const int count = control.GetHeader().GetItemCount();
    constexpr int library = TrackSortRows::LibraryColumn;
    int total = 0;

    for (int i = 0; i < count; ++i) {
        current[i] = previousWidth ? control.GetColumnWidth(i) : (i == library ? 15 : columns[i].width);
    }
    // Rebase only after a user edit. Repeated resizes must not accumulate pixel rounding.
    if (!previousWidth || current != appliedWidths) {
        if (count == library && !current[library]) {
            current[library] = previousWidth ? std::max(1, previousWidth / 7) : 15;
        }
        proportions = current;
    }

    for (int i = 0; i < count; ++i) {
        total += proportions[i];
    }

    if (total <= 0) {
        return;
    }

    control.SetRedraw(FALSE);

    for (int i = 0; i < count; ++i) {
        appliedWidths[i] = MulDiv(proportions[i], available, total);
        control.SetColumnWidth(i, appliedWidths[i]);
    }

    control.SetRedraw(TRUE);
    control.RedrawWindow(nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
    previousWidth = available;
}

size_t TrackList::SourceRow(size_t row) const {
    return sortedRows.SourceRow(row);
}

std::optional<api::Track> TrackList::DisplayRow(size_t row) const {
    if (auto track = sortedRows.Track(row)) {
        return track;
    }

    return window->CachedTrack(row);
}

void TrackList::UpdateSortHeader(int column, bool descending) {
    auto header = control.GetHeader();

    for (int i = 0; i < header.GetItemCount(); ++i) {
        HDITEM item {};
        item.mask = HDI_FORMAT;

        if (!header.GetItem(i, &item)) {
            continue;
        }

        item.fmt &= ~(HDF_SORTUP | HDF_SORTDOWN);

        if (i == column) {
            item.fmt |= descending ? HDF_SORTDOWN : HDF_SORTUP;
        }

        header.SetItem(i, &item);
    }
}

std::wstring TrackList::CellText(int index, int column, const std::optional<api::Track>& row) const {
    if (column == TrackSortRows::LibraryColumn) {
        return libraryLabel(SourceRow(index));
    }
    if (column < 0 || size_t(column) >= std::size(columns)) {
        return {};
    }
    std::wstring text;

    if (row) {
        switch (column) {
            case 0:
                if (auto number = row->TrackNumber()) {
                    text = std::to_wstring(*number);
                }
                break;
            case 1:
                text = wtl::Wide(row->Title());
                break;
            case 2:
                text = wtl::Wide(row->Artist());
                break;
            case 3:
                text = wtl::Wide(row->Album());
                break;
            case 4:
                text = wtl::Wide(row->Genre());
                break;
            case 5:
                if (auto duration = row->Duration(); duration && duration->count() < static_cast<double>(INT64_MAX)) {
                    const auto seconds = std::chrono::duration_cast<std::chrono::seconds>(*duration).count();
                    wchar_t buffer[32];
                    swprintf_s(buffer, L"%lld:%02lld", seconds / 60, seconds % 60);
                    text = buffer;
                }
                break;
            case 6:
                if (auto rating = row->Rating()) {
                    for (int star = 0; star < 5; ++star) {
                        if (star) {
                            text += L' ';
                        }

                        text += star < *rating ? L'\u2605' : L'\u00b7';
                    }
                }
                break;
        }
    }
    else {
        static constexpr size_t lengths[] = { 8, 5, 11, 7, 4 };
        const auto slot = size_t(index) + size_t(column);
        const auto width = columns[column].placeholderWidth;
        text.assign(width ? width : lengths[slot % std::size(lengths)], L'-');
    }

    return text;
}

mc_result TrackList::LoadVisible() {
    if (window && sortedRows.Size() == 0 && window->Result().Size()) {
        auto first = (size_t) std::max(0, control.GetTopIndex());
        auto last = first + (size_t) std::max(1, control.GetCountPerPage());
        constexpr size_t prefetchRows = 128;
        window->SetViewport(first, last, prefetchRows);

        return window->Load();
    }

    return MC_OK;
}

void TrackList::Install(api::Context& context, api::TrackList found, std::function<void(mc_result)> report) {
    auto count = found.Size();
    window = std::make_unique<api::TrackListWindow>(context, std::move(found),
        std::vector<std::string> { MC_TRACK_FIELD_TRACK, MC_TRACK_FIELD_TITLE, MC_TRACK_FIELD_ARTIST,
            MC_TRACK_FIELD_ALBUM, MC_TRACK_FIELD_GENRE, MC_TRACK_FIELD_DURATION, MC_TRACK_FIELD_RATING,
            MC_TRACK_FIELD_SOURCE_ID },
        [this, report](size_t offset, size_t count, mc_result statusCode) {
            // Read-ahead can finish after a scroll. Only repaint rows that are
            // still visible, including a partially visible last row.
            if (count && !sortedRows.Size()) {
                const auto top = size_t(std::max(0, control.GetTopIndex()));
                const auto first = std::max(top, offset);
                const auto end = std::min(top + std::max(0, control.GetCountPerPage()) + 1, offset + count);
                if (first < end) {
                    control.RedrawItems(static_cast<int>(first), static_cast<int>(end - 1));
                }
            }

            if (statusCode != MC_OK && statusCode != MC_ERROR_CANCELLED) {
                report(statusCode);
            }
        });
    control.SetItemCountEx((int) std::min<size_t>(count, INT_MAX), LVSICF_NOSCROLL);

    // Restore before LoadVisible chooses the first page of metadata.
    if (pendingPosition) {
        pendingPosition->Restore(control);
        pendingPosition.reset();
    }
}

void TrackList::ReadSortPage(api::Context& context, bool manual, size_t version, int column, bool descending,
    TrackSortRows rows, SortedResult done, ReportError report, std::function<void()> complete) {
    if (rows.Size() == window->Result().Size()) {
        rows.Sort(column, descending);

        // Publishing a display permutation keeps duplicate queue entries independently editable.
        if (manual) {
            sortedRows = std::move(rows);
        }
        else {
            done(rows.TrackIds());
        }

        ++generation;
        control.SetItemState(-1, 0, LVIS_SELECTED | LVIS_FOCUSED);
        control.Invalidate(FALSE);
        UpdateSortHeader(column, descending);
        complete();
        return;
    }

    api::TrackRange range { rows.Size(), std::min<size_t>(SortPageSize, window->Result().Size() - rows.Size()),
        { MC_TRACK_FIELD_TRACK, MC_TRACK_FIELD_TITLE, MC_TRACK_FIELD_ARTIST, MC_TRACK_FIELD_ALBUM, MC_TRACK_FIELD_GENRE,
            MC_TRACK_FIELD_DURATION, MC_TRACK_FIELD_RATING, MC_TRACK_FIELD_SOURCE_ID } };
    if (!manual) {
        range.fields = { MC_TRACK_FIELD_TRACK };
    }

    window->Result().Read(context, range,
        [this, &context, version, column, descending, manual, rows = std::move(rows), done = std::move(done),
            report = std::move(report),
            complete = std::move(complete)](mc_result result, api::TrackPage page, std::string_view) mutable {
            if (version != generation) {
                return;
            }

            if (result != MC_OK || !page.Size()) {
                report(result);
                return;
            }

            rows.Append(page, column, libraryLabel);

            try {
                ReadSortPage(context, manual, version, column, descending, std::move(rows), done, report, complete);
            }
            catch (const api::Error& e) {
                report(e.Result());
            }
        });
}

void TrackList::ApplySort(
    api::Context& context, bool manual, SortedResult done, ReportError report, std::function<void()> complete) {
    int column = manual ? manualColumn : sortColumn;
    bool descending = manual ? manualDescending : reverseOrder;

    if (column >= 0 && (manual || column == 0) && window->Result().Size()) {
        UpdateSortHeader(-1, false);
        ReadSortPage(context, manual, generation, column, descending, {}, std::move(done), std::move(report),
            std::move(complete));
    }
    else {
        UpdateSortHeader(column, descending);
        complete();
    }
}

bool TrackList::SelectSort(int column, bool manual) {
    if (column < 0 || column >= control.GetHeader().GetItemCount()) {
        return false;
    }

    CancelScrollRestore();
    auto& selected = manual ? manualColumn : sortColumn;
    auto& descending = manual ? manualDescending : reverseOrder;
    descending = selected == column && !descending;
    selected = column;

    if (!manual) {
        order = columns[column].order;
    }

    return true;
}

void TrackList::ResetLibrarySort() {
    CancelScrollRestore();
    sortColumn = -1;
    reverseOrder = false;
    order = MC_TRACK_SEARCH_ALBUM;
    UpdateSortHeader(-1, false);
}

COLORREF TrackList::RowColor(int row, bool playing, bool selected, bool unavailable) {
    const auto& palette = wtl::Theme::Current();
    const COLORREF selection = wtl::Theme::IsDark() ? palette.selection : GetSysColor(COLOR_HIGHLIGHT);
    if (!playing) {
        if (selected) {
            return selection;
        }
        const auto surface = row % 2 ? palette.surfaceAlt : palette.surface;
        if (!unavailable) {
            return surface;
        }

        // Tint the theme's own stripe so adjacent offline rows stay distinct.
        const auto warning = wtl::Theme::IsDark() ? RGB(255, 115, 80) : RGB(208, 56, 16);
        return RGB((5 * GetRValue(surface) + GetRValue(warning)) / 6, (5 * GetGValue(surface) + GetGValue(warning)) / 6,
            (5 * GetBValue(surface) + GetBValue(warning)) / 6);
    }

    if (wtl::Theme::IsDark()) {
        return wtl::Theme::Current().activeRow;
    }

    // The gutter and the list body need exactly the same selection tint.
    constexpr int tint = 40;
    return RGB(std::min(255, GetRValue(selection) + tint), std::min(255, GetGValue(selection) + tint),
        std::min(255, GetBValue(selection) + tint));
}
