#pragma once
#include "wtl-controls.h"
#include <musikcore/library.hpp>
#include <array>
#include <map>
#include <optional>
#include <set>

enum class CategoryField { Genre, Artist, Album };

class CategoryBrowser {
public:
    bool Select(CategoryField field, int row);
    void Refresh(musik::core::api::Context& context, const musik::core::api::Library& catalog, std::string_view filter,
        std::function<void(mc_result)> report, std::function<void()> scheduleRetry, bool retrying = false);
    void LoadVisible();
    void RetryPages();
    const musik::core::api::CategoryEntry* Entry(CategoryField field, int row) const;
    CListViewCtrl artists, albums, genres;
    CStatic artistHeading, albumHeading, genreHeading;
    size_t categoryGeneration = 0;
    std::vector<musik::core::api::CategorySelection> constraints;
    bool updatingCategories = false;

private:
    struct PageState {
        std::map<size_t, musik::core::api::CategoryEntry> entries;
        std::set<size_t> pending;
        std::set<size_t> failed;
        std::set<size_t> retryPending;
        std::map<size_t, unsigned> retryCounts;
        std::optional<musik::core::api::CategoryEntry> pinned;
        std::optional<musik::core::api::CategoryEntry> selectedEntry;
        std::vector<musik::core::api::CategorySelection> selections;
        std::string search;
        size_t total = 0;
        int requestedSelection = -1;
        bool loading = false;
    };
    static constexpr size_t PageSize = 100;
    std::array<PageState, 3> states;
    musik::core::api::Context* context = nullptr;
    const musik::core::api::Library* catalog = nullptr;
    std::function<void(mc_result)> report;
    std::function<void()> scheduleRetry;
    unsigned initialRetryCount = 0;
    bool initialRetryPending = false;

    PageState& State(CategoryField field) { return states[static_cast<size_t>(field)]; }
    const PageState& State(CategoryField field) const { return states[static_cast<size_t>(field)]; }
    CListViewCtrl& List(CategoryField field);
    CStatic& Heading(CategoryField field);
    void LoadPage(CategoryField field, size_t offset);
    void PageFailed(CategoryField field, size_t offset, mc_result error);
    void InitialPageFailed(mc_result error);
};
