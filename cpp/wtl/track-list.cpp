#include "track-list.h"
#include "text.h"
#include <algorithm>

namespace api = musik::core::api;

namespace {
    struct Column {
        const wchar_t* label;
        int width;
        mc_track_search_order order;
    };
    constexpr Column columns[] = { { L"#", 6, MC_TRACK_SEARCH_ALBUM }, { L"Title", 30, MC_TRACK_SEARCH_TITLE },
        { L"Artist", 19, MC_TRACK_SEARCH_ARTIST }, { L"Album", 19, MC_TRACK_SEARCH_ALBUM },
        { L"Genre", 10, MC_TRACK_SEARCH_GENRE }, { L"Time", 7, MC_TRACK_SEARCH_DURATION },
        { L"Rating", 9, MC_TRACK_SEARCH_RATING_ASC } };
}

void TrackList::InsertColumns() {
    for (int i = 0; i < std::size(columns); ++i) {
        control.InsertColumn(i, columns[i].label, LVCFMT_LEFT, columns[i].width);
    }
}

void TrackList::FitColumns(int available) {
    if (previousWidth == available) {
        return;
    }
    std::array<int, std::size(columns)> current {};
    int total = 0;
    for (int i = 0; i < std::size(columns); ++i) {
        current[i] = previousWidth ? control.GetColumnWidth(i) : columns[i].width;
    }
    // Rebase only after a user edit. Repeated resizes must not accumulate pixel rounding.
    if (!previousWidth || current != appliedWidths) {
        proportions = current;
    }
    for (int width : proportions) {
        total += width;
    }
    if (total <= 0) {
        return;
    }
    control.SetRedraw(FALSE);
    for (int i = 0; i < std::size(columns); ++i) {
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

std::optional<api::TrackView> TrackList::DisplayRow(size_t row) const {
    if (auto track = sortedRows.Track(row)) {
        return track;
    }
    return window->CachedRow(row);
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

std::wstring TrackList::CellText(int index, int column) const {
    auto row = DisplayRow(index);
    std::wstring text;
    if (row) {
        switch (column) {
            case 0:
                if (auto number = row->TrackNumber()) {
                    text = std::to_wstring(*number);
                }
                break;
            case 1:
                text = Wide(row->Title());
                break;
            case 2:
                text = Wide(row->Artist());
                break;
            case 3:
                text = Wide(row->Album());
                break;
            case 4:
                text = Wide(row->Genre());
                break;
            case 5:
                if (auto duration = row->Duration()) {
                    auto seconds = duration->count();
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
        text.assign(lengths[slot % std::size(lengths)], L'-');
    }
    return text;
}

mc_result TrackList::LoadVisible() {
    if (window && sortedRows.Size() == 0 && window->Result().Size()) {
        auto first = (size_t) std::max(0, control.GetTopIndex());
        auto last = first + (size_t) std::max(1, control.GetCountPerPage());
        window->SetViewport(first, last, 128);

        return window->Load();
    }
    return MC_OK;
}

void TrackList::Install(api::Context& context, api::TrackResult found, std::function<void(mc_result)> report) {
    auto count = found.Size();
    window = std::make_unique<api::TrackResultWindow>(context, std::move(found),
        std::vector<std::string> { MC_TRACK_FIELD_TRACK, MC_TRACK_FIELD_TITLE, MC_TRACK_FIELD_ARTIST,
            MC_TRACK_FIELD_ALBUM, MC_TRACK_FIELD_GENRE, MC_TRACK_FIELD_DURATION, MC_TRACK_FIELD_RATING,
            MC_TRACK_FIELD_SOURCE_ID },
        [this, report](size_t offset, size_t count, mc_result statusCode) {
            if (count) {
                control.RedrawItems((int) offset, (int) (offset + count - 1));
            }
            if (statusCode != MC_OK && statusCode != MC_ERROR_CANCELLED) {
                report(statusCode);
            }
        });
    control.SetItemCountEx((int) std::min<size_t>(count, INT_MAX), LVSICF_NOSCROLL);
}

void TrackList::ReadSortPage(api::Context& context, bool manual, size_t version, int column, bool descending,
    TrackSortRows rows, SortedResult done, ReportError report) {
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
        return;
    }
    api::TrackRange range { rows.Size(), std::min<size_t>(512, window->Result().Size() - rows.Size()),
        { MC_TRACK_FIELD_TRACK, MC_TRACK_FIELD_TITLE, MC_TRACK_FIELD_ARTIST, MC_TRACK_FIELD_ALBUM, MC_TRACK_FIELD_GENRE,
            MC_TRACK_FIELD_DURATION, MC_TRACK_FIELD_RATING, MC_TRACK_FIELD_SOURCE_ID } };
    if (!manual) {
        range.fields = { MC_TRACK_FIELD_TRACK };
    }
    api::ReadTracks(context, window->Result(), range,
        [this, &context, version, column, descending, manual, rows = std::move(rows), done = std::move(done),
            report = std::move(report)](mc_result result, api::TrackPage page, std::string_view) mutable {
            if (version != generation) {
                return;
            }
            if (result != MC_OK || !page.Size()) {
                report(result);
                return;
            }
            rows.Append(page, column);
            try {
                ReadSortPage(context, manual, version, column, descending, std::move(rows), done, report);
            }
            catch (const api::Error& e) {
                report(e.Result());
            }
        });
}

void TrackList::ApplySort(api::Context& context, bool manual, SortedResult done, ReportError report) {
    int column = manual ? manualColumn : sortColumn;
    bool descending = manual ? manualDescending : reverseOrder;
    if (column >= 0 && (manual || column == 0) && window->Result().Size()) {
        UpdateSortHeader(-1, false);
        ReadSortPage(context, manual, generation, column, descending, {}, std::move(done), std::move(report));
    }
    else {
        UpdateSortHeader(column, descending);
    }
}

bool TrackList::SelectSort(int column, bool manual) {
    if (column < 0 || column >= std::size(columns)) {
        return false;
    }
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
    sortColumn = -1;
    reverseOrder = false;
    order = MC_TRACK_SEARCH_ALBUM;
    UpdateSortHeader(-1, false);
}
