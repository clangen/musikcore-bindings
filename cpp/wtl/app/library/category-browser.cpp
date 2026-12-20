#include "app/settings/localization.h"
#include "category-browser.h"
#include "shared/text/encoding.h"
#include <algorithm>
#include <climits>
#include <limits>
#include <memory>

namespace api = musik::core::api;

static std::string_view FieldKey(CategoryField field) {
    switch (field) {
        case CategoryField::Genre:
            return MC_TRACK_FIELD_GENRE;
        case CategoryField::Artist:
            return MC_TRACK_FIELD_ARTIST;
        case CategoryField::Album:
            return MC_TRACK_FIELD_ALBUM;
    }

    return {};
}

CListViewCtrl& CategoryBrowser::List(CategoryField field) {
    return field == CategoryField::Genre ? genres : field == CategoryField::Artist ? artists : albums;
}

CStatic& CategoryBrowser::Heading(CategoryField field) {
    return field == CategoryField::Genre ? genreHeading : field == CategoryField::Artist ? artistHeading : albumHeading;
}

const api::CategoryEntry* CategoryBrowser::Entry(CategoryField field, int row) const {
    if (row <= 0) {
        return nullptr;
    }

    const auto& state = State(field);
    size_t index = static_cast<size_t>(row - 1);

    if (state.pinned) {
        if (index == 0) {
            return &*state.pinned;
        }

        --index;
    }

    auto selected = state.selectedRows.find(index);

    if (selected != state.selectedRows.end()) {
        return &selected->second;
    }

    auto found = state.entries.find(index);

    return found == state.entries.end() ? nullptr : &found->second;
}

CategoryBrowser::View CategoryBrowser::TakeView() {
    View view;
    view.constraints = std::move(constraints);

    for (auto field : { CategoryField::Genre, CategoryField::Artist, CategoryField::Album }) {
        auto& saved = view.fields[static_cast<size_t>(field)];
        saved = std::move(static_cast<FieldView&>(State(field)));

        // Rapid tab changes can interrupt an earlier restore before any rows arrive.
        if (!saved.position && List(field).GetItemCount()) {
            saved.position = wtl::ListPosition::Capture(List(field));
        }
    }

    return view;
}

void CategoryBrowser::RestoreView(View view) {
    constraints = std::move(view.constraints);
    for (size_t i = 0; i < states.size(); ++i) {
        static_cast<FieldView&>(states[i]) = std::move(view.fields[i]);
    }

    restoringView = true;
}

void CategoryBrowser::Reset() {
    restoringView = false;
    ++categoryGeneration;
    context = nullptr;
    library = nullptr;
    initialRetryPending = false;
    constraints.clear();

    updatingCategories = true;
    for (auto field : { CategoryField::Genre, CategoryField::Artist, CategoryField::Album }) {
        // Filter requests use their own generation, independent of page reads.
        auto& state = State(field);
        const auto nextFilter = state.filterGeneration + 1;
        state = {};
        state.filterGeneration = nextFilter;
        List(field).SetItemCountEx(0, 0);
        const auto title = field == CategoryField::Genre ? L"genres"
            : field == CategoryField::Artist             ? L"artists"
                                                         : L"albums";
        Heading(field).SetWindowText((L" " + Localize(title)).c_str());
    }
    updatingCategories = false;
}

void CategoryBrowser::ClearFilters() {
    for (auto& state : states) {
        state.position.reset();
        state.nameFilter.clear();
        state.matchingKeys.clear();
        ++state.filterGeneration;
    }
}

bool CategoryBrowser::TypeFilter(CategoryField field, wchar_t character) {
    auto& filter = State(field).nameFilter;

    if (character == 27) {
        if (filter.empty()) {
            return false;
        }

        filter.clear();
    }
    else if (character == 8) {
        if (filter.empty()) {
            return true;
        }

        filter.pop_back();

        if (!filter.empty() && filter.back() >= 0xd800 && filter.back() <= 0xdbff) {
            filter.pop_back();
        }
    }
    else if (character >= 32) {
        filter.push_back(character);
    }
    else {
        return false;
    }

    auto prior = std::find_if(constraints.begin(), constraints.end(), [field](const auto& item) {
        return item.field == FieldKey(field);
    });
    constraints.erase(prior, constraints.end());

    return true;
}

