#include "resources/resources.h"
#include "shared/theme/caption-theme.h"
#include "shared/layout/window-placement.h"
#include "localization.h"
#include "server.h"

namespace {
    void UpdateEndpointControls(HWND dialog) {
        const bool custom = IsDlgButtonChecked(dialog, IDC_CONNECT_LOCAL) != BST_CHECKED;

        for (int id = IDC_SERVER_HOST; id <= IDC_ALLOW_UNTRUSTED; ++id) {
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
            wtl::ApplyCaptionTheme(h);
            wtl::CenterDialog(h);
            auto& s = *reinterpret_cast<Server*>(l);
            SetDlgItemTextW(h, IDC_SERVER_HOST, s.host.c_str());
            SetDlgItemTextW(h, IDC_SERVER_PASSWORD, s.password.c_str());
            SetDlgItemInt(h, IDC_METADATA_PORT, s.metadata, FALSE);
            SetDlgItemInt(h, IDC_AUDIO_PORT, s.audio, FALSE);
            CheckDlgButton(h, IDC_SERVER_TLS, s.tls);
            CheckDlgButton(h, IDC_ALLOW_UNTRUSTED, s.allowUntrusted);
            CheckDlgButton(h, IDC_CONNECT_LOCAL, s.connectLocal);
            CheckDlgButton(h, IDC_SERVER_PLAYBACK, s.controlPlaybackOnServer);
            UpdateEndpointControls(h);
            SendDlgItemMessageW(h, IDC_SERVER_PASSWORD, EM_SETMODIFY, FALSE, 0);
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

        if (id == IDC_CONNECT_LOCAL && HIWORD(w) == BN_CLICKED) {
            UpdateEndpointControls(h);

            return TRUE;
        }

        if ((HIWORD(w) == EN_CHANGE && (id == IDC_SERVER_HOST || id == IDC_METADATA_PORT || id == IDC_AUDIO_PORT)) ||
            id == IDC_SERVER_TLS)
        {
            // Discard credentials carried over from a saved endpoint, but keep a password
            // the user typed for this connection while completing the rest of the form.
            if (!SendDlgItemMessageW(h, IDC_SERVER_PASSWORD, EM_GETMODIFY, 0, 0)) {
                SetDlgItemTextW(h, IDC_SERVER_PASSWORD, L"");
            }

            CheckDlgButton(h, IDC_ALLOW_UNTRUSTED, FALSE);

            return TRUE;
        }

        if (id == IDOK) {
            s->connectLocal = IsDlgButtonChecked(h, IDC_CONNECT_LOCAL) == BST_CHECKED;
            s->controlPlaybackOnServer = IsDlgButtonChecked(h, IDC_SERVER_PLAYBACK) == BST_CHECKED;
            s->host = ReadText(h, IDC_SERVER_HOST);
            auto first = s->host.find_first_not_of(L" \t\r\n");
            s->host = first == std::wstring::npos
                ? L""
                : s->host.substr(first, s->host.find_last_not_of(L" \t\r\n") - first + 1);
            s->password = ReadText(h, IDC_SERVER_PASSWORD);
            s->metadata = GetDlgItemInt(h, IDC_METADATA_PORT, nullptr, FALSE);
            s->audio = GetDlgItemInt(h, IDC_AUDIO_PORT, nullptr, FALSE);

            if (!s->connectLocal &&
                (s->host.empty() || !s->metadata || !s->audio || s->metadata > 65535 || s->audio > 65535))
            {
                MessageBoxW(
                    h, L"Enter a server and port numbers between 1 and 65535.", L"Remote library", MB_ICONERROR);
                return TRUE;
            }

            s->tls = IsDlgButtonChecked(h, IDC_SERVER_TLS) == BST_CHECKED;
            s->allowUntrusted = s->tls && IsDlgButtonChecked(h, IDC_ALLOW_UNTRUSTED) == BST_CHECKED;
        }
        else if (id != IDCANCEL) {
            return FALSE;
        }

        EndDialog(h, id);

        return TRUE;
    }
}

std::optional<Server> EditServer(HWND parent, Server initial) {
    if (DialogBoxParamW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDD_SERVER), parent, Edit, (LPARAM) &initial) ==
        IDOK)
    {
        return initial;
    }

    return {};
}
