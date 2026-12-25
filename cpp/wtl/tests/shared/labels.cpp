#include "controls/icon-button.h"
#include "controls/label.h"
#include "controls/list-box.h"
#include "controls/sidebar.h"
#include "controls/slider.h"
#include "drawing/panel.h"
#include "theme/theme.h"
#include <commctrl.h>
#include <objidl.h>
#include <gdiplus.h>
#include <memory>
#undef NDEBUG
#include <cassert>

namespace {
    constexpr COLORREF ink = RGB(3, 121, 243);

    void Fill(HDC dc, RECT bounds) {
        SetDCBrushColor(dc, ink);
        FillRect(dc, &bounds, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    }

    struct Owner {
        int labels = 0;
        int rows = 0;
        int screenRows = 0;
        int focusedRows = 0;
        HDC lastRow = nullptr;
    };

    LRESULT CALLBACK OwnerInput(HWND window, UINT message, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR data) {
        if (message == WM_DRAWITEM) {
            auto& owner = *reinterpret_cast<Owner*>(data);
            auto& item = *reinterpret_cast<DRAWITEMSTRUCT*>(l);
            if (item.CtlType == ODT_BUTTON) {
                wtl::IconButton::Draw(item, 16, true);
                return TRUE;
            }
            if (item.CtlType == ODT_LISTBOX) {
                ++owner.rows;
                if (GetObjectType(item.hDC) == OBJ_DC) {
                    ++owner.screenRows;
                }
                if (item.itemState & ODS_FOCUS) {
                    ++owner.focusedRows;
                }
                owner.lastRow = item.hDC;
            }
            if (item.CtlType == ODT_STATIC) {
                ++owner.labels;
            }
            Fill(item.hDC, item.rcItem);
            return TRUE;
        }
        return DefSubclassProc(window, message, w, l);
    }

    HWND Child(HWND parent, const wchar_t* type, DWORD style) {
        auto child = CreateWindowW(type, L"", WS_CHILD | WS_VISIBLE | style, 0, 0, 120, 32, parent, nullptr,
            GetModuleHandleW(nullptr), nullptr);
        assert(child);
        return child;
    }

    void CheckLabels(HWND parent, HDC dc, Owner& owner) {
        // A text change must not flash the native caption over the custom drawing.
        const auto label = Child(parent, L"STATIC", SS_CENTERIMAGE);
        int calls = 0;
        auto state = std::make_shared<int>();
        assert(wtl::Label::Attach(label, [state, &calls](HWND, HDC target, RECT bounds) {
            ++calls;
            Fill(target, bounds);
        }));
        assert(!wtl::Label::Attach(label));
        assert(SetWindowTextW(label, L"updated"));
        assert(!calls && GetWindowTextLengthW(label) == 7);
        SendMessageW(label, WM_PRINTCLIENT, reinterpret_cast<WPARAM>(dc), PRF_CLIENT);
        assert(calls == 1 && GetPixel(dc, 10, 10) == ink);
        DestroyWindow(label);
        assert(state.use_count() == 1);

        // A right-aligned readout must erase the old digits and preserve its
        // alignment even when a shorter value arrives during a resize.
        const auto plain = Child(parent, L"STATIC", SS_RIGHT | SS_CENTERIMAGE | SS_NOPREFIX | SS_ENDELLIPSIS);
        assert(wtl::Label::Attach(plain));
        SendMessageW(plain, WM_SETFONT, reinterpret_cast<WPARAM>(GetStockObject(DEFAULT_GUI_FONT)), TRUE);
        for (const auto* caption : { L"12:34", L"0:01" }) {
            assert(SetWindowTextW(plain, caption));
            SendMessageW(plain, WM_PRINTCLIENT, reinterpret_cast<WPARAM>(dc), PRF_CLIENT);
            bool drawn = false;
            for (int y = 0; y < 32; ++y) {
                for (int x = 0; x < 120; ++x) {
                    if (GetPixel(dc, x, y) != wtl::Theme::Current().background) {
                        assert(x >= 60);
                        drawn = true;
                    }
                }
            }
            assert(drawn);
        }
        DestroyWindow(plain);

        // Existing owner-draw handlers still render the latest text for previews.
        const auto readout = Child(parent, L"STATIC", SS_OWNERDRAW);
        assert(wtl::Label::Attach(readout));
        owner.labels = 0;
        assert(SetWindowTextW(readout, L"0:04"));
        assert(owner.labels == 0 && GetWindowTextLengthW(readout) == 4);
        SendMessageW(readout, WM_PRINTCLIENT, reinterpret_cast<WPARAM>(dc), PRF_CLIENT);
        assert(owner.labels == 1 && GetPixel(dc, 2, 2) == ink);
        DestroyWindow(readout);
    }

    void CheckListBox(HWND parent, HDC dc, Owner& owner) {
        const auto list = Child(parent, L"LISTBOX", LBS_OWNERDRAWFIXED | LBS_HASSTRINGS | LBS_NOINTEGRALHEIGHT);
        assert(!wtl::Label::Attach(list));
        assert(wtl::ListBox::Attach(list));
        SendMessageW(list, LB_SETITEMHEIGHT, 0, 16);
        SendMessageW(list, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"First"));

        // Offscreen drawing can finish immediately. Selection on screen
        // must wait until the owner has received its change notification.
        DRAWITEMSTRUCT item {};
        item.CtlType = ODT_LISTBOX;
        item.hwndItem = list;
        item.hDC = dc;
        item.rcItem = { 0, 0, 120, 16 };
        owner.rows = 0;
        SendMessageW(parent, WM_DRAWITEM, 0, reinterpret_cast<LPARAM>(&item));
        assert(owner.rows == 1 && owner.lastRow != dc);

        item.hDC = GetDC(list);
        ValidateRect(list, nullptr);
        SendMessageW(parent, WM_DRAWITEM, 0, reinterpret_cast<LPARAM>(&item));
        assert(owner.rows == 1 && GetUpdateRect(list, nullptr, FALSE));
        ReleaseDC(list, item.hDC);
        item.hDC = dc;

        assert(SetPropW(parent, wtl::BackdropProperty, parent));
        ValidateRect(list, nullptr);
        SendMessageW(parent, WM_DRAWITEM, 0, reinterpret_cast<LPARAM>(&item));
        assert(owner.rows == 1 && GetUpdateRect(list, nullptr, FALSE));
        SendMessageW(list, WM_PRINTCLIENT, reinterpret_cast<WPARAM>(dc), PRF_CLIENT);
        assert(owner.rows > 1 && owner.lastRow != dc && GetPixel(dc, 4, 4) == ink);

        // Painting a different row must never redraw the focused row on
        // screen. The owner still needs the keyboard cue in the bitmap.
        SendMessageW(list, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Second"));
        SendMessageW(list, LB_SETCURSEL, 0, 0);
        SetFocus(list);
        assert(GetFocus() == list);
        SendMessageW(list, WM_UPDATEUISTATE, MAKEWPARAM(UIS_CLEAR, UISF_HIDEFOCUS), 0);
        owner.screenRows = owner.focusedRows = 0;
        SendMessageW(list, WM_PRINTCLIENT, reinterpret_cast<WPARAM>(dc), PRF_CLIENT);
        assert(!owner.screenRows && owner.focusedRows == 1);

        RECT second { 0, 16, 120, 32 };
        RedrawWindow(list, &second, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
        assert(!owner.screenRows);
        RemovePropW(parent, wtl::BackdropProperty);
        DestroyWindow(list);
    }

    void CheckToolbar(HWND parent, HDC dc) {
        const auto button = Child(parent, WC_BUTTONW, BS_OWNERDRAW | BS_ICON);
        assert(wtl::IconButton::Attach(button));
        assert(!wtl::Slider::Attach(button));
        SendMessageW(button, BM_SETIMAGE, IMAGE_ICON, reinterpret_cast<LPARAM>(LoadIconW(nullptr, IDI_APPLICATION)));
        SendMessageW(button, WM_PRINTCLIENT, reinterpret_cast<WPARAM>(dc), PRF_CLIENT);
        assert(GetPixel(dc, 4, 4) == wtl::Theme::Current().controlPressed);
        DestroyWindow(button);

        // A slider's minimum need not be zero. Clicking its left edge should
        // choose the minimum and drawing the midpoint should fill half the bar.
        const auto slider = Child(parent, TRACKBAR_CLASSW, TBS_NOTICKS);
        assert(wtl::Slider::Attach(slider));
        assert(!wtl::IconButton::Attach(slider));
        SendMessageW(slider, TBM_SETRANGE, FALSE, MAKELONG(-50, 50));
        SendMessageW(slider, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(0, 16));
        SendMessageW(slider, WM_LBUTTONUP, 0, MAKELPARAM(0, 16));
        assert(SendMessageW(slider, TBM_GETPOS, 0, 0) == -50);
        SendMessageW(slider, TBM_SETPOS, TRUE, 0);
        NMCUSTOMDRAW draw {};
        draw.hdr.hwndFrom = slider;
        draw.dwDrawStage = CDDS_PREPAINT;
        draw.hdc = dc;
        assert(wtl::Slider::Draw(draw) == CDRF_SKIPDEFAULT);
        assert(GetPixel(dc, 25, 16) == wtl::Theme::Current().accent);
        assert(GetPixel(dc, 95, 16) == wtl::Theme::Current().background);
        DestroyWindow(slider);
    }

    void CheckAcrylicControls(HWND parent, HDC target) {
        // Inspect the actual premultiplied pixels even on a desktop with transparency disabled.
        assert(SetPropW(parent, wtl::BackdropProperty, parent));
        RECT bounds { 0, 0, 120, 32 };
        HDC dc = nullptr;
        BP_PAINTPARAMS params { sizeof(params), BPPF_NOCLIP | BPPF_ERASE };
        auto buffer = BeginBufferedPaint(target, &bounds, BPBF_TOPDOWNDIB, &params, &dc);
        RGBQUAD* pixels = nullptr;
        int stride = 0;
        assert(buffer && SUCCEEDED(GetBufferedPaintBits(buffer, &pixels, &stride)));
        auto alpha = [&](int x, int y) {
            return pixels[y * stride + x].rgbReserved;
        };

        // In dark mode a toggle and a selected source share the accent tint. Both must
        // leave the corners translucent so the backdrop continues across rows.
        const auto button = Child(parent, WC_BUTTONW, BS_OWNERDRAW | BS_ICON);
        assert(wtl::IconButton::Attach(button));
        SendMessageW(button, WM_PRINTCLIENT, reinterpret_cast<WPARAM>(dc), PRF_CLIENT);
        GdiFlush();
        const auto base = alpha(0, 0);
        const auto selected = alpha(30, 16);
        assert(base > 0 && selected > base && selected < 255);
        DestroyWindow(button);

        const auto list = Child(parent, WC_LISTBOXW, LBS_OWNERDRAWFIXED | LBS_HASSTRINGS);
        SendMessageW(list, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L""));
        DRAWITEMSTRUCT row { ODT_LISTBOX, 0, 0, ODA_DRAWENTIRE, ODS_SELECTED, list, dc, bounds, 0 };
        wtl::DrawSidebarItem(row, false, nullptr, nullptr, 16, false, false, false, 0, false, false);
        GdiFlush();
        assert(alpha(0, 16) == base && alpha(30, 16) == selected);

        // Light selections use the white surface with a little backdrop showing through.
        wtl::Theme::SetMode(wtl::Theme::Mode::Light);
        wtl::DrawSidebarItem(row, false, nullptr, nullptr, 16, false, false, false, 0, false, false);
        GdiFlush();
        const auto& pill = pixels[16 * stride + 30];
        assert(alpha(0, 16) == base && pill.rgbReserved < 255);
        assert(pill.rgbRed > 210 && pill.rgbGreen > 210 && pill.rgbBlue > 210);
        wtl::Theme::SetMode(wtl::Theme::Mode::Dark);
        DestroyWindow(list);

        const auto slider = Child(parent, TRACKBAR_CLASSW, TBS_NOTICKS);
        assert(wtl::Slider::Attach(slider));
        SendMessageW(slider, TBM_SETRANGE, FALSE, MAKELONG(-50, 50));
        NMCUSTOMDRAW draw {};
        draw.hdr.hwndFrom = slider;
        draw.dwDrawStage = CDDS_PREPAINT;
        draw.hdc = dc;
        SendMessageW(slider, TBM_SETPOS, TRUE, 0);
        assert(wtl::Slider::Draw(draw) == CDRF_SKIPDEFAULT);
        GdiFlush();
        assert(GetPixel(dc, 32, 16) == wtl::Theme::Current().accent);
        assert(GetPixel(dc, 60, 16) == wtl::Theme::Current().foreground);
        assert(alpha(90, 16) > base && alpha(90, 16) < 255);

        // The light theme uses a white handle even though its text is dark.
        wtl::Theme::SetMode(wtl::Theme::Mode::Light);
        assert(wtl::Slider::Draw(draw) == CDRF_SKIPDEFAULT);
        assert(GetPixel(dc, 60, 16) == wtl::Theme::Current().surface);
        assert(GetPixel(dc, 32, 16) == wtl::Theme::Current().accent);
        wtl::Theme::SetMode(wtl::Theme::Mode::Dark);

        // Clicking beyond either end of the rounded track must reach the full range.
        for (int x : { 0, 119 }) {
            SendMessageW(slider, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(x, 16));
            SendMessageW(slider, WM_LBUTTONUP, 0, MAKELPARAM(x, 16));
            assert(SendMessageW(slider, TBM_GETPOS, 0, 0) == (x ? 50 : -50));
        }
        DestroyWindow(slider);
        EndBufferedPaint(buffer, FALSE);
        RemovePropW(parent, wtl::BackdropProperty);
    }
}

int main() {
    Gdiplus::GdiplusStartupInput input;
    ULONG_PTR token {};
    assert(Gdiplus::GdiplusStartup(&token, &input, nullptr) == Gdiplus::Ok);
    INITCOMMONCONTROLSEX controls { sizeof(controls), ICC_BAR_CLASSES };
    assert(InitCommonControlsEx(&controls));
    wtl::Theme::Initialize(wtl::Theme::Mode::Dark);
    assert(SUCCEEDED(BufferedPaintInit()));
    Owner owner;
    const auto parent = CreateWindowW(
        L"STATIC", L"", WS_POPUP, -32000, -32000, 120, 32, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    assert(parent && SetWindowSubclass(parent, OwnerInput, 1, reinterpret_cast<DWORD_PTR>(&owner)));
    ShowWindow(parent, SW_SHOWNOACTIVATE);
    auto screen = GetDC(parent);
    auto dc = CreateCompatibleDC(screen);
    auto bitmap = CreateCompatibleBitmap(screen, 120, 32);
    assert(screen && dc && bitmap);
    auto previous = SelectObject(dc, bitmap);
    CheckLabels(parent, dc, owner);
    CheckListBox(parent, dc, owner);
    CheckToolbar(parent, dc);
    CheckAcrylicControls(parent, dc);
    SelectObject(dc, previous);
    DeleteObject(bitmap);
    DeleteDC(dc);
    ReleaseDC(parent, screen);
    DestroyWindow(parent);
    BufferedPaintUnInit();
    Gdiplus::GdiplusShutdown(token);
}
