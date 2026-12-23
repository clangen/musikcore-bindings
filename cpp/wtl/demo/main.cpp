#include "wtl-controls.h"
#include "animation/animation.h"
#include "controls/icon-button.h"
#include "controls/label.h"
#include "controls/list-box.h"
#include "controls/list-view.h"
#include "controls/slider.h"
#include "controls/tab-strip.h"
#include "drawing/frame.h"
#include "drawing/panel.h"
#include "layout/child-layout.h"
#include "layout/docking.h"
#include "layout/floating-pane.h"
#include "layout/window-placement.h"
#include "theme/theme.h"
#include <atlgdi.h>
#include <gdiplus.h>
#include <windowsx.h>

CAppModule _Module;

class Demo : public CWindowImpl<Demo> {
public:
    DECLARE_WND_CLASS_EX(L"WtlControlsDemo", CS_DBLCLKS, -1)

    wtl::Frame frame;
    bool CancelDrag() { return docking.Cancel(); }

private:
    enum { Speed = 101, Presets, Position, Replay, Acrylic, Help };
    wtl::TabStrip themes;
    wtl::ListView table;
    enum class Pane { Speed, Presets };
    using Tree = wtl::DockTree<Pane, Pane::Presets, 2>;
    Tree tree;
    wtl::Docking docking;
    wtl::FloatingPane floating;
    enum { Moving = WM_APP + 1, Moved, ClosePane };
    wtl::Animation animation;
    CTabCtrl tabs;
    CListBox speed;
    CListViewCtrl presets;
    CTrackBarCtrl slider;
    CButton replay, acrylic, help;
    CStatic hint, percent, caption;
    CFont font;
    bool tabsBottom = false;
    bool controlsTop = false;
    bool useAcrylic = true;
    int scale(int value) const { return wtl::DisplayScale::For(m_hWnd).Pixels(value); }

