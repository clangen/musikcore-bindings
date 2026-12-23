#include "layout/dock-guide.h"
#include "layout/display-scale.h"
#include "theme/theme.h"
#include <objidl.h>
#include <gdiplus.h>
#undef NDEBUG
#include <cassert>

namespace {
    enum class Pane { Main, Side, Bottom };
    using Tree = wtl::DockTree<Pane, Pane::Main, 3>;

    void CheckTreeCopy() {
        Tree original;
        original.Arrange({ 0, 0, 800, 600 });
        assert(original.Move(Pane::Side, Pane::Main, wtl::DockEdge::Left, { 150, 0 }));
        // A snapshot taken before arrangement keeps the pending pane size.
        Tree proposal = original;
        proposal.Arrange({ 0, 0, 800, 600 });
        assert(proposal.Bounds(Pane::Side).right == 150);
        assert(original.Bounds(Pane::Side).right == 0);
        assert(proposal.Move(Pane::Bottom, Pane::Side, wtl::DockEdge::Bottom));
        proposal.Arrange({ 0, 0, 800, 600 });
        assert(!original.Contains(Pane::Bottom));
        RECT before = proposal.Bounds(Pane::Bottom);
        original = std::move(proposal);
        original.Arrange({ 0, 0, 800, 600 });
        RECT after = original.Bounds(Pane::Bottom);
        assert(EqualRect(&before, &after));
    }

    void CheckGuide(HWND frame) {
        using wtl::DockEdge;
        wtl::DockGuide guide;
        const auto scale = wtl::DisplayScale::For(frame);
        const RECT pane { 100, 100, 700, 500 };
        std::optional<DockEdge> hit;
        bool root = false;
        const auto preview = [&](DockEdge edge, bool outer) {
            hit = edge;
            root = outer;
            return RECT { 100, 100, 400, 500 };
        };

        // Test explicit targets before the pane's implicit edge.
        guide.Show(frame, { 400 - scale.Pixels(29), 300 }, L"Panel", pane, DockEdge::Top, preview);
        assert(hit == DockEdge::Left && !root);
        guide.Show(frame, { 400, scale.Pixels(21) }, L"Panel", pane, std::nullopt, preview);
        assert(hit == DockEdge::Top && root);
        guide.Show(frame, { 699, 300 }, L"Panel", pane, DockEdge::Right, preview);
        assert(hit == DockEdge::Right && !root);

        // Neither the guide nor the badge can consume the mouse or focus.
        struct Windows {
            HWND frame;
            std::vector<HWND> guides;
        } windows { frame };
        EnumThreadWindows(
            GetCurrentThreadId(),
            [](HWND hwnd, LPARAM data) -> BOOL {
                auto& list = *reinterpret_cast<Windows*>(data);
                if (GetWindow(hwnd, GW_OWNER) == list.frame && IsWindowVisible(hwnd)) {
                    list.guides.push_back(hwnd);
                }
                return TRUE;
            },
            reinterpret_cast<LPARAM>(&windows));
        assert(windows.guides.size() == 2);
        for (const auto popup : windows.guides) {
            const auto style = GetWindowLongPtrW(popup, GWL_EXSTYLE);
            constexpr auto overlay = WS_EX_TRANSPARENT | WS_EX_LAYERED | WS_EX_NOACTIVATE;
            assert((style & overlay) == overlay);
        }
        hit.reset();
        guide.Show(frame, { 400, 300 }, L"Panel", pane, std::nullopt, preview);
        assert(!hit);

        const RECT available { 0, 34, 800, 600 };
        assert(guide.ShowBar(frame, { 50, 20 }, L"Bar", available, 60) == true);
        assert(guide.ShowBar(frame, { 50, 580 }, L"Bar", available, 60) == false);
        assert(!guide.ShowBar(frame, { 50, 300 }, L"Bar", available, 60));
        assert(!guide.ShowBar(frame, { -10, 20 }, L"Bar", available, 60));
        for (const auto popup : windows.guides) {
            assert(!IsWindow(popup));
        }
        guide.Hide();
    }
}

int main() {
    Gdiplus::GdiplusStartupInput init;
    ULONG_PTR token {};
    assert(Gdiplus::GdiplusStartup(&token, &init, nullptr) == Gdiplus::Ok);
    wtl::Theme::Initialize(wtl::Theme::Mode::Dark);
    HWND frame = CreateWindowW(
        L"STATIC", L"", WS_POPUP, -32000, -32000, 800, 600, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    assert(frame);
    ShowWindow(frame, SW_SHOWNOACTIVATE);
    CheckTreeCopy();
    CheckGuide(frame);
    DestroyWindow(frame);
    Gdiplus::GdiplusShutdown(token);
}
