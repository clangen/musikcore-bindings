#include "tests/fixture.h"
#include "app/dialogs/smart-rule-rows.h"
#include "app/library/track-selection.h"
#include "app/navigation/navigation.h"
#include "resources/resources.h"
#include <commctrl.h>
#include <stdexcept>

namespace api = musik::core::api;

namespace {
    void Check(bool ok, const char* description) {
        if (!ok) {
            throw std::runtime_error(description);
        }
    }

    void CheckTabView() {
        Navigation navigation;
        navigation.Browse(1);
        navigation.SelectSource(12);
        navigation.selectedPlaylist = 5;
        navigation.RememberTabView();
        navigation.Browse(2);
        navigation.RestoreTabView(9);
        Check(navigation.selectedPlaylist == 9 && !navigation.showQueue, "playlist IDs stay local to each tab");

        navigation.selectedPlaylist = 0;
        navigation.showQueue = true;
        navigation.RememberTabView();
        navigation.Browse(1);
        navigation.RestoreTabView(5);
        Check(navigation.ActiveRow() == Navigation::NowPlayingRow && !navigation.selectedPlaylist,
            "Now Playing overrides the previous playlist");
        Check(navigation.SelectedSource() == 12, "Now Playing leaves the library scope alone");

        navigation.RememberTabView();
        navigation.Browse(2);
        navigation.RestoreTabView(0);
        Check(navigation.showQueue, "Now Playing follows the user to a new tab");

        navigation.showQueue = false;
        navigation.RememberTabView();
        navigation.Browse(1);
        navigation.RestoreTabView(5);
        Check(navigation.ActiveRow() == 1 && !navigation.SelectedSource() && !navigation.selectedPlaylist,
            "All tracks follows the user back to a scoped tab");
    }

