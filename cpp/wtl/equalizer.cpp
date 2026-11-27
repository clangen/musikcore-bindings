#include "dialogs.h"
#include "resources.h"
#include "transport-bar.h"
#include <musikcore/equalizer.hpp>
#include <commctrl.h>
#include <cmath>

namespace api = musik::core::api;
namespace {
    constexpr int Slider = 3200, Readout = 3300;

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
        auto* state = reinterpret_cast<mc_equalizer_state*>(GetWindowLongPtrW(dialog, DWLP_USER));
        if (message == WM_INITDIALOG) {
            state = reinterpret_cast<mc_equalizer_state*>(l);
            SetWindowLongPtrW(dialog, DWLP_USER, l);
            EnableWindow(GetDlgItem(dialog, IDC_ENABLE), state != nullptr);
            if (!state) {
                EnableWindow(GetDlgItem(dialog, 2624), FALSE);
                SetDlgItemTextW(dialog, IDC_ENABLE, L"Equalizer unavailable");
                return TRUE;
            }
            CheckDlgButton(dialog, IDC_ENABLE, state->enabled);
            for (int i = 0; i < MC_EQUALIZER_BAND_COUNT; ++i) {
                const auto& band = state->bands[i];
                int x = 7 + i * 22;
                wchar_t frequency[24] {};
                if (band.frequency >= 1000) {
                    swprintf_s(frequency, L"%gk", band.frequency / 1000.);
                }
                else {
                    swprintf_s(frequency, L"%u", band.frequency);
                }
                BandControl(dialog, L"STATIC", frequency, SS_CENTER, -1, { x, 25, x + 22, 37 });
                auto name = std::to_wstring(band.frequency) + L" Hz gain";
                HWND slider = BandControl(dialog, TRACKBAR_CLASSW, name.c_str(), TBS_VERT | TBS_NOTICKS | WS_TABSTOP,
                    Slider + i, { x + 1, 37, x + 21, 93 });
                SendMessageW(slider, TBM_SETRANGE, FALSE, MAKELONG(0, 400));
                ConfigureTransportBar(slider);
                SendMessageW(slider, TBM_SETPAGESIZE, 0, 10);
                BandControl(dialog, L"STATIC", L"", SS_CENTER, Readout + i, { x, 95, x + 22, 108 });
                ShowGain(dialog, i, band.gain);
            }
            return TRUE;
        }
        if (message == WM_NOTIFY) {
            auto* header = reinterpret_cast<NMHDR*>(l);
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
    auto state = api::ReadEqualizer();
    DialogBoxParamW(
        GetModuleHandleW(nullptr), MAKEINTRESOURCEW(2623), parent, EqualizerProc, state ? (LPARAM) & *state : 0);
}
