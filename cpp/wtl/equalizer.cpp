#include "caption-theme.h"
#include "theme.h"
#include "dialogs.h"
#include "resources.h"
#include "transport-bar.h"
#include <musikcore/equalizer.hpp>
#include <commctrl.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <optional>

namespace api = musik::core::api;
namespace {
    constexpr int Slider = 3200, Readout = 3300, Frequency = 3400;
    struct EqualizerDialog {
        std::optional<mc_equalizer_state> state;
        bool owned = false;
        HWND tooltip = nullptr;
        wchar_t tooltipText[80] {};
        int measuredDpi = 0;
        int frequencyWidth = 0;
        int gainWidth = 0;
    };

    HWND BandControl(HWND dialog, LPCWSTR type, LPCWSTR label, DWORD style, int id, RECT rect) {
        MapDialogRect(dialog, &rect);
        HWND control =
            CreateWindowExW(0, type, label, WS_VISIBLE | WS_CHILD | style, rect.left, rect.top, rect.right - rect.left,
                rect.bottom - rect.top, dialog, (HMENU) (INT_PTR) id, GetModuleHandleW(nullptr), nullptr);
        SendMessageW(control, WM_SETFONT, SendMessageW(dialog, WM_GETFONT, 0, 0), FALSE);
        return control;
    }

    void ShowGain(HWND dialog, int i, double db) {
        wchar_t text[20] {};
        swprintf_s(text, L"%.1f", db);
        SetDlgItemTextW(dialog, Readout + i, text);
        SendDlgItemMessageW(dialog, Slider + i, TBM_SETPOS, TRUE, 200 - std::lround(db * 10));
    }