    void CheckPlaylistOrder() {
        Navigation navigation;
        navigation.sidebar.Attach(CreateWindowW(L"LISTBOX", L"", WS_POPUP | LBS_HASSTRINGS, 0, 0, 240, 600, nullptr,
            nullptr, GetModuleHandleW(nullptr), nullptr));
        navigation.search.Attach(
            CreateWindowW(L"EDIT", L"", WS_POPUP, 0, 0, 240, 30, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr));
        Check(navigation.sidebar.IsWindow() && navigation.search.IsWindow(), "create sidebar controls");

        navigation.sourceEntries = { { 0, L"Music files" } };
        navigation.playlists = {
            { 1, "Zulu", {} },
            { 2, "Night", 0, MC_PLAYLIST_SMART },
            { 3, "alpha", {} },
            { 4, "Zebra", {}, MC_PLAYLIST_SMART },
            { 5, "Echo", 0 },
            { 6, "bravo", {}, MC_PLAYLIST_SMART },
        };
        navigation.selectedPlaylist = 4;
        auto order = [&] {
            navigation.Rebuild();
            std::vector<int64_t> ids;
            for (const auto& row : navigation.sidebarRows) {
                if (row.playlistId) {
                    ids.push_back(row.playlistId);
                }
            }
            return ids;
        };

        Check(order() == std::vector<int64_t> { 6, 2, 4, 3, 5, 1 }, "smart first, then manual, each alphabetical");
        navigation.playlists[3].name = "Autumn";
        Check(order() == std::vector<int64_t> { 4, 6, 2, 3, 5, 1 }, "renamed playlist moves within its group");
        Check(navigation.PlaylistIndex(navigation.sidebar.GetCurSel()) == 3, "selection follows the renamed playlist");

        navigation.SelectSource(0);
        Check(order() == std::vector<int64_t> { 2, 5, 4, 6, 3, 1 }, "source and global sections sort independently");

        navigation.selectedPlaylist = 0;
        navigation.Rebuild();
        const int sourceRow = navigation.sidebar.GetCurSel();
        navigation.search.SetWindowText(L"test");
        navigation.Rebuild();
        Check(navigation.sidebar.GetCurSel() == sourceRow, "searching within a source keeps it selected");

        navigation.SelectSource(std::nullopt);
        navigation.searchVisible = true;
        navigation.Rebuild();
        navigation.Rebuild();
        Check(navigation.sidebar.GetCurSel() == -1, "background refresh leaves the search editor active");
        navigation.searchVisible = false;
        navigation.Rebuild();
        Check(navigation.sidebar.GetCurSel() == Navigation::SearchRow, "a committed search selects its results");
        navigation.showQueue = true;
        navigation.Rebuild();
        Check(navigation.sidebar.GetCurSel() == Navigation::NowPlayingRow, "a saved query does not override the queue");
        navigation.showQueue = false;
        navigation.search.SetWindowText(L"");
        navigation.Rebuild();
        Check(navigation.sidebar.GetCurSel() == 1, "clearing the search restores All tracks");

        // Windows selects the row before the app updates the library scope.
        // Without source playlists, the list contents stay exactly the same.
        navigation.sidebar.SetWindowPos(
            HWND_BOTTOM, -32000, -32000, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
        navigation.playlists.clear();
        navigation.writable = true;
        navigation.Rebuild();
        navigation.sidebar.SetCurSel(sourceRow);
        ValidateRect(navigation.sidebar, nullptr);
        navigation.SelectSource(0);
        navigation.Rebuild();
        Check(navigation.CanAddPlaylist(sourceRow) && GetUpdateRect(navigation.sidebar, nullptr, FALSE),
            "selecting a source repaints its add button even when the labels stay the same");
        navigation.sidebar.SetCurSel(1);
        ValidateRect(navigation.sidebar, nullptr);
        navigation.SelectSource(std::nullopt);
        navigation.Rebuild();
        Check(!navigation.CanAddPlaylist(sourceRow) && GetUpdateRect(navigation.sidebar, nullptr, FALSE),
            "returning to All tracks clears the source add button");
        navigation.search.DestroyWindow();
        navigation.sidebar.DestroyWindow();
    }

    void CheckComboBoxUpdate(HWND dialog) {
        const auto combo = GetDlgItem(dialog, IDC_ORDER);
        {
            wtl::ComboBoxUpdate orders(combo);
            orders.Add(L"Album", MC_TRACK_SEARCH_ALBUM, false);
            orders.Add(L"Title", MC_TRACK_SEARCH_TITLE, true);
        }

        const auto selection = SendMessageW(combo, CB_GETCURSEL, 0, 0);
        Check(selection == 1 && SendMessageW(combo, CB_GETITEMDATA, selection, 0) == MC_TRACK_SEARCH_TITLE,
            "batch retains selected item and sort order");
        Check((GetWindowLongPtrW(combo, GWL_STYLE) & WS_VISIBLE) != 0, "batch restores redraw before parent is shown");

        ShowWindow(combo, SW_HIDE);
        {
            wtl::ComboBoxUpdate orders(combo);
            orders.Add(L"Album", MC_TRACK_SEARCH_ALBUM, true);
        }
        Check(SendMessageW(combo, CB_GETCOUNT, 0, 0) == 1, "rebind replaces stale choices");
        Check(!(GetWindowLongPtrW(combo, GWL_STYLE) & WS_VISIBLE), "batch leaves hidden combo hidden");
        ShowWindow(combo, SW_SHOWNA);
    }

    void CheckScrolling(const api::TrackPredicateQuerySchema& schema) {
        INITCOMMONCONTROLSEX controls { sizeof(controls), ICC_DATE_CLASSES };
        InitCommonControlsEx(&controls);
        auto dialog = CreateDialogW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDD_SMART_PLAYLIST), nullptr, nullptr);
        Check(dialog != nullptr, "create editor");
        CheckComboBoxUpdate(dialog);
        auto viewport = GetDlgItem(dialog, IDC_RULES);
        smart::RuleRows rows;
        rows.Initialize(dialog);
        smart::Draft draft;
        for (int i = 0; i < 11; ++i) {
            draft.Add(draft.root.get(), false, schema);
        }
        rows.Populate(draft, schema);

        // Sending scroll commands alone misses a STATIC control that lets
        // mouse clicks pass through its scrollbar to the parent dialog.
        RECT panel {};
        GetWindowRect(viewport, &panel);
        auto point = MAKELPARAM(panel.right - 2, (panel.bottom + panel.top) / 2);
        Check(SendMessageW(viewport, WM_NCHITTEST, 0, point) == HTVSCROLL, "scrollbar accepts clicks");
        SendMessageW(viewport, WM_VSCROLL, SB_BOTTOM, 0);
        Check(GetScrollPos(viewport, SB_VERT) > 0, "scroll through rule rows");
        Check(!GetWindow(viewport, GW_CHILD), "inactive rules allocate no child windows");

