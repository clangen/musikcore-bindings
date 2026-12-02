#include "caption-theme.h"
#include "window-placement.h"
#include "localization.h"
#include "server.h"
namespace {
    void UpdateEndpointControls(HWND dialog) {
        const bool custom = IsDlgButtonChecked(dialog, 2307) != BST_CHECKED;
        for (int id = 2301; id <= 2306; ++id) {
            EnableWindow(GetDlgItem(dialog, id), custom);
        }
    }

    std::wstring ReadText(HWND h, int id) {
        std::wstring text(GetWindowTextLengthW(GetDlgItem(h, id)) + 1, 0);
        text.resize(GetDlgItemTextW(h, id, text.data(), (int) text.size()));
        return text;
    }
    INT_PTR CALLBACK Edit(HWND h, UINT msg, WPARAM w, LPARAM l) {
        if (msg == WM_INITDIALOG) {
            LocalizeDialog(h);
            ApplyCaptionTheme(h);
            CenterDialog(h);
            auto& s = *reinterpret_cast<Server*>(l);
            SetDlgItemTextW(h, 2301, s.host.c_str());
            SetDlgItemTextW(h, 2302, s.password.c_str());
            SetDlgItemInt(h, 2303, s.metadata, FALSE);
            SetDlgItemInt(h, 2304, s.audio, FALSE);
            CheckDlgButton(h, 2305, s.tls);
            CheckDlgButton(h, 2306, s.allowUntrusted);
            CheckDlgButton(h, 2307, s.connectLocal);
            CheckDlgButton(h, 2308, s.controlPlaybackOnServer);
            UpdateEndpointControls(h);
            SendDlgItemMessageW(h, 2302, EM_SETMODIFY, FALSE, 0);
            SetWindowLongPtr(h, DWLP_USER, l);
            return TRUE;
        }
        if (msg != WM_COMMAND) {
            return FALSE;
        }
        auto* s = reinterpret_cast<Server*>(GetWindowLongPtr(h, DWLP_USER));
        int id = LOWORD(w);
        if (!s) {
            return FALSE;
        }
        if (id == 2307 && HIWORD(w) == BN_CLICKED) {
            UpdateEndpointControls(h);
            return TRUE;
        }
        if ((HIWORD(w) == EN_CHANGE && (id == 2301 || id == 2303 || id == 2304)) || id == 2305) {
            // Discard credentials carried over from a saved endpoint, but keep a password
            // the user typed for this connection while completing the rest of the form.
            if (!SendDlgItemMessageW(h, 2302, EM_GETMODIFY, 0, 0)) {
                SetDlgItemTextW(h, 2302, L"");
            }
            CheckDlgButton(h, 2306, FALSE);
            return TRUE;
        }
        if (id == IDOK) {
            s->connectLocal = IsDlgButtonChecked(h, 2307) == BST_CHECKED;
            s->controlPlaybackOnServer = IsDlgButtonChecked(h, 2308) == BST_CHECKED;
            s->host = ReadText(h, 2301);
            auto first = s->host.find_first_not_of(L" \t\r\n");
            s->host = first == std::wstring::npos
                ? L""
                : s->host.substr(first, s->host.find_last_not_of(L" \t\r\n") - first + 1);
            s->password = ReadText(h, 2302);
            s->metadata = GetDlgItemInt(h, 2303, nullptr, FALSE);
            s->audio = GetDlgItemInt(h, 2304, nullptr, FALSE);
            if (!s->connectLocal &&
                (s->host.empty() || !s->metadata || !s->audio || s->metadata > 65535 || s->audio > 65535)) {
                MessageBoxW(
                    h, L"Enter a server and port numbers between 1 and 65535.", L"Remote library", MB_ICONERROR);
                return TRUE;
            }
            s->tls = IsDlgButtonChecked(h, 2305) == BST_CHECKED;
            s->allowUntrusted = s->tls && IsDlgButtonChecked(h, 2306) == BST_CHECKED;
        }
        else if (id != IDCANCEL) {
            return FALSE;
        }
        EndDialog(h, id);
        return TRUE;
    }
}
std::optional<Server> EditServer(HWND parent, Server initial) {
    if (DialogBoxParamW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(2300), parent, Edit, (LPARAM) &initial) == IDOK) {
        return initial;
    }
    return {};
}
