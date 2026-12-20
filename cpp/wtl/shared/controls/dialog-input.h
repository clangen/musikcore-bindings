#pragma once
#include <windows.h>
#include <optional>
#include <string>

namespace wtl {
    inline std::wstring DialogText(HWND dialog, int id) {
        std::wstring text(GetWindowTextLengthW(GetDlgItem(dialog, id)) + 1, 0);
        text.resize(GetDlgItemTextW(dialog, id, text.data(), static_cast<int>(text.size())));
        return text;
    }

    inline std::optional<UINT> DialogUnsigned(HWND dialog, int id) {
        // ES_NUMBER can still receive pasted text. GetDlgItemInt alone
        // accepts a numeric prefix and silently drops any trailing text.
        const auto text = DialogText(dialog, id);
        if (text.empty() || text.find_first_not_of(L"0123456789") != std::wstring::npos) {
            return std::nullopt;
        }

        BOOL valid = FALSE;
        const UINT value = GetDlgItemInt(dialog, id, &valid, FALSE);
        if (!valid) {
            return std::nullopt;
        }

        return value;
    }
}