        auto click = [&](int x, int y) {
            RECT units { 0, 0, x, y };
            MapDialogRect(dialog, &units);
            auto point = MAKELPARAM(units.right, units.bottom);
            SendMessageW(viewport, WM_LBUTTONDOWN, MK_LBUTTON, point);
            SendMessageW(viewport, WM_LBUTTONUP, 0, point);
        };

        // The header remains interactive after scrolling. An added rule
        // should be revealed in the last slot and the text editor reused.
        click(12, 10);
        Check(draft.root->negations == 1, "Not precedes the outer group");
        click(175, 10);
        Check(draft.root->children.size() == 12, "outer group remains pinned");
        click(275, 150);
        auto input = GetDlgItem(viewport, IDC_VALUE);
        Check(input != nullptr, "activate value in scrolled row");
        SetWindowTextW(input, L"last");
        Check(draft.root->children.back()->value == "last", "update the visible rule");
        SendMessageW(viewport, WM_VSCROLL, SB_TOP, 0);
        click(275, 30);
        Check(GetDlgItem(viewport, IDC_VALUE) == input, "reuse value input");
        SetWindowTextW(input, L"first");
        Check(draft.root->children.front()->value == "first" && draft.root->children.back()->value == "last",
            "scrolling keeps values in their own rows");

        // Tab past Remove to the next row's leading Not checkbox.
        SendMessageW(input, WM_KEYDOWN, VK_TAB, 0);
        SendMessageW(viewport, WM_KEYDOWN, VK_TAB, 0);
        SendMessageW(viewport, WM_KEYDOWN, VK_SPACE, 0);
        Check(draft.root->children[1]->negations == 1, "tab to Not");
        SendMessageW(viewport, WM_KEYDOWN, VK_UP, 0);
        SendMessageW(viewport, WM_KEYDOWN, VK_SPACE, 0);
        Check(draft.root->children.front()->negations == 1, "move up in the same column");
        click(275, 50);
        SetWindowTextW(input, L"second");
        SendMessageW(input, WM_KEYDOWN, VK_ESCAPE, 0);
        Check(draft.root->children[1]->value == "second" && !(GetWindowLongPtrW(input, GWL_STYLE) & WS_VISIBLE),
            "escape leaves the inline editor");

        SendMessageW(viewport, WM_VSCROLL, SB_BOTTOM, 0);

        draft.root->children.resize(1);
        rows.Populate(draft, schema);
        RECT compact {}, save {};
        GetWindowRect(viewport, &compact);
        GetWindowRect(GetDlgItem(dialog, IDOK), &save);
        Check(GetScrollPos(viewport, SB_VERT) == 0 && compact.bottom < panel.bottom && compact.bottom <= save.top,
            "removing rows resets scrolling and clears the footer");
        draft.Load(smart::test::NestedQuery(), schema);
        rows.Populate(draft, schema);
        api::TrackPredicateQuery saved;
        const smart::Rule* invalid = nullptr;
        Check(!draft.Build(schema, saved, invalid) && saved.order == MC_TRACK_SEARCH_TITLE && saved.maxTracks == 5 &&
                saved.predicate.children.front().children.front().field == "tag:MissingKey" &&
                saved.predicate.children[1].op == MC_PRED_ANY && saved.predicate.children.back().number == 2000000001,
            "Carbon and WTL display the same playlist without losing nested rules");
        DestroyWindow(dialog);
    }
}

int main() {
    CheckTabView();
    CheckPlaylistOrder();
    CheckScrolling(smart::test::Schema());

    PlaylistSelection selection { { 1 }, "0" };
    api::PlaylistEntry entry { 1, "Example", 0 };
    Check(selection.Accepts(entry), "ordinary playlist accepts matching source");
    entry.kind = MC_PLAYLIST_SMART;
    Check(!selection.Accepts(entry), "computed playlist rejects manual drops");
}
