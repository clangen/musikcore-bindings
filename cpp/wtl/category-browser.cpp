#include "category-browser.h"
#include "text.h"
#include <algorithm>
#include <climits>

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
    auto found = state.entries.find(index);
    return found == state.entries.end() ? nullptr : &found->second;
}

bool CategoryBrowser::Select(CategoryField field, int row) {
    if (row == 0) {
        auto current = std::find_if(constraints.begin(), constraints.end(), [field](const auto& selection) {
            return selection.field == FieldKey(field);
        });
        constraints.erase(current, constraints.end());
        return true;
    }
    const auto* entry = Entry(field, row);
    if (!entry) {
        State(field).requestedSelection = row;
        LoadVisible();
        return false;
    }
    State(field).requestedSelection = -1;
    State(field).selectedEntry = *entry;
    auto prior = std::find_if(constraints.begin(), constraints.end(), [field](const auto& selection) {
        return selection.field == FieldKey(field);
    });
    constraints.erase(prior, constraints.end());
    constraints.push_back({ FieldKey(field), entry->key });
    return true;
}

void CategoryBrowser::Refresh(api::Context& contextValue, const api::Library& library, std::string_view filter,
    std::function<void(mc_result)> reportValue, std::function<void()> retryValue, bool retrying) {
    context = &contextValue;
    catalog = &library;
    report = std::move(reportValue);
    scheduleRetry = std::move(retryValue);
    initialRetryPending = false;
    if (!retrying) {
        initialRetryCount = 0;
    }
    const auto version = ++categoryGeneration;
    for (auto field : { CategoryField::Artist, CategoryField::Album, CategoryField::Genre }) {
        auto& state = State(field);
        auto current = std::find_if(constraints.begin(), constraints.end(), [field](const auto& selection) {
            return selection.field == FieldKey(field);
        });
        std::optional<int64_t> selected;
        if (current != constraints.end()) {
            selected = current->key;
        }
        std::optional<api::CategoryEntry> oldSelection;
        if (state.selectedEntry && selected && state.selectedEntry->key == *selected) {
            oldSelection = state.selectedEntry;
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
        state.search = std::string(filter);
        state.selections.clear();
        for (auto it = constraints.begin(); it != current; ++it) {
            state.selections.push_back(*it);
        }
        state.loading = true;
        state.retryPending.clear();
        state.retryCounts.clear();
        state.requestedSelection = -1;
        api::RelatedCategoriesQuery query;
        query.field = FieldKey(field);
        query.filter.trackFilter = state.search;
        query.filter.selections = state.selections;
        query.anchorKey = selected;
        query.limit = PageSize;
        try {
            api::GetRelatedCategories(*context, *catalog, query,
                [this, version, field, selected, oldSelection = std::move(oldSelection)](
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
                    current.pending.clear();
                    current.failed.clear();
                    current.total = page.total;
                    current.pinned = selected && !page.anchorIndex ? std::move(oldSelection) : std::nullopt;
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
                    if (selection >= 0) {
                        list.SetItemState(selection, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
                        list.SetSelectionMark(selection);
                        list.EnsureVisible(selection, FALSE);
                    }
                    updatingCategories = false;
                    const wchar_t* title = field == CategoryField::Genre ? L"Genres"
                        : field == CategoryField::Artist                 ? L"Artists"
                                                                         : L"Albums";
                    auto heading = L" " + std::wstring(title) + L" (" + std::to_wstring(page.total) + L" visible)";
                    Heading(field).SetWindowText(heading.c_str());
                    list.Invalidate(FALSE);
                    LoadVisible();
                });
        }
        catch (const api::Error& error) {
            state.loading = false;
            InitialPageFailed(error.Result());
        }
    }
}

void CategoryBrowser::LoadPage(CategoryField field, size_t offset) {
    auto& state = State(field);
    if (!context || !catalog || state.loading || offset >= state.total || state.pending.count(offset) ||
        state.failed.count(offset) || state.retryPending.count(offset) || state.entries.count(offset))
    {
        return;
    }
    api::RelatedCategoriesQuery query;
    query.field = FieldKey(field);
    query.filter.trackFilter = state.search;
    query.filter.selections = state.selections;
    query.offset = offset;
    query.limit = PageSize;
    const auto version = categoryGeneration;
    state.pending.insert(offset);
    try {
        api::GetRelatedCategories(*context, *catalog, query,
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
                    // A catalog mutation shifted page boundaries; restart all scoped pages.
                    auto search = current.search;
                    auto onError = report;
                    auto retry = scheduleRetry;
                    Refresh(*context, *catalog, search, std::move(onError), std::move(retry));
                    return;
                }
                for (size_t i = 0; i < page.entries.size(); ++i) {
                    current.entries.insert_or_assign(offset + i, std::move(page.entries[i]));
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
                int selected = current.requestedSelection;
                if (selected >= 0 && Entry(field, selected)) {
                    current.requestedSelection = -1;
                    list.SetItemState(selected, 0, LVIS_SELECTED | LVIS_FOCUSED);
                    list.SetItemState(selected, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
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

void CategoryBrowser::RetryPages() {
    if (initialRetryPending && context && catalog) {
        auto search = states[0].search;
        auto onError = report;
        auto retry = scheduleRetry;
        Refresh(*context, *catalog, search, std::move(onError), std::move(retry), true);
        return;
    }
    for (auto& state : states) {
        state.retryPending.clear();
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
