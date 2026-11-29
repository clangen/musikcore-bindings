#pragma once
#include "wtl-controls.h"
#include "track-sort.h"
#include <array>
#include <musikcore/track-result-window.hpp>

class TrackList {
public:
    using SortedResult = std::function<void(std::vector<int64_t>)>;
    using ReportError = std::function<void(mc_result)>;
    void ApplySort(musik::core::api::Context&, bool manual, SortedResult, ReportError, std::function<void()>);
    size_t generation = 0;
    bool SelectSort(int column, bool manual);
    void ResetLibrarySort();
    void InsertColumns();
    void FitColumns(int available);
    void PaintGutter(HDC dc, int dropRow, bool dropAfter, int markerThickness,
        const std::function<bool(int)>& isPlaying) const;
    void Install(musik::core::api::Context&, musik::core::api::TrackResult, std::function<void(mc_result)>);
    mc_result LoadVisible();
    std::wstring CellText(int index, int column) const;
    size_t SourceRow(size_t row) const;
    std::optional<musik::core::api::TrackView> DisplayRow(size_t row) const;
    void UpdateSortHeader(int column, bool descending);
    CListViewCtrl control;
    std::unique_ptr<musik::core::api::TrackResultWindow> window;
    mc_track_search_order order = MC_TRACK_SEARCH_ALBUM;
    bool reverseOrder = false;
    int sortColumn = -1;
    int manualColumn = -1;
    bool manualDescending = false;
    TrackSortRows sortedRows;

private:
    RECT Gutter() const;
    static LRESULT CALLBACK PaintInput(HWND window, UINT message, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR data);
    void ReadSortPage(musik::core::api::Context&, bool manual, size_t version, int column, bool descending,
        TrackSortRows rows, SortedResult, ReportError, std::function<void()>);
    int previousWidth = 0;
    std::array<int, 7> proportions {}, appliedWidths {};
};

// Paint the space below the final row inside the native list view paint.
void PaintEmptyListArea(HWND window, HDC dc, int contentTop = 0);
