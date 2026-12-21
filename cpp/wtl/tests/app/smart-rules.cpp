#include "app/dialogs/smart-rules.h"
#include "app/dialogs/smart-rule-rows.h"
#include "app/library/track-selection.h"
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

    api::TrackPredicateQuerySchema Schema() {
        api::TrackPredicateQuerySchema schema;
        schema.fields = { { "future_text", MC_PRED_FIELD_TEXT }, { "rating", MC_PRED_FIELD_RATING },
            { "last_played", MC_PRED_FIELD_TIMESTAMP } };
        schema.tests = {
            { MC_PRED_FIELD_TEXT, MC_PRED_EQ, MC_OPERAND_TEXT },
            { MC_PRED_FIELD_RATING, MC_PRED_GE, MC_OPERAND_RATING, 0, 5 },
            { MC_PRED_FIELD_TIMESTAMP, MC_PRED_BEFORE, MC_OPERAND_UTC_SECONDS, 0, INT64_MAX },
            { MC_PRED_FIELD_TIMESTAMP, MC_PRED_OLDER_THAN_DAYS, MC_OPERAND_DAYS, 1, 36500 },
            { MC_PRED_FIELD_TIMESTAMP, MC_PRED_IS_MISSING, MC_OPERAND_NONE },
        };
        schema.orders = { MC_TRACK_SEARCH_ALBUM, MC_TRACK_SEARCH_LAST_PLAYED_ASC };
        return schema;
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
        DestroyWindow(dialog);
    }
}

int main() {
    using P = api::Predicate;
    auto schema = Schema();
    CheckScrolling(schema);
    smart::Draft draft;
    const smart::Rule* error = nullptr;
    api::TrackPredicateQuery output;
    auto valid = [&] {
        return !draft.Build(schema, output, error);
    };

    auto first = draft.Add(nullptr, false, schema);
    Check(first->field == "future_text" && !valid() && error == first, "unknown field with known input type");
    first->value = "X";
    Check(valid(), "new field");
    auto nested = draft.Add(draft.root.get(), true, schema);
    Check(!valid() && error == nested && draft.root->children.front().get() == first, "stable row identity");

    api::TrackPredicateQuery saved {
        P::AllOf({ P::AtLeast("rating", 4),
            P::Not(P::AnyOf({ P::Equals("tag:mood", "%_\xe2\x98\x85"), P::Equals("future_text", "Test") })),
            { MC_PRED_BEFORE, "last_played", {}, 1751797485 } }),
        MC_TRACK_SEARCH_LAST_PLAYED_ASC, 50
    };
    draft.Load(saved, schema);
    Check(valid() && output.order == saved.order && output.maxTracks == 50, "order and limit round trip");
    auto& negated = output.predicate.children[1];
    Check(negated.op == MC_PRED_NOT && negated.children.size() == 1 && negated.children.front().op == MC_PRED_ANY &&
            negated.children.front().children.front().text == "%_\xe2\x98\x85",
        "negated group and missing tag key");
    Check(output.predicate.children.back().number == 1751797485, "exact UTC timestamp");

    auto& date = *draft.root->children.back();
    date.SetTest(schema, MC_PRED_OLDER_THAN_DAYS);
    Check(!valid() && error == &date && date.value.empty(), "absolute timestamp cannot become days");
    for (auto value : { "0", "-1", "90.5", "36501", "12345678901234567890" }) {
        date.value = value;
        Check(!valid(), "strict day bounds");
    }
    date.value = "90";
    Check(valid() && output.predicate.children.back().number == 90, "relative days");
    date.SetTest(schema, MC_PRED_IS_MISSING);
    Check(valid() && date.value.empty() && !output.predicate.children.back().number, "missing has no value");

    draft.limit = std::to_string(INT32_MAX);
    Check(valid(), "maximum track limit");
    draft.limit = std::to_string(int64_t(INT32_MAX) + 1);
    Check(!valid(), "limit bounds");
    draft.limited = false;
    Check(valid() && !output.maxTracks, "disabled limit");
    schema.orders.pop_back();
    Check(!valid(), "unsupported saved order");

    schema = Schema();
    draft.Load({ P::MatchAll() }, schema);
    Check(draft.Unfiltered() && valid() && output.predicate.op == MC_PRED_MATCH_ALL, "reopen without filters");
    auto leaf = draft.Add(nullptr, true, schema);
    auto group = draft.root->children.front().get();
    Check(draft.root->children.size() == 1 && !draft.Unfiltered(), "first filter replaces match all");
    Check(draft.Remove(group, leaf) == group && !valid() && error == group, "empty nested group needs a rule");
    draft.root->negations = 1;
    draft.Remove(draft.root.get(), group);
    Check(draft.Unfiltered() && valid() && output.predicate.op == MC_PRED_MATCH_ALL, "remove final filter");

    draft.Load({ P::Not(P::MatchAll()) }, schema);
    Check(!draft.Unfiltered() && valid() && output.predicate.op == MC_PRED_NOT, "preserve negated match all");
    draft.Add(nullptr, false, schema);
    Check(draft.root->children.size() == 2 && draft.root->children.front()->negations == 1,
        "adding a sibling preserves a negated root");
    draft.Load({ P::AtLeast("rating", 4) }, schema);
    draft.Remove(nullptr, draft.root.get());
    Check(draft.Unfiltered() && valid(), "remove a standalone SDK rule");
    draft.Load({ P::AllOf({}) }, schema);
    Check(!valid(), "an invalid saved group never implies all tracks");

    PlaylistSelection selection { { 1 }, "0" };
    api::PlaylistEntry entry { 1, "Example", 0 };
    Check(selection.Accepts(entry), "ordinary playlist accepts matching source");
    entry.kind = MC_PLAYLIST_SMART;
    Check(!selection.Accepts(entry), "computed playlist rejects manual drops");
}
