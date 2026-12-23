#pragma once
#include "shared/wtl-controls.h"
#include "shared/controls/list-position.h"
#include "shared/controls/list-view.h"
#include <musikcore/library.hpp>
#include <array>
#include <map>
#include <optional>
#include <set>

enum class CategoryField { Genre, Artist, Album };

class CategoryBrowser {
public:
    // Keep only the selection and filter context needed to reconstruct a
    // scrolled result. Page caches and in-flight requests belong to the
    // current library and are always discarded on a tab switch.
    struct FieldView {
        std::map<size_t, musik::core::api::CategoryEntry> selectedRows;
        std::optional<musik::core::api::CategoryEntry> pinned;
        std::optional<musik::core::api::CategoryEntry> selectedEntry;
        std::vector<musik::core::api::CategorySelection> selections;
        std::string search;
        std::wstring nameFilter;
        std::vector<int64_t> matchingKeys;
        size_t total = 0;
        bool initialized = false;
        std::optional<wtl::ListPosition> position;
    };

    struct View {
        std::array<FieldView, 3> fields;
        std::vector<musik::core::api::CategorySelection> constraints;
    };

    View TakeView();
    void RestoreView(View view);
    bool Select(CategoryField field, int row);
    bool TypeFilter(CategoryField field, wchar_t character);
    bool HasNameFilter(CategoryField field) const { return !this->State(field).nameFilter.empty(); }
    void Reset();
    void ClearFilters();
    void ResolveFilter(CategoryField field, std::function<void()> complete);
    std::vector<musik::core::api::CategorySelection> EffectiveSelections(
        const std::vector<musik::core::api::CategorySelection>& selections,
        std::optional<CategoryField> excluded = std::nullopt) const;
    void Refresh(musik::core::api::Context& context, const musik::core::api::Library& selectedLibrary,
        std::string_view filter, std::function<void(mc_result)> report, std::function<void()> scheduleRetry,
        std::function<void(CategoryField)> selectionReady, bool selectionUpdate = false, bool retrying = false,
        const std::array<std::string, 3>& revealNames = {});
    void LoadVisible();
    void RevealCategories(const std::array<std::string, 3>& names);
    void RetryPages();
    const musik::core::api::CategoryEntry* Entry(CategoryField field, int row) const;
    CListViewCtrl artists, albums, genres;
    std::array<wtl::ListView, 3> lists;
    CStatic artistHeading, albumHeading, genreHeading;
    size_t categoryGeneration = 0;
    std::vector<musik::core::api::CategorySelection> constraints;
    bool updatingCategories = false;

private:
    struct PageState : FieldView {
        std::map<size_t, musik::core::api::CategoryEntry> entries;
        std::set<size_t> pending;
        std::set<size_t> failed;
        std::set<size_t> retryPending;
        std::set<size_t> validationPages;
        std::map<size_t, unsigned> retryCounts;
        std::string revealName;
        size_t filterGeneration = 0;
        bool loading = false;
        bool selectionPending = false;
    };

    static constexpr size_t PageSize = 100;
    std::array<PageState, 3> states;
    musik::core::api::Context* context = nullptr;
    const musik::core::api::Library* library = nullptr;
    std::function<void(mc_result)> report;
    std::function<void()> scheduleRetry;
    std::function<void(CategoryField)> selectionReady;
    size_t lastRefreshGeneration = 0;
    unsigned initialRetryCount = 0;
    bool initialRetryPending = false;
    bool restoringView = false;

    PageState& State(CategoryField field) { return states[static_cast<size_t>(field)]; }
    const PageState& State(CategoryField field) const { return states[static_cast<size_t>(field)]; }
    CListViewCtrl& List(CategoryField field);
    CStatic& Heading(CategoryField field);
    void LoadPage(CategoryField field, size_t offset);
    void RevealCategory(CategoryField field, size_t version);
    void ValidateSelectionPages(CategoryField field);
    void ResetSelection(CategoryField field);
    void PageFailed(CategoryField field, size_t offset, mc_result error);
    void InitialPageFailed(mc_result error);
};