std::vector<api::CategorySelection> CategoryBrowser::EffectiveSelections(
    const std::vector<api::CategorySelection>& selections, std::optional<CategoryField> excluded) const {
    auto result = selections;

    for (auto field : { CategoryField::Genre, CategoryField::Artist, CategoryField::Album }) {
        const auto& state = State(field);

        const auto matchesField = [field](const auto& item) {
            return item.field == FieldKey(field);
        };

        if (excluded == field || state.nameFilter.empty() ||
            std::any_of(selections.begin(), selections.end(), matchesField))
        {
            continue;
        }

        for (auto key : state.matchingKeys) {
            result.push_back({ FieldKey(field), key });
        }
    }

    return result;
}

void CategoryBrowser::ResolveFilter(CategoryField field, std::function<void()> complete) {
    auto& state = State(field);
    const auto version = ++state.filterGeneration;
    state.matchingKeys.clear();

    if (state.nameFilter.empty()) {
        complete();
        return;
    }

    auto keys = std::make_shared<std::vector<int64_t>>();
    auto next = std::make_shared<std::function<void(size_t)>>();
    const auto term = wtl::Utf8(state.nameFilter);
    *next = [this, field, version, term, keys, complete, next](size_t offset) {
        api::RelatedCategoriesQuery query;
        query.field = FieldKey(field);
        query.nameFilter = term;
        query.offset = offset;
        constexpr size_t pageSize = 512;
        query.limit = pageSize;

        try {
            library->GetRelatedCategories(*context, query,
                [this, field, version, keys, complete, next, offset](
                    mc_result result, api::CategoryPage page, std::string_view) {
                    if (version != State(field).filterGeneration) {
                        *next = {};
                        return;
                    }

                    if (result != MC_OK || page.total > MC_LIBRARY_FILTER_MAX_SELECTIONS ||
                        (page.entries.empty() && offset < page.total))
                    {
                        *next = {};
                        report(result != MC_OK ? result : MC_ERROR_INVALID_ARGUMENT);
                        return;
                    }

                    for (const auto& entry : page.entries) {
                        keys->push_back(entry.key);
                    }

                    if (keys->size() < page.total) {
                        (*next)(keys->size());
                        return;
                    }

                    if (keys->empty()) {
                        keys->push_back(std::numeric_limits<int64_t>::max());
                    }

                    State(field).matchingKeys = std::move(*keys);
                    *next = {};
                    complete();
                });
        }
        catch (const api::Error& error) {
            *next = {};
            report(error.Result());
        }
    };

    (*next)(0);
}

