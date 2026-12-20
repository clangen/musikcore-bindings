#pragma once
#include <atlbase.h>
#include <atlapp.h>
#include <atlwin.h>
#include <atlctrls.h>
#include <atlgdi.h>
#include <string>

namespace wtl {
    class ActivityLog : public CWindowImpl<ActivityLog> {
    public:
        DECLARE_WND_CLASS(L"WtlActivityLog")
        BEGIN_MSG_MAP(ActivityLog)
        MESSAGE_HANDLER(WM_CREATE, OnCreate)
        MESSAGE_HANDLER(WM_SIZE, OnSize)
        MESSAGE_HANDLER(WM_DPICHANGED, OnDpi)
        MESSAGE_HANDLER(WM_CLOSE, OnClose)
        MESSAGE_HANDLER(WM_CTLCOLORSTATIC, OnTextColor)
        MESSAGE_HANDLER(WM_CTLCOLOREDIT, OnTextColor)
        END_MSG_MAP()

        void Append(const std::wstring& message);
        void Open(HWND owner, const wchar_t* title);
        void ApplyTheme();

    private:
        LRESULT OnCreate(UINT, WPARAM, LPARAM, BOOL&);
        LRESULT OnSize(UINT, WPARAM, LPARAM, BOOL&);
        LRESULT OnClose(UINT, WPARAM, LPARAM, BOOL&);
        LRESULT OnTextColor(UINT, WPARAM, LPARAM, BOOL&);
        LRESULT OnDpi(UINT, WPARAM, LPARAM, BOOL&);
        void UpdateFont();
        CFont font;
        CEdit view;
        std::wstring history;
    };
}