    INT_PTR CALLBACK EqualizerProc(HWND dialog, UINT message, WPARAM w, LPARAM l) {
        auto* data = reinterpret_cast<EqualizerDialog*>(GetWindowLongPtrW(dialog, DWLP_USER));
        auto* state = data && data->state ? &*data->state : nullptr;
        if (message == WM_INITDIALOG) {
            ApplyCaptionTheme(dialog);
            data = reinterpret_cast<EqualizerDialog*>(l);
            SetWindowLongPtrW(dialog, DWLP_USER, l);
            state = data && data->state ? &*data->state : nullptr;
            EnableWindow(GetDlgItem(dialog, IDC_ENABLE), state != nullptr);
            if (!state) {
                EnableWindow(GetDlgItem(dialog, 2624), FALSE);
                SetDlgItemTextW(dialog, IDC_ENABLE, L"Equalizer unavailable");
                return TRUE;
            }
            CheckDlgButton(dialog, IDC_ENABLE, state->enabled);
            data->tooltip =
                CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, nullptr, WS_POPUP | TTS_ALWAYSTIP, CW_USEDEFAULT,
                    CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, dialog, nullptr, GetModuleHandleW(nullptr), nullptr);
            for (int i = 0; i < MC_EQUALIZER_BAND_COUNT; ++i) {
                const auto& band = state->bands[i];
                int x = 7 + i * 20;
                wchar_t frequency[24] {};
                if (band.frequency >= 1000) {
                    swprintf_s(frequency, L"%.3gk", band.frequency / 1000.);
                }
                else {
                    swprintf_s(frequency, L"%u", band.frequency);
                }
                BandControl(dialog, L"STATIC", frequency, SS_CENTER, Frequency + i, { x, 22, x + 20, 33 });
                auto name = std::to_wstring(band.frequency) + L" Hz gain";
                HWND slider = BandControl(dialog, TRACKBAR_CLASSW, name.c_str(), TBS_VERT | TBS_NOTICKS | WS_TABSTOP,
                    Slider + i, { x + 1, 33, x + 19, 85 });
                SendMessageW(slider, TBM_SETRANGE, FALSE, MAKELONG(0, 400));
                ConfigureTransportBar(slider);
                if (data->tooltip) {
                    TOOLINFOW tool { sizeof(tool) };
                    tool.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
                    tool.hwnd = dialog;
                    tool.uId = reinterpret_cast<UINT_PTR>(slider);
                    tool.lpszText = LPSTR_TEXTCALLBACKW;
                    SendMessageW(data->tooltip, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&tool));
                }
                SendMessageW(slider, TBM_SETPAGESIZE, 0, 10);
                BandControl(dialog, L"STATIC", L"", SS_CENTER, Readout + i, { x, 86, x + 20, 98 });
                ShowGain(dialog, i, band.gain);
            }
            return TRUE;
        }
        if (message == WM_NCDESTROY && data && data->owned) {
            SetWindowLongPtrW(dialog, DWLP_USER, 0);
            delete data;
            return FALSE;
        }
        if (message == WM_SIZE && state && (GetWindowLongPtrW(dialog, GWL_STYLE) & WS_CHILD)) {
            RECT bounds {};
            GetClientRect(dialog, &bounds);
            int dpi = GetDpiForWindow(dialog);
            int padding = MulDiv(6, dpi, 96);
            int buttonHeight = MulDiv(22, dpi, 96);
            bool stacked = bounds.right < MulDiv(250, dpi, 96);
            int buttonWidth = std::min(MulDiv(96, dpi, 96), std::max(0, int(bounds.right) - padding * 2));
            int enableWidth = stacked ? std::max(0L, bounds.right - padding * 2)
                                      : std::max(0L, bounds.right - buttonWidth - padding * 3);
            int top = buttonHeight * (stacked ? 2 : 1);
            int label = MulDiv(14, GetDpiForWindow(dialog), 96);
            int width = std::max(0L, bounds.right);
            int bandWidth = width / MC_EQUALIZER_BAND_COUNT;
            if (data->measuredDpi != dpi) {
                HDC dc = GetDC(dialog);
                HFONT font = reinterpret_cast<HFONT>(SendDlgItemMessageW(dialog, Frequency, WM_GETFONT, 0, 0));
                HGDIOBJ previous = SelectObject(dc, font ? font : GetStockObject(DEFAULT_GUI_FONT));
                data->frequencyWidth = 0;
                for (int i = 0; i < MC_EQUALIZER_BAND_COUNT; ++i) {
                    wchar_t text[24] {};
                    GetDlgItemTextW(dialog, Frequency + i, text, 24);
                    SIZE extent {};
                    GetTextExtentPoint32W(dc, text, static_cast<int>(wcslen(text)), &extent);
                    data->frequencyWidth = std::max(data->frequencyWidth, int(extent.cx));
                }
                SIZE gainExtent {};
                GetTextExtentPoint32W(dc, L"-20.0", 5, &gainExtent);
                data->gainWidth = gainExtent.cx;
                data->frequencyWidth += MulDiv(8, dpi, 96);
                data->measuredDpi = dpi;
                SelectObject(dc, previous);
                ReleaseDC(dialog, dc);
            }
            int frequencyWidth = data->frequencyWidth;
            int frequencyStep = std::max(1, (frequencyWidth + std::max(1, bandWidth) - 1) / std::max(1, bandWidth));
            bool showReadouts = bandWidth >= data->gainWidth + MulDiv(4, dpi, 96) && bounds.bottom >= top + label * 3;
            bool showFrequencies = bounds.bottom >= top + label * 2;
            int frequencyHeight = showFrequencies ? label : 0;
            int readoutHeight = showReadouts ? label : 0;
            int sliderHeight = std::max(0, int(bounds.bottom) - top - frequencyHeight - readoutHeight);
            struct Placement {
                HWND child;
                int x, y, width, height;
                UINT flags;
            };
            std::array<Placement, MC_EQUALIZER_BAND_COUNT * 3 + 2> pending {};
            size_t pendingCount = 0;
            auto replay = [&] {
                for (size_t i = 0; i < pendingCount; ++i) {
                    const auto& item = pending[i];
                    SetWindowPos(item.child, nullptr, item.x, item.y, item.width, item.height, item.flags);
                }
            };
            HDWP positions = BeginDeferWindowPos(MC_EQUALIZER_BAND_COUNT * 3 + 2);
            auto move = [&](HWND child, int x, int y, int w, int h, bool visible) {
                RECT current {};
                GetWindowRect(child, &current);
                MapWindowPoints(nullptr, dialog, reinterpret_cast<POINT*>(&current), 2);
                bool wasVisible = (GetWindowLongPtrW(child, GWL_STYLE) & WS_VISIBLE) != 0;
                if (current.left == x && current.top == y && current.right - current.left == w &&
                    current.bottom - current.top == h && wasVisible == visible)
                {
                    return;
                }
                UINT flags = SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOCOPYBITS;
                if (visible != wasVisible) {
                    flags |= visible ? SWP_SHOWWINDOW : SWP_HIDEWINDOW;
                }
                pending[pendingCount++] = { child, x, y, w, h, flags };
                if (positions) {
                    positions = DeferWindowPos(positions, child, nullptr, x, y, w, h, flags);
                    if (!positions) {
                        replay();
                    }
                }
                else {
                    SetWindowPos(child, nullptr, x, y, w, h, flags);
                }
            };
            move(GetDlgItem(dialog, IDC_ENABLE), padding, 0, enableWidth, buttonHeight, true);
            move(GetDlgItem(dialog, 2624), stacked ? padding : bounds.right - buttonWidth - padding,
                stacked ? buttonHeight : 0, buttonWidth, buttonHeight, true);
            for (int i = 0; i < MC_EQUALIZER_BAND_COUNT; ++i) {
                int left = width * i / MC_EQUALIZER_BAND_COUNT;
                int right = width * (i + 1) / MC_EQUALIZER_BAND_COUNT;
                int columnWidth = right - left;
                int labelWidth = std::min(width, frequencyWidth);
                int labelLeft = std::clamp((left + right - labelWidth) / 2, 0, width - labelWidth);
                move(GetDlgItem(dialog, Frequency + i), labelLeft, top, labelWidth, label,
                    showFrequencies && i % frequencyStep == frequencyStep / 2);
                move(GetDlgItem(dialog, Slider + i), left, top + frequencyHeight, columnWidth, sliderHeight,
                    columnWidth > 0 && sliderHeight > 0);
                move(GetDlgItem(dialog, Readout + i), left, top + frequencyHeight + sliderHeight, columnWidth, label,
                    showReadouts);
            }
            if (positions && !EndDeferWindowPos(positions)) {
                replay();
            }
            for (size_t i = 0; i < pendingCount; ++i) {
                if (!(pending[i].flags & SWP_HIDEWINDOW)) {
                    InvalidateRect(pending[i].child, nullptr, FALSE);
                }
            }
            RedrawWindow(dialog, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
            return TRUE;
        }
        if (message == WM_CTLCOLORDLG || message == WM_CTLCOLORSTATIC) {
            auto dc = reinterpret_cast<HDC>(w);
            SetBkColor(dc, Theme::Current().background);
            SetTextColor(dc, Theme::Current().foreground);
            SetDCBrushColor(dc, Theme::Current().background);
            return reinterpret_cast<INT_PTR>(GetStockObject(DC_BRUSH));
        }
        if (message == WM_NOTIFY) {
            auto* header = reinterpret_cast<NMHDR*>(l);
            if (data && state && header->hwndFrom == data->tooltip && header->code == TTN_GETDISPINFOW) {
                auto* info = reinterpret_cast<NMTTDISPINFOW*>(l);
                int band = GetDlgCtrlID(reinterpret_cast<HWND>(info->hdr.idFrom)) - Slider;
                if (band >= 0 && band < MC_EQUALIZER_BAND_COUNT) {
                    swprintf_s(
                        data->tooltipText, L"%u Hz: %.1f dB", state->bands[band].frequency, state->bands[band].gain);
                    info->lpszText = data->tooltipText;
                    return TRUE;
                }
            }
            if (header->code == NM_CUSTOMDRAW && header->idFrom >= Slider &&
                header->idFrom < Slider + MC_EQUALIZER_BAND_COUNT)
            {
                auto result = DrawTransportBar(*reinterpret_cast<NMCUSTOMDRAW*>(l), true);
                SetWindowLongPtrW(dialog, DWLP_MSGRESULT, result);
                return TRUE;
            }
        }
        if (message == WM_COMMAND) {
            int id = LOWORD(w);
            if (id == IDOK || id == IDCANCEL) {
                EndDialog(dialog, id);
                return TRUE;
            }
            if (id == 2624 && state) {
                api::EqualizerGains flat {};
                if (api::SetEqualizerGains(flat) == MC_OK) {
                    for (int i = 0; i < MC_EQUALIZER_BAND_COUNT; ++i) {
                        state->bands[i].gain = 0;
                        ShowGain(dialog, i, 0);
                    }
                }
                return TRUE;
            }
            if (id == IDC_ENABLE && state) {
                bool enabled = IsDlgButtonChecked(dialog, id) == BST_CHECKED;
                if (api::SetEqualizerEnabled(enabled) == MC_OK) {
                    state->enabled = enabled;
                }
                CheckDlgButton(dialog, id, state->enabled);
                return TRUE;
            }
        }
        else if (message == WM_VSCROLL && state && l) {
            int i = GetDlgCtrlID((HWND) l) - Slider;
            if (i < 0 || i >= MC_EQUALIZER_BAND_COUNT) {
                return FALSE;
            }
            api::EqualizerGains gains {};
            for (size_t j = 0; j < gains.size(); ++j) {
                gains[j] = state->bands[j].gain;
            }
            gains[i] = (200 - int(SendMessageW((HWND) l, TBM_GETPOS, 0, 0))) / 10.;
            if (api::SetEqualizerGains(gains) == MC_OK) {
                state->bands[i].gain = gains[i];
            }
            ShowGain(dialog, i, state->bands[i].gain);
            InvalidateRect((HWND) l, nullptr, FALSE);
            return TRUE;
        }
        return FALSE;
    }
}
void EqualizerSettings(HWND parent) {
    EqualizerDialog data { api::ReadEqualizer(), false };
    DialogBoxParamW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(2623), parent, EqualizerProc, (LPARAM) &data);
}

HWND CreateDockedEqualizer(HWND parent) {
    auto data = std::make_unique<EqualizerDialog>();
    data->state = api::ReadEqualizer();
    HWND window = CreateDialogParamW(
        GetModuleHandleW(nullptr), MAKEINTRESOURCEW(2625), parent, EqualizerProc, reinterpret_cast<LPARAM>(data.get()));
    if (window) {
        data->owned = true;
        data.release();
    }
    return window;
}
