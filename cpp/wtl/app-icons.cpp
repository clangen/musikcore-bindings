#include "app-icons.h"
#include "theme.h"
#include <filesystem>
#include <map>
#include <string>
#include <tuple>

namespace {
    std::filesystem::path IconDirectory() {
        wchar_t executable[32768];
        DWORD length = GetModuleFileNameW(nullptr, executable, _countof(executable));
        if (!length || length >= _countof(executable)) {
            return {};
        }
        return std::filesystem::path(executable).parent_path() / L"resources" / L"wtl" / L"icons" / L"fluent";
    }

    struct IconCache {
        std::filesystem::path directory = IconDirectory();
        std::map<std::tuple<std::wstring, int, COLORREF>, HICON> handles;

        ~IconCache() {
            for (const auto& entry : this->handles) {
                if (entry.second) {
                    DestroyIcon(entry.second);
                }
            }
        }
    };

    HICON TintIcon(HICON source, int size, COLORREF color) {
        ICONINFO icon {};
        if (!GetIconInfo(source, &icon)) {
            return nullptr;
        }
        BITMAPINFO bitmap {};
        bitmap.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bitmap.bmiHeader.biWidth = size;
        bitmap.bmiHeader.biHeight = -size;
        bitmap.bmiHeader.biPlanes = 1;
        bitmap.bmiHeader.biBitCount = 32;
        bitmap.bmiHeader.biCompression = BI_RGB;
        void* pixels = nullptr;
        HDC dc = CreateCompatibleDC(nullptr);
        HBITMAP tinted = dc ? CreateDIBSection(dc, &bitmap, DIB_RGB_COLORS, &pixels, nullptr, 0) : nullptr;
        HICON result = nullptr;
        if (tinted && icon.hbmColor &&
            GetDIBits(dc, icon.hbmColor, 0, size, pixels, &bitmap, DIB_RGB_COLORS) == size) {
            auto* pixel = static_cast<RGBQUAD*>(pixels);
            bool hasAlpha = false;
            for (size_t i = 0; i < static_cast<size_t>(size) * size; ++i) {
                const auto alpha = pixel[i].rgbReserved;
                hasAlpha |= alpha != 0;
                // DrawIconEx expects premultiplied channels for 32-bit alpha icons.
                pixel[i].rgbRed = (GetRValue(color) * alpha + 127) / 255;
                pixel[i].rgbGreen = (GetGValue(color) * alpha + 127) / 255;
                pixel[i].rgbBlue = (GetBValue(color) * alpha + 127) / 255;
            }
            if (hasAlpha) {
                ICONINFO replacement = icon;
                replacement.hbmColor = tinted;
                result = CreateIconIndirect(&replacement);
            }
        }
        DeleteObject(tinted);
        DeleteObject(icon.hbmColor);
        DeleteObject(icon.hbmMask);
        DeleteDC(dc);
        return result;
    }
}

HICON AppIcon(const wchar_t* name, int size) {
    return AppIcon(name, size, Theme::Current().foreground);
}

HICON AppIcon(const wchar_t* name, int size, COLORREF color) {
    static IconCache cache;
    if (size <= 0 || cache.directory.empty()) {
        return nullptr;
    }
    auto [entry, inserted] = cache.handles.try_emplace(std::make_tuple(std::wstring(name), size, color), nullptr);
    if (inserted) {
        const auto path = cache.directory / (std::get<0>(entry->first) + L".ico");
        HICON icon = static_cast<HICON>(LoadImageW(nullptr, path.c_str(), IMAGE_ICON, size, size, LR_LOADFROMFILE));
        if (icon) {
            if (HICON tinted = TintIcon(icon, size, color)) {
                DestroyIcon(icon);
                icon = tinted;
            }
        }
        entry->second = icon;
    }
    return entry->second;
}