bool CategoryBrowser::Select(CategoryField field, int row) {
    auto& list = List(field);
    auto& state = State(field);

    if (!state.validationPages.empty()) {
        state.selectionPending = true;
        ValidateSelectionPages(field);

        return false;
    }

    const int totalRows = list.GetItemCount();
    const int selectedCount = list.GetSelectedCount();
    const bool all = totalRows > 0 && selectedCount == totalRows;

    if (row == 0 && !all) {
        updatingCategories = true;
        list.SetItemState(-1, 0, LVIS_SELECTED);
        list.SetItemState(0, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
        updatingCategories = false;
    }
    else if (!all && selectedCount > 1 && list.GetItemState(0, LVIS_SELECTED)) {
        updatingCategories = true;
        list.SetItemState(0, 0, LVIS_SELECTED);
        updatingCategories = false;
    }

    std::vector<int64_t> keys;
    std::set<size_t> missingPages;

    if (!all && row != 0) {
        for (int selected = list.GetNextItem(-1, LVNI_SELECTED); selected >= 0;
            selected = list.GetNextItem(selected, LVNI_SELECTED))
        {
            if (!selected) {
                continue;
            }

            const auto* entry = Entry(field, selected);

            if (!entry) {
                size_t index = static_cast<size_t>(selected - 1 - static_cast<int>(!!state.pinned));
                missingPages.insert(index / PageSize * PageSize);
            }
            else {
                keys.push_back(entry->key);
                size_t index = static_cast<size_t>(selected - 1);

                if (state.pinned && index == 0) {
                    continue;
                }

                index -= !!state.pinned;
                state.selectedRows.insert_or_assign(index, *entry);
                state.selectedEntry = *entry;
            }
        }
    }

    if (!missingPages.empty()) {
        state.selectionPending = true;

        for (auto offset : missingPages) {
            if (state.pending.size() >= 4) {
                break;
            }

            LoadPage(field, offset);
        }

        return false;
    }

    state.selectionPending = false;

    if (!all && keys.empty()) {
        updatingCategories = true;
        list.SetItemState(0, LVIS_SELECTED, LVIS_SELECTED);
        updatingCategories = false;
    }

    for (auto it = state.selectedRows.begin(); it != state.selectedRows.end();) {
        int position = static_cast<int>(it->first + 1 + !!state.pinned);

        if (all || !(list.GetItemState(position, LVIS_SELECTED) & LVIS_SELECTED)) {
            it = state.selectedRows.erase(it);
        }
        else {
            ++it;
        }
    }

    auto prior = std::find_if(constraints.begin(), constraints.end(), [field](const auto& selection) {
        return selection.field == FieldKey(field);
    });
    constraints.erase(prior, constraints.end());

    for (auto key : keys) {
        constraints.push_back({ FieldKey(field), key });
    }

    return true;
}

void CategoryBrowser::Refresh(api::Context& contextValue, const api::Library& selectedLibrary, std::string_view filter,
    std::function<void(mc_result)> reportValue, std::function<void()> retryValue,
    std::function<void(CategoryField)> selectionReadyValue, bool selectionUpdate, bool retrying,
    const std::array<std::string, 3>& revealNames) {
    // Returning to a tab reuses its selection context. Refresh still reads
    // fresh pages and validates selected keys against the new result.
    const bool sameScope = restoringView ||
        (context == &contextValue && library == &selectedLibrary && lastRefreshGeneration == categoryGeneration);
    restoringView = false;
    context = &contextValue;
    library = &selectedLibrary;
    report = std::move(reportValue);
    scheduleRetry = std::move(retryValue);
    selectionReady = std::move(selectionReadyValue);
    initialRetryPending = false;

    if (!retrying) {
        initialRetryCount = 0;
    }

    std::optional<CategoryField> clearedField;

    if (!retrying) {
        for (auto group = constraints.begin(); group != constraints.end();) {
            auto end = std::find_if(group, constraints.end(), [&](const auto& item) {
                return item.field != group->field;
            });

            if (end - group > 1) {
                for (auto field : { CategoryField::Genre, CategoryField::Artist, CategoryField::Album }) {
                    if (group->field != FieldKey(field)) {
                        continue;
                    }

                    const auto& state = State(field);
                    bool sameUpstream = state.selections.size() == static_cast<size_t>(group - constraints.begin()) &&
                        std::equal(state.selections.begin(), state.selections.end(), constraints.begin(),
                            [](const auto& a, const auto& b) {
                                return a.field == b.field && a.key == b.key;
                            });
                    bool selectedPinned = state.pinned && std::any_of(group, end, [&](const auto& item) {
                        return item.key == state.pinned->key;
                    });
                    size_t knownSelections = state.selectedRows.size() + static_cast<size_t>(selectedPinned);

                    if (!sameScope || !state.initialized || (!selectionUpdate && state.pinned) ||
                        state.search != filter || !sameUpstream || knownSelections != static_cast<size_t>(end - group))
                    {
                        clearedField = field;
                    }
                    break;
                }

                if (clearedField) {
                    constraints.erase(group, constraints.end());
                    break;
                }
            }

            group = end;
        }
    }

    const auto version = ++categoryGeneration;
    lastRefreshGeneration = version;

    for (auto field : { CategoryField::Artist, CategoryField::Album, CategoryField::Genre }) {
        auto& state = State(field);

        if (!retrying) {
            state.revealName = revealNames[static_cast<size_t>(field)];
        }

        auto current = std::find_if(constraints.begin(), constraints.end(), [field](const auto& selection) {
            return selection.field == FieldKey(field);
        });
        auto end = std::find_if(current, constraints.end(), [field](const auto& selection) {
            return selection.field != FieldKey(field);
        });
        std::optional<int64_t> selected;

        if (current != constraints.end()) {
            selected = current->key;
        }

        std::optional<api::CategoryEntry> oldSelection;

        if (state.selectedEntry && selected && state.selectedEntry->key == *selected) {
            oldSelection = state.selectedEntry;
        }

        for (const auto& row : state.selectedRows) {
            if (selected && row.second.key == *selected) {
                oldSelection = row.second;
                break;
            }
        }

        for (const auto& row : state.entries) {
            if (selected && row.second.key == *selected) {
                oldSelection = row.second;
                break;
            }
        }

        if (state.pinned && selected && state.pinned->key == *selected) {
            oldSelection = state.pinned;
        }

        std::vector<api::CategorySelection> upstream;
        upstream.assign(constraints.begin(), current);
        bool scopeUnchanged = state.initialized && sameScope && state.search == filter &&
            state.selections.size() == upstream.size() &&
            std::equal(
                state.selections.begin(), state.selections.end(), upstream.begin(), [](const auto& a, const auto& b) {
                    return a.field == b.field && a.key == b.key;
                });
        bool restoreMultiple = current != constraints.end() && end - current > 1 && scopeUnchanged && !state.pinned &&
            state.selectedRows.size() == static_cast<size_t>(end - current);
        auto previousSelectedRows = restoreMultiple ? state.selectedRows : decltype(state.selectedRows) {};
        size_t previousTotal = state.total;
        bool unchanged = selectionUpdate && !state.loading && state.validationPages.empty() && scopeUnchanged;
        state.pending.clear();
        state.retryPending.clear();
        state.retryCounts.clear();

        if (unchanged) {
            continue;
        }

        state.search = std::string(filter);
        state.selections = std::move(upstream);
        state.loading = true;
        state.selectionPending = false;
        api::RelatedCategoriesQuery query;
        query.field = FieldKey(field);
        auto nameFilter = wtl::Utf8(state.nameFilter);
        query.nameFilter = nameFilter;
        query.filter.trackFilter = state.search;
        query.filter.selections = EffectiveSelections(state.selections, field);
        query.anchorKey = selected;
        query.limit = PageSize;

        try {
            library->GetRelatedCategories(*context, query,
                [this, version, field, selected, clearedField, restoreMultiple, previousTotal,
                    previousSelectedRows = std::move(previousSelectedRows), oldSelection = std::move(oldSelection)](
                    mc_result result, api::CategoryPage page, std::string_view) mutable {
                    if (version != categoryGeneration) {
                        return;
                    }

                    auto& current = State(field);
                    current.loading = false;

                    if (result != MC_OK) {
                        InitialPageFailed(result);
                        return;
                    }

                    current.entries.clear();
                    current.selectedRows.clear();
                    current.validationPages.clear();
                    current.pending.clear();
                    current.failed.clear();
                    current.total = page.total;
                    current.initialized = true;
                    current.pinned = selected && !page.anchorIndex ? std::move(oldSelection) : std::nullopt;
                    bool invalidRestore = restoreMultiple && (current.total != previousTotal || !page.anchorIndex);

                    if (restoreMultiple) {
                        current.pinned.reset();
                    }

                    for (size_t i = 0; i < page.entries.size(); ++i) {
                        current.entries.emplace(i, std::move(page.entries[i]));
                    }

                    auto& list = List(field);
                    updatingCategories = true;
                    size_t rows = std::min<size_t>(page.total, INT_MAX - 2) + 1 + !!current.pinned;
                    list.SetItemCountEx(static_cast<int>(rows), LVSICF_NOSCROLL);
                    int selection = -1;

                    if (selected && page.anchorIndex && *page.anchorIndex < rows - 1) {
                        selection = static_cast<int>(*page.anchorIndex + 1);
                    }
                    else if (current.pinned) {
                        selection = 1;
                    }

                    list.SetItemState(-1, 0, LVIS_SELECTED | LVIS_FOCUSED);

                    if (restoreMultiple && !invalidRestore) {
                        current.selectedRows = std::move(previousSelectedRows);

                        for (const auto& [index, value] : current.selectedRows) {
                            auto loaded = current.entries.find(index);

                            if ((index < PageSize && loaded == current.entries.end()) ||
                                (loaded != current.entries.end() && loaded->second.key != value.key))
                            {
                                invalidRestore = true;
                                break;
                            }

                            int row = static_cast<int>(index + 1);
                            list.SetItemState(row, LVIS_SELECTED, LVIS_SELECTED);
                            current.validationPages.insert(index / PageSize * PageSize);
                        }

                        current.validationPages.erase(0);

                        if (!invalidRestore && !current.selectedRows.empty()) {
                            list.EnsureVisible(static_cast<int>(current.selectedRows.begin()->first + 1), FALSE);
                        }
                    }
                    else if (selection >= 0) {
                        list.SetItemState(selection, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
                        list.SetSelectionMark(selection);
                        list.EnsureVisible(selection, FALSE);
                    }

                    if (current.position) {
                        current.position->Restore(list);
                        current.position.reset();
                    }

                    updatingCategories = false;

                    if (invalidRestore) {
                        ResetSelection(field);
                    }

                    const wchar_t* title = field == CategoryField::Genre ? L"genres"
                        : field == CategoryField::Artist                 ? L"artists"
                                                                         : L"albums";
                    auto heading = L" " + Localize(title) + L" (" + std::to_wstring(page.total) + L" " +
                        Localize(L"visible") + L")";
                    if (!current.nameFilter.empty()) {
                        heading += L" (filter: '" + current.nameFilter + L"')";
                    }

                    Heading(field).SetWindowText(heading.c_str());
                    list.Invalidate(FALSE);
                    ValidateSelectionPages(field);
                    LoadVisible();
                    RevealCategory(field, version);

                    if ((current.selectionPending || clearedField == field) && selectionReady) {
                        selectionReady(field);
                    }
                });
        }
        catch (const api::Error& error) {
            state.loading = false;
            InitialPageFailed(error.Result());
        }
    }

    LoadVisible();
}

void CategoryBrowser::ResetSelection(CategoryField field) {
    auto& state = State(field);
    state.validationPages.clear();
    state.selectedRows.clear();
    state.selectionPending = false;
    auto first = std::find_if(constraints.begin(), constraints.end(), [field](const auto& selection) {
        return selection.field == FieldKey(field);
    });
    constraints.erase(first, constraints.end());
    auto& list = List(field);
    updatingCategories = true;
    list.SetItemState(-1, 0, LVIS_SELECTED | LVIS_FOCUSED);
    list.SetItemState(0, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
    updatingCategories = false;

    if (selectionReady) {
        selectionReady(field);
    }
}

void CategoryBrowser::ValidateSelectionPages(CategoryField field) {
    auto& state = State(field);

    for (auto offset : state.validationPages) {
        if (state.pending.size() >= 4) {
            break;
        }

        LoadPage(field, offset);
    }
}

void CategoryBrowser::LoadPage(CategoryField field, size_t offset) {
    auto& state = State(field);

    if (!context || !library || state.loading || offset >= state.total || state.pending.count(offset) ||
        state.failed.count(offset) || state.retryPending.count(offset) || state.entries.count(offset))
    {
        return;
    }

    api::RelatedCategoriesQuery query;
    query.field = FieldKey(field);
    auto nameFilter = wtl::Utf8(state.nameFilter);
    query.nameFilter = nameFilter;
    query.filter.trackFilter = state.search;
    query.filter.selections = EffectiveSelections(state.selections, field);
    query.offset = offset;
    query.limit = PageSize;
    const auto version = categoryGeneration;
    state.pending.insert(offset);

    try {
        library->GetRelatedCategories(*context, query,
            [this, version, field, offset](mc_result result, api::CategoryPage page, std::string_view) {
                if (version != categoryGeneration) {
                    return;
                }

                auto& current = State(field);
                current.pending.erase(offset);

                if (result != MC_OK) {
                    PageFailed(field, offset, result);
                    return;
                }

                if (page.total != current.total) {
                    // A library mutation shifted page boundaries; restart all scoped pages.
                    auto search = current.search;
                    auto onError = report;
                    auto retry = scheduleRetry;
                    auto onSelectionReady = selectionReady;
                    Refresh(
                        *context, *library, search, std::move(onError), std::move(retry), std::move(onSelectionReady));
                    return;
                }

                if (current.validationPages.count(offset)) {
                    auto first = current.selectedRows.lower_bound(offset);
                    auto last = current.selectedRows.lower_bound(offset + PageSize);

                    for (auto it = first; it != last; ++it) {
                        size_t local = it->first - offset;

                        if (local >= page.entries.size() || page.entries[local].key != it->second.key) {
                            ResetSelection(field);
                            return;
                        }
                    }

                    current.validationPages.erase(offset);
                }

                for (size_t i = 0; i < page.entries.size(); ++i) {
                    size_t index = offset + i;
                    int row = static_cast<int>(index + 1 + !!current.pinned);

                    if (List(field).GetItemState(row, LVIS_SELECTED) & LVIS_SELECTED) {
                        current.selectedRows.insert_or_assign(index, page.entries[i]);
                    }

                    current.entries.insert_or_assign(index, std::move(page.entries[i]));
                }

                current.retryCounts.erase(offset);
                auto& list = List(field);

                // Keep a bounded window of metadata around the viewport.
                size_t top =
                    static_cast<size_t>(std::max(0, list.GetTopIndex() - 1 - static_cast<int>(!!current.pinned)));
                size_t firstKept = top / PageSize > 3 ? (top / PageSize - 3) * PageSize : 0;
                size_t lastKept = (top / PageSize + 5) * PageSize;
                current.entries.erase(current.entries.begin(), current.entries.lower_bound(firstKept));
                current.entries.erase(current.entries.lower_bound(lastKept), current.entries.end());
                int first = static_cast<int>(offset + 1 + !!current.pinned);

                if (!page.entries.empty()) {
                    list.RedrawItems(first, first + static_cast<int>(page.entries.size()) - 1);
                }

                ValidateSelectionPages(field);

                if (current.selectionPending && current.validationPages.empty() && selectionReady) {
                    selectionReady(field);
                }

                LoadVisible();
            });
    }
    catch (const api::Error& error) {
        state.pending.erase(offset);
        PageFailed(field, offset, error.Result());
    }
}

void CategoryBrowser::PageFailed(CategoryField field, size_t offset, mc_result error) {
    auto& state = State(field);
    constexpr unsigned maxRetries = 5;

    if ((error == MC_ERROR_BUSY || error == MC_ERROR_QUEUE_FULL) && state.retryCounts[offset]++ < maxRetries) {
        state.retryPending.insert(offset);
        scheduleRetry();
        return;
    }

    state.retryCounts.erase(offset);
    state.failed.insert(offset);

    if (state.selectionPending || state.validationPages.count(offset)) {
        ResetSelection(field);
    }

    report(error);
}

void CategoryBrowser::InitialPageFailed(mc_result error) {
    constexpr unsigned maxRetries = 5;

    if ((error == MC_ERROR_BUSY || error == MC_ERROR_QUEUE_FULL) && initialRetryCount < maxRetries) {
        if (!initialRetryPending) {
            initialRetryPending = true;
            ++initialRetryCount;
            scheduleRetry();
        }

        return;
    }

    report(error);
}

void CategoryBrowser::RevealCategories(const std::array<std::string, 3>& names) {
    for (auto field : { CategoryField::Genre, CategoryField::Artist, CategoryField::Album }) {
        auto& state = State(field);
        state.revealName = names[static_cast<size_t>(field)];

        if (state.initialized && !state.loading) {
            RevealCategory(field, categoryGeneration);
        }
    }
}

void CategoryBrowser::RevealCategory(CategoryField field, size_t version) {
    const auto& state = State(field);
    const auto& name = state.revealName;

    if (name.empty()) {
        return;
    }

    const auto cached = std::find_if(state.entries.begin(), state.entries.end(), [&](const auto& entry) {
        return entry.second.value == name;
    });

    if (cached != state.entries.end()) {
        List(field).EnsureVisible(static_cast<int>(cached->first + 1 + !!state.pinned), FALSE);
        LoadVisible();
        return;
    }

    std::string pattern = "^";

    for (char ch : name) {
        if (std::string_view(R"(\.^$|()[]{}*+?)").find(ch) != std::string_view::npos) {
            pattern += '\\';
        }

        pattern += ch;
    }

    pattern += '$';

    api::CategoryNameQuery lookup;
    lookup.field = FieldKey(field);
    lookup.nameFilter = pattern;
    lookup.nameMatchMode = MC_TRACK_SEARCH_REGEX;
    lookup.limit = PageSize;

    try {
        library->FilterCategoriesByName(
            *context, lookup, [this, field, version](mc_result result, api::CategoryPage page, std::string_view) {
                if (version != categoryGeneration || result == MC_ERROR_CANCELLED) {
                    return;
                }

                if (result != MC_OK) {
                    report(result);
                    return;
                }

                const auto& name = State(field).revealName;
                auto entry = std::find_if(page.entries.begin(), page.entries.end(), [&](const auto& item) {
                    return item.value == name;
                });

                if (entry == page.entries.end()) {
                    return;
                }

                api::RelatedCategoriesQuery query;
                query.field = FieldKey(field);
                query.anchorKey = entry->key;
                query.limit = 1;

                try {
                    library->GetRelatedCategories(*context, query,
                        [this, field, version](mc_result status, api::CategoryPage anchored, std::string_view) {
                            if (version != categoryGeneration || status == MC_ERROR_CANCELLED) {
                                return;
                            }

                            if (status != MC_OK) {
                                report(status);
                                return;
                            }

                            auto& list = List(field);

                            if (anchored.anchorIndex && list.GetItemCount() > 1 &&
                                *anchored.anchorIndex < static_cast<size_t>(list.GetItemCount() - 1))
                            {
                                list.EnsureVisible(static_cast<int>(*anchored.anchorIndex + 1), FALSE);
                                LoadVisible();
                            }
                        });
                }
                catch (const api::Error& error) {
                    report(error.Result());
                }
            });
    }
    catch (const api::Error& error) {
        report(error.Result());
    }
}

void CategoryBrowser::RetryPages() {
    if (initialRetryPending && context && library) {
        auto search = states[0].search;
        auto onError = report;
        auto retry = scheduleRetry;
        auto onSelectionReady = selectionReady;
        Refresh(
            *context, *library, search, std::move(onError), std::move(retry), std::move(onSelectionReady), false, true);
        return;
    }

    for (auto field : { CategoryField::Genre, CategoryField::Artist, CategoryField::Album }) {
        auto& state = State(field);
        state.retryPending.clear();
        ValidateSelectionPages(field);

        if (state.selectionPending && state.validationPages.empty() && selectionReady) {
            selectionReady(field);
        }
    }

    LoadVisible();
}

void CategoryBrowser::LoadVisible() {
    for (auto field : { CategoryField::Genre, CategoryField::Artist, CategoryField::Album }) {
        auto& state = State(field);
        auto& list = List(field);

        if (state.loading || !list.IsWindowVisible() || !state.total) {
            continue;
        }

        int top = std::max(0, list.GetTopIndex() - 1 - static_cast<int>(!!state.pinned));
        int last = top + std::max(1, list.GetCountPerPage());
        size_t firstPage = static_cast<size_t>(top) / PageSize * PageSize;

        for (size_t offset = firstPage; offset < state.total && offset <= static_cast<size_t>(last); offset += PageSize)
        {
            LoadPage(field, offset);
        }
    }
}
