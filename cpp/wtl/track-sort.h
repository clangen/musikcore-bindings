#pragma once
#include <musikcore/library.hpp>
#include <string>
#include <vector>

class TrackSortRows {
public:
    void Append(const musik::core::api::TrackPage& page, int column);
    void Sort(int column, bool descending);
    std::vector<int64_t> TrackIds() const;
    size_t Size() const { return rows.size(); }
    size_t SourceRow(size_t displayRow) const;
    std::optional<musik::core::api::TrackView> Track(size_t displayRow) const;

private:
    struct Row {
        // Queue and playlist commands address the original occurrence, even for duplicate IDs.
        size_t source;
        musik::core::api::TrackView track;
        std::wstring text;
        int64_t number;
        std::chrono::duration<double> duration { -1 };
    };
    std::vector<Row> rows;
};
