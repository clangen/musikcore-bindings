#include "activity-log.h"
#include "theme/theme.h"
#include "layout/window-placement.h"

namespace wtl {
    void ActivityLog::ApplyTheme() {
        if (!this->m_hWnd) {
            return;
        }

        Theme::ApplyCaption(this->m_hWnd);
        Theme::ApplyNativeControl(this->view);
        RedrawWindow(nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
    }

    void ActivityLog::Append(const std::wstring& message) {
        SYSTEMTIME now {};
        GetLocalTime(&now);
        wchar_t time[32] {};
        swprintf_s(time, L"[%02u:%02u:%02u] ", now.wHour, now.wMinute, now.wSecond);
        std::wstring entry = time + message.substr(0, 4096) + L"\r\n";
        bool trimmed = history.size() + entry.size() > 65536;

        if (trimmed) {
            history.erase(0, history.find(L"\r\n", 8192) + 2);
        }

        history += entry;

        if (m_hWnd && IsWindowVisible()) {
            if (trimmed) {
                view.SetWindowText(history.c_str());
            }
            else {
                view.SetSel(-1, -1);
                view.ReplaceSel(entry.c_str());
            }

            view.SetSel(-1, -1);
            view.SendMessage(EM_SCROLLCARET);
        }
    }

    void ActivityLog::Open(HWND owner, const wchar_t* title) {
        if (!m_hWnd) {
            RECT bounds {};
            ::GetWindowRect(owner, &bounds);
            bounds.right = bounds.left + 1;
            bounds.bottom = bounds.top + 1;
            if (!Create(owner, bounds, title, WS_OVERLAPPEDWINDOW, WS_EX_TOOLWINDOW)) {
                return;
            }

            SizeInitialWindow(m_hWnd, { 600, 280 });
            CenterWindowInWorkArea(this->m_hWnd, owner);
        }

        view.SetWindowText(history.c_str());
        this->ApplyTheme();
        view.SetSel(-1, -1);
        ShowWindow(SW_SHOWNORMAL);
        view.SendMessage(EM_SCROLLCARET);
        SetForegroundWindow(m_hWnd);
    }

    LRESULT ActivityLog::OnCreate(UINT, WPARAM, LPARAM, BOOL&) {
        view.Create(m_hWnd, rcDefault, nullptr,
            WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | ES_NOHIDESEL);
        UpdateFont();
        view.SetLimitText(65536);
        return 0;
    }

    void ActivityLog::UpdateFont() {
        NONCLIENTMETRICSW metrics { sizeof(metrics) };
        if (SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0, GetDpiForWindow(m_hWnd)))
        {
            if (auto next = CreateFontIndirectW(&metrics.lfMessageFont)) {
                view.SetFont(next);
                if (font) {
                    font.DeleteObject();
                }
                font.Attach(next);
            }
        }
    }

    LRESULT ActivityLog::OnDpi(UINT, WPARAM, LPARAM l, BOOL&) {
        UpdateFont();
        ApplyDpiBounds(m_hWnd, l);
        return 0;
    }

    LRESULT ActivityLog::OnSize(UINT, WPARAM, LPARAM size, BOOL&) {
        view.MoveWindow(0, 0, LOWORD(size), HIWORD(size));
        return 0;
    }

    LRESULT ActivityLog::OnClose(UINT, WPARAM, LPARAM, BOOL&) {
        ShowWindow(SW_HIDE);
        return 0;
    }

    LRESULT ActivityLog::OnTextColor(UINT, WPARAM w, LPARAM, BOOL&) {
        HDC dc = reinterpret_cast<HDC>(w);
        SetTextColor(dc, Theme::Current().foreground);
        SetBkColor(dc, Theme::Current().surface);
        SetDCBrushColor(dc, Theme::Current().surface);

        return reinterpret_cast<LRESULT>(GetStockObject(DC_BRUSH));
    }
}