    void ApplyTheme(int index) {
        using namespace wtl::Theme;
        const Mode modes[] { Mode::Dark, Mode::Light, Mode::System };
        SetMode(modes[index]);
        themes.SetItems({ { L"Dark" }, { L"Light" }, { L"System" } }, index);
        ApplyCaption(m_hWnd);
        ApplyNativeControls(m_hWnd);
        if (floating.window) {
            ApplyCaption(floating.window);
            ApplyNativeControls(floating.window);
            ::RedrawWindow(floating.window, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
        }
        table.ApplyTheme(presets);
        UpdateBackdrop();
    }

    void UpdateBackdrop() {
        frame.SetAcrylic(useAcrylic);
        acrylic.SetWindowText(frame.AcrylicActive() ? L"Acrylic on" : L"Acrylic off");
        acrylic.EnableWindow(frame.AcrylicAvailable());
    }

    void SetMetrics() {
        CFont next;
        next.CreateFontW(-scale(15), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
            CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
        for (HWND child = ::GetWindow(m_hWnd, GW_CHILD); child; child = ::GetWindow(child, GW_HWNDNEXT)) {
            CWindow(child).SetFont(next, FALSE);
        }
        if (floating.window) {
            speed.SetFont(next, FALSE);
        }
        if (font) {
            font.DeleteObject();
        }
        font.Attach(next.Detach());
        speed.SetItemHeight(0, scale(34));
        tabs.SetItemSize(scale(88), scale(30));
        themes.SetMetrics(100, scale(33));
    }

    LRESULT CreateControls(UINT, WPARAM, LPARAM, BOOL&) {
        if (!frame.Attach(m_hWnd,
                [this](HDC dc, RECT area) {
                    area = TabBar().Bounds(!tabsBottom);
                    wtl::PaintPanel(m_hWnd, dc, area, [&](HDC buffer) {
                        themes.PaintBackground(buffer, area);
                    });
                }))
        {
            return -1;
        }
        tree.Move(Pane::Speed, Pane::Presets, wtl::DockEdge::Left, { 140, 0 });
        constexpr DWORD child = WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS;
        constexpr DWORD input = child | WS_TABSTOP;
        tabs.Create(m_hWnd, rcDefault, nullptr, input | TCS_FIXEDWIDTH | WS_CLIPCHILDREN);
        themes.Attach(tabs, {},
            [this](int index) {
                ApplyTheme(index);
            },
            {}, {});
        acrylic.Create(m_hWnd, rcDefault, L"Acrylic", input | BS_PUSHBUTTON, 0, Acrylic);
        wtl::Frame::Opaque(acrylic);
        help.Create(m_hWnd, rcDefault, L"Help", input | BS_OWNERDRAW | BS_ICON, 0, Help);
        help.SetIcon(LoadIcon(nullptr, IDI_INFORMATION));
        wtl::IconButton::Attach(help);

        caption.Create(m_hWnd, rcDefault, L"\u22ee  Speed", child | SS_CENTERIMAGE);
        wtl::Label::Attach(caption);
        speed.Create(m_hWnd, rcDefault, nullptr,
            input | WS_VSCROLL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT | LBS_OWNERDRAWFIXED | LBS_HASSTRINGS, 0, Speed);
        wtl::ListBox::Attach(speed);
        for (auto name : { L"Slow", L"Normal", L"Fast" }) {
            speed.AddString(name);
        }
        speed.SetCurSel(1);

        presets.Create(m_hWnd, rcDefault, nullptr, input | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS, 0, Presets);
        presets.SetExtendedListViewStyle(LVS_EX_FULLROWSELECT);
        presets.InsertColumn(0, L"Animation", LVCFMT_LEFT, scale(138));
        presets.InsertColumn(1, L"Motion", LVCFMT_LEFT, scale(280));
        const wchar_t* names[] { L"Linear", L"Smooth", L"Ease out" };
        const wchar_t* descriptions[] { L"Moves at a constant speed", L"Starts and ends gently",
            L"Slows down near the end" };
        for (int row = 0; row < 3; ++row) {
            presets.InsertItem(row, names[row]);
            presets.SetItemText(row, 1, descriptions[row]);
        }
        table.Attach(presets);
        table.FillColumn(1);
        presets.SetItemState(1, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);

        hint.Create(m_hWnd, rcDefault, L"Drag Speed to dock or float it. Drag here or beside the tabs to switch edges.",
            child | SS_CENTERIMAGE);
        percent.Create(m_hWnd, rcDefault, L"0%", child | SS_CENTERIMAGE | SS_RIGHT);
        wtl::Label::Attach(hint);
        wtl::Label::Attach(percent);
        slider.Create(m_hWnd, rcDefault, nullptr, input | TBS_NOTICKS, 0, Position);
        slider.SetRange(0, 100);
        wtl::Slider::Attach(slider);
        replay.Create(m_hWnd, rcDefault, L"Replay", input | BS_PUSHBUTTON, 0, Replay);
        wtl::Frame::Opaque(replay);
        SetMetrics();
        ApplyTheme(0);
        return 0;
    }

    wtl::DockBar TabBar() {
        RECT client {};
        GetClientRect(&client);
        return { client, scale(38) };
    }

    wtl::DockBar MotionBar() { return { TabBar().Remaining(!tabsBottom), scale(78) }; }

    void ArrangePanes(Tree& panes) {
        const auto area = MotionBar().Remaining(controlsTop);
        const auto dpi = wtl::DisplayScale::For(m_hWnd);
        RECT body { dpi.Logical(area.left), dpi.Logical(area.top), dpi.Logical(area.right), dpi.Logical(area.bottom) };
        InflateRect(&body, -12, -12);
        panes.Arrange(body, {}, { 110, 76 });
    }

    void Layout() {
        if (!replay.IsWindow()) {
            return;
        }
        const auto strip = TabBar().Bounds(!tabsBottom);
        const auto bounds = MotionBar().Bounds(controlsTop);
        const int y = bounds.top, gap = scale(12);
        wtl::ChildLayout layout(m_hWnd);
        themes.Arrange(layout, nullptr, { 0, strip.top, strip.right - scale(160), strip.bottom }, tabsBottom);
        layout.Place(acrylic, strip.right - scale(140), strip.top + scale(6), scale(90), scale(24));
        layout.Place(help, strip.right - scale(38), strip.top + scale(5), scale(26), scale(26));

        ArrangePanes(tree);
        const auto side = tree.Bounds(Pane::Speed);
        const auto main = tree.Bounds(Pane::Presets);
        layout.Place(caption, scale(side.left), scale(side.top), scale(side.right) - scale(side.left), scale(32),
            !floating.window);
        layout.Place(speed, scale(side.left), scale(side.top + 32), scale(side.right) - scale(side.left),
            scale(side.bottom) - scale(side.top + 32));
        layout.Place(presets, scale(main.left), scale(main.top), scale(main.right) - scale(main.left),
            scale(main.bottom) - scale(main.top));
        layout.Place(hint, gap, y, bounds.right - 2 * gap, scale(28));
        layout.Place(replay, gap, y + scale(33), scale(92), scale(31));
        layout.Place(slider, scale(118), y + scale(33), bounds.right - scale(196), scale(31));
        layout.Place(percent, bounds.right - scale(70), y + scale(33), scale(56), scale(31));
        layout.Apply();
    }

    void Readout() { percent.SetWindowText((std::to_wstring(slider.GetPos()) + L"%").c_str()); }

    LRESULT Play(WORD, WORD, HWND, BOOL&) {
        const UINT duration[] { 3000, 1200, 400 };
        const wtl::Easing curves[] { wtl::Easing::Linear, wtl::Easing::Smooth, wtl::Easing::EaseOut };
        int row = presets.GetNextItem(-1, LVNI_SELECTED);
        if (row >= 0 && speed.GetCurSel() >= 0) {
            animation.Start(slider, duration[speed.GetCurSel()], curves[row], [this](double progress) {
                slider.SetPos(static_cast<int>(progress * 100));
                Readout();
            });
        }
        return 0;
    }

    LRESULT Draw(UINT, WPARAM, LPARAM l, BOOL&) {
        const auto& item = *reinterpret_cast<DRAWITEMSTRUCT*>(l);
        if (item.hwndItem == help) {
            wtl::IconButton::Draw(item, scale(16));
        }
        else if (item.hwndItem == speed && item.itemID != UINT(-1)) {
            const auto& colors = wtl::Theme::Current();
            const bool selected = item.itemState & ODS_SELECTED;
            RECT r = item.rcItem;
            if (selected) {
                SetDCBrushColor(item.hDC, colors.selection);
                FillRect(item.hDC, &r, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
            }
            else {
                wtl::FillPanel(speed, item.hDC, r, colors.background);
            }
            SetBkMode(item.hDC, TRANSPARENT);
            SetTextColor(item.hDC, selected ? colors.selectionText : colors.foreground);
            wchar_t text[32] {};
            speed.GetText(item.itemID, text);
            r.left += scale(12);
            wtl::DrawPanelText(speed, item.hDC, text, -1, r, DT_VCENTER | DT_SINGLELINE);
        }
        return TRUE;
    }

    enum class Handle { Tabs, Motion, Speed, None };

    Handle HandleAt(POINT p) {
        const auto tabsArea = TabBar().Bounds(!tabsBottom);
        const auto motionArea = MotionBar().Bounds(controlsTop);
        if (PtInRect(&tabsArea, p)) {
            return Handle::Tabs;
        }
        if (PtInRect(&motionArea, p)) {
            return Handle::Motion;
        }
        if (floating.window) {
            return Handle::None;
        }
        RECT heading {};
        caption.GetWindowRect(&heading);
        ClientToScreen(&p);
        return PtInRect(&heading, p) ? Handle::Speed : Handle::None;
    }

    LRESULT Cursor(UINT, WPARAM child, LPARAM, BOOL& handled) {
        POINT p {};
        GetCursorPos(&p);
        ScreenToClient(&p);
        if (HWND(child) == m_hWnd) {
            if (wtl::Docking::SplitterCursor(m_hWnd, p, tree)) {
                return TRUE;
            }
        }
        handled = FALSE;
        return 0;
    }

    void FloatSpeed(POINT point) {
        floating.movingMessage = Moving;
        floating.movedMessage = Moved;
        floating.closeMessage = ClosePane;
        floating.font = [this]() -> HFONT {
            return font;
        };
        if (floating.Create(m_hWnd, point, L"Speed", { speed })) {
            tree.Remove(Pane::Speed);
            Layout();
            floating.RefreshLayout();
            floating.frame.Show(SW_SHOWNOACTIVATE);
        }
    }

    wtl::Docking::Preview SpeedPreview() {
        const auto r = tree.Bounds(Pane::Speed);
        const SIZE size = floating.window ? floating.ContentSize() : SIZE { r.right - r.left, r.bottom - r.top };
        return wtl::Docking::Pane(
            L"Speed", tree, Pane::Speed, size,
            [this](Tree& next) {
                ArrangePanes(next);
            },
            [this](Tree next) {
                if (floating.window) {
                    floating.Detach();
                }
                tree = std::move(next);
                Layout();
            });
    }

    LRESULT FloatingMessage(UINT message, WPARAM, LPARAM l, BOOL&) {
        if (!floating.window) {
            return 0;
        }
        if (message == Moving) {
            docking.TrackFloating(m_hWnd, { GET_X_LPARAM(l), GET_Y_LPARAM(l) }, SpeedPreview());
        }
        else if (message == Moved) {
            docking.FinishFloating();
        }
        else {
            docking.Cancel();
            tree.Move(Pane::Speed, Pane::Presets, wtl::DockEdge::Left, floating.ContentSize());
            floating.Detach();
            Layout();
        }
        return 0;
    }

    LRESULT Drag(UINT, WPARAM, LPARAM l, BOOL&) {
        const POINT p { GET_X_LPARAM(l), GET_Y_LPARAM(l) };
        switch (HandleAt(p)) {
            case Handle::Tabs:
                docking.Begin(m_hWnd, p, wtl::Docking::Bar(L"Themes", TabBar(), [this](bool top) {
                    tabsBottom = !top;
                    Layout();
                }));
                break;
            case Handle::Motion:
                docking.Begin(m_hWnd, p, wtl::Docking::Bar(L"Animation", MotionBar(), [this](bool top) {
                    controlsTop = top;
                    Layout();
                }));
                break;
            case Handle::Speed:
                docking.Begin(m_hWnd, p, SpeedPreview(), [this](POINT outside) {
                    FloatSpeed(outside);
                });
                break;
            case Handle::None:
                docking.BeginResize(m_hWnd, p, tree, [this] {
                    Layout();
                });
                break;
        }
        return 0;
    }

    LRESULT Toggle(WORD, WORD, HWND, BOOL&) {
        useAcrylic = !useAcrylic;
        UpdateBackdrop();
        return 0;
    }

    LRESULT ShowHelp(WORD, WORD, HWND, BOOL&) {
        MessageBox(
            L"Choose a speed and an animation, then press Replay.\n\n"
            L"Drag Speed to an edge of the table. Drag the divider to resize it.\n"
            L"Drag Speed outside the window to float it. Drag its title back to dock it.\n"
            L"Drag the empty part of the tab strip or the Replay bar to the top or bottom.\n"
            L"Press Esc to cancel a drop.",
            L"Motion demo", MB_OK);
        return 0;
    }

    LRESULT DrawPosition(int, LPNMHDR header, BOOL&) {
        return wtl::Slider::Draw(*reinterpret_cast<NMCUSTOMDRAW*>(header));
    }

    LRESULT OnWindow(UINT message, WPARAM, LPARAM value, BOOL&) {
        switch (message) {
            case WM_HSCROLL:
                if (reinterpret_cast<HWND>(value) == slider) {
                    animation.Stop();
                    Readout();
                }
                break;
            case WM_SIZE:
                Layout();
                break;
            case WM_GETMINMAXINFO:
                reinterpret_cast<MINMAXINFO*>(value)->ptMinTrackSize = { scale(540), scale(340) };
                break;
            case WM_DPICHANGED:
                SetMetrics();
                wtl::ApplyDpiBounds(m_hWnd, value);
                break;
            case WM_DESTROY:
                PostQuitMessage(0);
                break;
        }
        return 0;
    }

    // clang-format off
    BEGIN_MSG_MAP(Demo)
        MESSAGE_HANDLER(WM_CREATE, CreateControls)
        MESSAGE_HANDLER(Moving, FloatingMessage)
        MESSAGE_HANDLER(Moved, FloatingMessage)
        MESSAGE_HANDLER(ClosePane, FloatingMessage)
        MESSAGE_HANDLER(WM_DRAWITEM, Draw)
        MESSAGE_HANDLER(WM_LBUTTONDOWN, Drag)
        MESSAGE_HANDLER(WM_SETCURSOR, Cursor)
        COMMAND_ID_HANDLER(Replay, Play)
        COMMAND_HANDLER(Speed, LBN_SELCHANGE, Play)
        COMMAND_ID_HANDLER(Acrylic, Toggle)
        COMMAND_ID_HANDLER(Help, ShowHelp)
        NOTIFY_HANDLER(Position, NM_CUSTOMDRAW, DrawPosition)
        MESSAGE_HANDLER(WM_HSCROLL, OnWindow)
        MESSAGE_HANDLER(WM_SIZE, OnWindow)
        MESSAGE_HANDLER(WM_GETMINMAXINFO, OnWindow)
        MESSAGE_HANDLER(WM_DPICHANGED, OnWindow)
        MESSAGE_HANDLER(WM_DESTROY, OnWindow)
    END_MSG_MAP()
    // clang-format on
};

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show) {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    Gdiplus::GdiplusStartupInput input;
    ULONG_PTR token = 0;
    Gdiplus::GdiplusStartup(&token, &input, nullptr);
    INITCOMMONCONTROLSEX controls { sizeof(controls), ICC_WIN95_CLASSES };
    InitCommonControlsEx(&controls);
    _Module.Init(nullptr, instance);
    wtl::Theme::Initialize(wtl::Theme::Mode::Dark);
    Demo demo;
    if (!demo.Create(nullptr, CWindow::rcDefault, L"WTL motion demo", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN)) {
        return 1;
    }
    wtl::SizeInitialWindow(demo, { 680, 356 });
    wtl::CenterWindowInWorkArea(demo);
    demo.frame.Show(show);
    MSG msg {};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE && demo.CancelDrag()) {
            continue;
        }
        if (!IsDialogMessageW(demo, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    _Module.Term();
    Gdiplus::GdiplusShutdown(token);
    CoUninitialize();
    return 0;
}
