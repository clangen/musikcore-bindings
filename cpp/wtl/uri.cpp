#include "caption-theme.h"
#include "window-placement.h"
#include "localization.h"
#include "transport-bar.h"
#include <windows.h>
#include <commctrl.h>
#include <filesystem>
#include <musikcore/player.hpp>
#include "text.h"
namespace api = musik::core::api;
namespace {
    struct PlayerDialog {
        std::wstring source;
        std::unique_ptr<api::Context> context;
        std::unique_ptr<api::Player> player;
        api::Listener stateListener;

        void Init(HWND h) {
            wchar_t dll[32768] {};
            if (!GetModuleFileNameW(GetModuleHandleW(L"musikcore.dll"), dll, 32768)) {
                throw std::runtime_error("Cannot locate musikcore.dll");
            }
            auto plugins = (std::filesystem::path(dll).parent_path() / L"plugins").u8string();
            mc_context_options options = MC_CONTEXT_OPTIONS_DEFAULT;
            options.services = MC_SERVICE_PLUGINS;
            options.plugin_directory = plugins.c_str();
            options.wakeup = [](void* user) {
                PostMessage((HWND) user, WM_APP + 1, 0, 0);
            };
            options.wakeup_user_data = h;
            context = std::make_unique<api::Context>(options);
            player = std::make_unique<api::Player>(*context);
            stateListener = player->RegisterListener(
                [h](const mc_player_event& notification) {
                    if (notification.type != MC_PLAYER_STATE_CHANGED) {
                        return;
                    }
                    const auto& snapshot = notification.payload.snapshot;
                    const wchar_t* states[] = { L"Stopped", L"Buffering", L"Playing", L"Paused", L"Finished",
                        L"Failed" };
                    SetDlgItemTextW(h, 2905, snapshot.state <= MC_PLAYER_FAILED ? states[snapshot.state] : L"Unknown");
                    if (GetCapture() != GetDlgItem(h, 2906)) {
                        SendDlgItemMessage(
                            h, 2906, TBM_SETPOS, TRUE, snapshot.duration > 0 ? (int) (1000 * snapshot.position / snapshot.duration) : 0);
                    }
                });
            SetDlgItemTextW(h, 2901, source.c_str());
            SendDlgItemMessage(h, 2906, TBM_SETRANGE, TRUE, MAKELONG(0, 1000));
            ConfigureTransportBar(GetDlgItem(h, 2906));
            auto result = player->Play(Utf8(source));
            if (result != MC_OK) {
                throw api::Error(result);
            }
        }
    };
    INT_PTR CALLBACK Proc(HWND h, UINT msg, WPARAM w, LPARAM l) {
        auto* state = reinterpret_cast<PlayerDialog*>(GetWindowLongPtr(h, DWLP_USER));
        try {
            if (msg == WM_INITDIALOG) {
                LocalizeDialog(h);
                ApplyCaptionTheme(h);
                CenterDialog(h);
                SetWindowLongPtr(h, DWLP_USER, l);
                reinterpret_cast<PlayerDialog*>(l)->Init(h);
                return TRUE;
            }
            if (!state || !state->player) {
                return FALSE;
            }
            mc_result r = MC_OK;
            if (msg == WM_APP + 1) {
                r = state->context->Dispatch();
            }
            else if (msg == WM_NOTIFY) {
                auto* header = reinterpret_cast<NMHDR*>(l);
                if (header->idFrom == 2906 && header->code == NM_CUSTOMDRAW) {
                    SetWindowLongPtrW(h, DWLP_MSGRESULT, DrawTransportBar(*reinterpret_cast<NMCUSTOMDRAW*>(l)));
                    return TRUE;
                }
                return FALSE;
            }
            else if (msg == WM_HSCROLL) {
                auto snapshot = state->player->Snapshot();
                if (snapshot.duration > 0) {
                    r = state->player->Seek(snapshot.duration * SendDlgItemMessage(h, 2906, TBM_GETPOS, 0, 0) / 1000.);
                }
            }
            else if (msg == WM_COMMAND) {
                switch (LOWORD(w)) {
                    case IDCANCEL:
                        EndDialog(h, 0);
                        break;
                    case 2902: {
                        std::wstring input(GetWindowTextLengthW(GetDlgItem(h, 2901)) + 1, 0);
                        input.resize(GetDlgItemTextW(h, 2901, input.data(), (int) input.size()));
                        r = state->player->Play(Utf8(input));
                        break;
                    }
                    case 2903:
                        r = state->player->Snapshot().state == MC_PLAYER_PAUSED ? state->player->Resume()
                                                                                : state->player->Pause();
                        break;
                    case 2904:
                        r = state->player->Stop();
                        break;
                }
            }
            else {
                return FALSE;
            }
            if (r != MC_OK) {
                throw api::Error(r);
            }
        }
        catch (const std::exception& e) {
            MessageBoxA(h, e.what(), "musikcube player", MB_ICONERROR);
            if (msg == WM_INITDIALOG) {
                EndDialog(h, 1);
            }
        }
        return TRUE;
    }
}
int RunUri(std::wstring source) {
    PlayerDialog state { std::move(source) };
    return (int) DialogBoxParamW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(2900), nullptr, Proc, (LPARAM) &state);
}
