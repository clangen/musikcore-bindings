#include "app/main-window.h"

void MainWindow::QueueCategorySelection(CategoryField field, int row) {
    auto& pending = categorySelectionChanges[static_cast<size_t>(field)];

    if (!pending) {
        pending = row;
        PostMessage(ApplyCategorySelection, static_cast<WPARAM>(field));
    }
    else if (row >= 0) {
        pending = row;
    }
}

LRESULT CALLBACK MainWindow::CategoryTyping(HWND window, UINT message, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR data) {
    auto& self = *reinterpret_cast<MainWindow*>(data);

    if (message == WM_CHAR && !(GetKeyState(VK_CONTROL) & 0x8000) &&
        self.categories.TypeFilter(CategoryFor(::GetDlgCtrlID(window)), static_cast<wchar_t>(w)))
    {
        self.trackList.ResetLibrarySort();
        auto field = CategoryFor(::GetDlgCtrlID(window));
        self.categories.ResolveFilter(field, [&self] {
            self.RefreshCategories();
            self.Refresh();
        });
        return 0;
    }

    return DefSubclassProc(window, message, w, l);
}

LRESULT MainWindow::OnCategoryClick(int, LPNMHDR header, BOOL&) {
    auto* click = reinterpret_cast<NMITEMACTIVATE*>(header);

    if (click->iItem == 0 && !navigation.showQueue && !navigation.selectedPlaylist) {
        QueueCategorySelection(CategoryFor(header->idFrom), 0);
    }

    return 0;
}

LRESULT MainWindow::OnCategoryChanged(int, LPNMHDR header, BOOL&) {
    if (categories.updatingCategories || navigation.showQueue || navigation.selectedPlaylist) {
        return 0;
    }

    int row = -1;

    if (header->code == LVN_ODSTATECHANGED) {
        auto* change = reinterpret_cast<NMLVODSTATECHANGE*>(header);

        if (!((change->uOldState ^ change->uNewState) & LVIS_SELECTED)) {
            return 0;
        }
    }
    else {
        auto* change = reinterpret_cast<NMLISTVIEW*>(header);

        if (!(change->uChanged & LVIF_STATE) || !((change->uOldState ^ change->uNewState) & LVIS_SELECTED)) {
            return 0;
        }

        if (change->uNewState & LVIS_SELECTED) {
            row = change->iItem;
        }
    }

    QueueCategorySelection(CategoryFor(header->idFrom), row);
    return 0;
}

LRESULT MainWindow::OnApplyCategorySelection(UINT, WPARAM value, LPARAM, BOOL&) {
    auto field = static_cast<CategoryField>(value);
    auto row = std::exchange(categorySelectionChanges[static_cast<size_t>(field)], std::nullopt);

    if (!row || closing || navigation.showQueue || navigation.selectedPlaylist) {
        return 0;
    }

    if (*row == 0) {
        categorySelectionChanges = {};
        categories.constraints.clear();
        categories.ClearFilters();
        categories.updatingCategories = true;

        for (HWND window : { categories.genres.m_hWnd, categories.artists.m_hWnd, categories.albums.m_hWnd }) {
            CListViewCtrl list(window);
            list.SetItemState(-1, 0, LVIS_SELECTED | LVIS_FOCUSED);
            list.SetItemState(0, LVIS_SELECTED, LVIS_SELECTED);
        }

        categories.updatingCategories = false;

        if (this->ResetTrackSearch()) {
            RebuildSidebar();
        }

        trackList.ResetLibrarySort();
        RefreshCategories();
        Refresh();
    }
    else if (categories.Select(field, *row)) {
        trackList.ResetLibrarySort();
        RefreshCategories(true);
        Refresh();
    }

    return 0;
}

void MainWindow::RefreshCategories(bool selectionUpdate, int64_t revealTrack) {
    if (!session.musikcore || !library) {
        return;
    }

    int length = navigation.search.GetWindowTextLength();
    std::wstring input(length + 1, L'\0');
    navigation.search.GetWindowText(input.data(), length + 1);
    input.resize(length);
    categories.Refresh(
        *session.musikcore, *library, wtl::Utf8(input),
        [this](mc_result error) {
            Report(error);
        },
        [this] {
            SetTimer(CategoryRetryTimer, CategoryRetryMs);
        },
        [this](CategoryField field) {
            QueueCategorySelection(field, -1);
        },
        selectionUpdate, false,
        revealTrack && revealTrack == transport.playingId
            ? std::array { transport.playingGenre, transport.playingArtist, transport.playingAlbum }
            : std::array<std::string, 3> {});
}
