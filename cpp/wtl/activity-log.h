#pragma once
#include <atlbase.h>
#include <atlapp.h>
#include <atlwin.h>
#include <atlctrls.h>
#include <string>

class ActivityLog : public CWindowImpl<ActivityLog> {
public:
    DECLARE_WND_CLASS(L"MusikcubeActivityLog")
    BEGIN_MSG_MAP(ActivityLog)
        MESSAGE_HANDLER(WM_CREATE, OnCreate)
        MESSAGE_HANDLER(WM_SIZE, OnSize)
        MESSAGE_HANDLER(WM_CLOSE, OnClose)
    END_MSG_MAP()

    void Append(const std::wstring& message);
    void Open(HWND owner);

private:
    LRESULT OnCreate(UINT, WPARAM, LPARAM, BOOL&);
    LRESULT OnSize(UINT, WPARAM, LPARAM, BOOL&);
    LRESULT OnClose(UINT, WPARAM, LPARAM, BOOL&);
    CEdit view;
    std::wstring history;
};
