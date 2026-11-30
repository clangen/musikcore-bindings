#include "localization.h"
#include "text.h"
#include <musikcore/locale.hpp>
#include <filesystem>

namespace {
    void TranslateWindowText(HWND window) {
        int length = GetWindowTextLengthW(window);
        if (length <= 0) {
            return;
        }
        std::wstring original(static_cast<size_t>(length) + 1, L'\0');
        original.resize(GetWindowTextW(window, original.data(), length + 1));
        auto translated = Localize(original);
        if (translated != original) {
            SetWindowTextW(window, translated.c_str());
        }
    }

    BOOL CALLBACK TranslateDialogControl(HWND control, LPARAM parent) {
        if (GetParent(control) != reinterpret_cast<HWND>(parent)) {
            return TRUE;
        }
        wchar_t name[32] {};
        GetClassNameW(control, name, static_cast<int>(std::size(name)));
        if (wcscmp(name, L"Static") == 0 || wcscmp(name, L"Button") == 0) {
            TranslateWindowText(control);
        }
        return TRUE;
    }
}

void InitializeLocalization() {
    wchar_t executable[32768] {};
    DWORD length = GetModuleFileNameW(nullptr, executable, static_cast<DWORD>(std::size(executable)));
    if (!length || length >= std::size(executable)) {
        return;
    }
    auto directory = std::filesystem::path(executable).parent_path() / L"resources" / L"wtl" / L"locales";
    std::error_code error;
    if (std::filesystem::is_directory(directory, error)) {
        musik::core::api::LoadLocales(Utf8(directory.wstring()));
    }
}

std::wstring Localize(std::wstring_view key) {
    if (key.empty()) {
        return {};
    }
    return Wide(musik::core::api::Translate(Utf8(key)));
}

void LocalizeDialog(HWND dialog) {
    TranslateWindowText(dialog);
    EnumChildWindows(dialog, TranslateDialogControl, reinterpret_cast<LPARAM>(dialog));
}
