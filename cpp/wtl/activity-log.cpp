#include "activity-log.h"
#include "theme.h"
#include "localization.h"
#include <uxtheme.h>

void ActivityLog::ApplyTheme() {
    if (!this->m_hWnd) {
        return;
    }
    Theme::ApplyCaption(this->m_hWnd);
    SetWindowTheme(this->view, Theme::IsDark() ? L"DarkMode_Explorer" : nullptr, nullptr);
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

void ActivityLog::Open(HWND owner) {
    if (!m_hWnd) {
        RECT bounds {};
        ::GetWindowRect(owner, &bounds);
        int dpi = GetDpiForWindow(owner);
        bounds.left += MulDiv(32, dpi, 96);
        bounds.top += MulDiv(32, dpi, 96);
        bounds.right = bounds.left + MulDiv(600, dpi, 96);
        bounds.bottom = bounds.top + MulDiv(280, dpi, 96);
        if (!Create(owner, bounds, Localize(L"activity_log").c_str(), WS_OVERLAPPEDWINDOW, WS_EX_TOOLWINDOW)) {
            return;
        }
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
    view.SetFont((HFONT) GetStockObject(DEFAULT_GUI_FONT));
    view.SetLimitText(65536);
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
