#include "caption-theme.h"
#include "localization.h"
#include <windows.h>
#include <musikcore/musikcore.hpp>
#include <algorithm>
#include <charconv>
#include <cmath>
#include <iomanip>
#include <sstream>
#include "text.h"

namespace api = musik::core::api;
namespace {
    constexpr int PageSize = 7;
    constexpr int Editor = 3000, SetValue = 3100;
    struct Configuration {
        std::vector<api::PluginInfo> plugins;
        std::vector<api::SettingField> fields;
        std::vector<HWND> controls;
        size_t first = 0;
        int plugin = -1;
    };

    RECT Units(HWND dialog, int x, int y, int w, int h) {
        RECT r { x, y, x + w, y + h };
        MapDialogRect(dialog, &r);
        return r;
    }
    void Place(HWND dialog, HWND control, int x, int y, int w, int h) {
        RECT r = Units(dialog, x, y, w, h);
        MoveWindow(control, r.left, r.top, r.right - r.left, r.bottom - r.top, TRUE);
    }
    HWND Add(HWND h, Configuration& c, const wchar_t* cls, const std::wstring& text, DWORD style, int id, int x, int y,
        int w, int height, DWORD ex = 0) {
        RECT r = Units(h, x, y, w, height);
        HWND control = CreateWindowExW(ex, cls, text.c_str(), WS_CHILD | WS_VISIBLE | style, r.left, r.top,
            r.right - r.left, r.bottom - r.top, h, (HMENU) (INT_PTR) id, GetModuleHandleW(nullptr), nullptr);
        if (!control) {
            throw std::runtime_error("Could not create the plugin settings editor.");
        }
        SendMessageW(control, WM_SETFONT, SendMessageW(h, WM_GETFONT, 0, 0), TRUE);
        c.controls.push_back(control);
        return control;
    }
    std::wstring Display(const api::SettingField& field) {
        if (auto v = std::get_if<std::string>(&field.value)) {
            return Wide(*v);
        }
        if (auto v = std::get_if<int32_t>(&field.value)) {
            return std::to_wstring(*v);
        }
        if (auto v = std::get_if<double>(&field.value)) {
            std::wostringstream out;
            out << std::fixed << std::setprecision(std::clamp(field.precision, 0, 15)) << *v;
            return out.str();
        }
        return {};
    }
    void Render(HWND h, Configuration& c) {
        for (HWND control : c.controls) {
            DestroyWindow(control);
        }
        c.controls.clear();
        int count = int(std::min<size_t>(PageSize, c.fields.size() - c.first));
        for (int i = 0; i < count; ++i) {
            auto& f = c.fields[c.first + i];
            int y = 26 + i * 17;
            auto name = Wide(f.key);
            if (std::holds_alternative<bool>(f.value)) {
                HWND box = Add(h, c, L"BUTTON", name, WS_TABSTOP | BS_AUTOCHECKBOX, Editor + i, 7, y, 316, 15);
                SendMessageW(box, BM_SETCHECK, std::get<bool>(f.value), 0);
                continue;
            }
            Add(h, c, L"STATIC", name, SS_NOPREFIX | SS_ENDELLIPSIS, -1, 7, y + 2, 139, 12);
            auto value = Display(f);
            if (!f.choices.empty()) {
                HWND combo = Add(
                    h, c, L"COMBOBOX", L"", WS_VSCROLL | WS_TABSTOP | CBS_DROPDOWNLIST, Editor + i, 148, y, 177, 120);
                for (auto& choice : f.choices) {
                    SendMessageW(combo, CB_ADDSTRING, 0, (LPARAM) Wide(choice).c_str());
                }
                SendMessageW(
                    combo, CB_SETCURSEL, SendMessageW(combo, CB_FINDSTRINGEXACT, -1, (LPARAM) value.c_str()), 0);
            }
            else {
                Add(h, c, L"EDIT", value, WS_TABSTOP | ES_AUTOHSCROLL, Editor + i, 148, y, 137, 14, WS_EX_CLIENTEDGE);
                Add(h, c, L"BUTTON", L"Set", WS_TABSTOP, SetValue + i, 288, y - 1, 37, 16);
            }
        }
        if (!count) {
            Add(h, c, L"STATIC", L"No settings available.", 0, -1, 7, 29, 318, 13);
        }
        int footer = 28 + std::max(1, count) * 17;
        for (int id : { 2510, 2511 }) {
            HWND button = GetDlgItem(h, id);
            Place(h, button, id == 2510 ? 7 : 60, footer, 50, 16);
            ShowWindow(button, c.fields.size() > PageSize ? SW_SHOW : SW_HIDE);
            EnableWindow(button, id == 2510 ? c.first > 0 : c.first + count < c.fields.size());
        }
        Place(h, GetDlgItem(h, IDOK), 275, footer, 50, 16);
        RECT client {}, outer {};
        GetClientRect(h, &client);
        GetWindowRect(h, &outer);
        RECT desired = Units(h, 0, 0, 332, footer + 23);
        SetWindowPos(h, nullptr, 0, 0, outer.right - outer.left,
            desired.bottom + outer.bottom - outer.top - client.bottom, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        ApplyCaptionTheme(h);
    }
    void Load(HWND h, Configuration& c) {
        c.plugin = int(SendDlgItemMessageW(h, 2505, CB_GETCURSEL, 0, 0));
        c.first = 0;
        c.fields.clear();
        if (c.plugin >= 0) {
            auto& p = c.plugins.at(c.plugin);
            CheckDlgButton(h, 2506, p.enabled);
            if (auto schema = api::ReadPluginSettings(p.id)) {
                c.fields = std::move(*schema);
            }
        }
        EnableWindow(GetDlgItem(h, 2506), c.plugin >= 0);
        Render(h, c);
    }
    template<class T> T Number(const std::string& text) {
        T value {};
        auto end = text.data() + text.size();
        auto result = std::from_chars(text.data(), end, value);
        if (result.ec != std::errc {} || result.ptr != end || !std::isfinite(double(value))) {
            throw std::runtime_error("Enter a valid number.");
        }
        return value;
    }
    void Apply(HWND h, Configuration& c, int row) {
        auto& field = c.fields.at(c.first + row);
        int id = Editor + row;
        auto value = field.value;
        if (std::holds_alternative<bool>(value)) {
            value = IsDlgButtonChecked(h, id) == BST_CHECKED;
        }
        else {
            HWND editor = GetDlgItem(h, id);
            std::wstring buffer(GetWindowTextLengthW(editor) + 1, 0);
            buffer.resize(GetWindowTextW(editor, buffer.data(), int(buffer.size())));
            auto text = Utf8(buffer);
            if (!field.choices.empty()) {
                int choice = int(SendMessageW(editor, CB_GETCURSEL, 0, 0));
                if (choice < 0 || size_t(choice) >= field.choices.size()) {
                    return;
                }
                text = field.choices[choice];
            }
            if (std::holds_alternative<int32_t>(value)) {
                value = Number<int32_t>(text);
            }
            else if (std::holds_alternative<double>(value)) {
                value = Number<double>(text);
            }
            else {
                value = text;
            }
        }
        const auto& plugin = c.plugins.at(c.plugin);
        auto status = api::WritePluginSetting(plugin.id, field.key, value);
        if (status != MC_OK) {
            throw api::Error(status);
        }
        field.value = value;
        status = api::ApplyPluginSettings(plugin.id);
        if (status != MC_OK) {
            throw api::Error(status);
        }
    }
    INT_PTR CALLBACK Proc(HWND h, UINT msg, WPARAM w, LPARAM l) {
        auto* c = reinterpret_cast<Configuration*>(GetWindowLongPtrW(h, DWLP_USER));
        try {
            if (msg == WM_INITDIALOG) {
                LocalizeDialog(h);
                ApplyCaptionTheme(h);
                c = reinterpret_cast<Configuration*>(l);
                SetWindowLongPtrW(h, DWLP_USER, l);
                c->plugins = api::ListPlugins();
                for (auto& p : c->plugins) {
                    SendDlgItemMessageW(h, 2505, CB_ADDSTRING, 0, (LPARAM) Wide(p.name).c_str());
                }
                SendDlgItemMessageW(h, 2505, CB_SETCURSEL, 0, 0);
                Load(h, *c);
                return TRUE;
            }
            if (msg != WM_COMMAND || !c) {
                return FALSE;
            }
            int id = LOWORD(w), event = HIWORD(w);
            if (id == IDOK || id == IDCANCEL) {
                EndDialog(h, id);
            }
            else if (id == 2505 && event == CBN_SELCHANGE) {
                Load(h, *c);
            }
            else if (id == 2506 && c->plugin >= 0) {
                auto& p = c->plugins.at(c->plugin);
                bool enabled = IsDlgButtonChecked(h, id) == BST_CHECKED;
                auto status = api::SetPluginEnabled(p.filename, enabled);
                if (status == MC_OK) {
                    p.enabled = enabled;
                }
                CheckDlgButton(h, id, p.enabled);
                if (status != MC_OK) {
                    throw api::Error(status);
                }
            }
            else if (id == 2510 || id == 2511) {
                if (id == 2510 && c->first >= PageSize) {
                    c->first -= PageSize;
                }
                if (id == 2511 && c->first + PageSize < c->fields.size()) {
                    c->first += PageSize;
                }
                Render(h, *c);
            }
            else if (id >= SetValue && id < SetValue + PageSize && event == BN_CLICKED) {
                Apply(h, *c, id - SetValue);
            }
            else if (id >= Editor && id < Editor + PageSize && (event == CBN_SELCHANGE || event == BN_CLICKED)) {
                Apply(h, *c, id - Editor);
            }
            else {
                return FALSE;
            }
        }
        catch (const std::exception& e) {
            MessageBoxA(h, e.what(), "Plugin settings", MB_ICONERROR);
        }
        return TRUE;
    }
}
void ConfigurePlugins(HWND parent) {
    Configuration configuration;
    DialogBoxParamW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(2500), parent, Proc, (LPARAM) &configuration);
}
