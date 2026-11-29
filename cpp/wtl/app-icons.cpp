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
        return std::filesystem::path(executable).parent_path() / L"icons" / L"fluent";
    }

    struct IconCache {
        std::filesystem::path directory = IconDirectory();
        std::map<std::tuple<std::wstring, int, int>, HICON> handles;

        ~IconCache() {
            for (const auto& entry : this->handles) {
                if (entry.second) {
                    DestroyIcon(entry.second);
                }
            }
        }
    };
}

HICON AppIcon(const wchar_t* name, int size) {
    static IconCache cache;
    if (size <= 0 || cache.directory.empty()) {
        return nullptr;
    }
    const bool dark = Theme::IsDark();
    const int variant = !dark ? 0 : Theme::GetMode() == Theme::Mode::GruvboxDarkMedium ? 2 : 1;
    auto [entry, inserted] = cache.handles.try_emplace(std::make_tuple(std::wstring(name), size, variant), nullptr);
    if (inserted) {
        auto filename = std::get<0>(entry->first) +
            (variant == 2 ? L"-gruvbox.ico" : variant == 1 ? L"-dark.ico" : L".ico");
        auto path = cache.directory / filename;
        HICON icon = static_cast<HICON>(LoadImageW(nullptr, path.c_str(), IMAGE_ICON, size, size, LR_LOADFROMFILE));
        if (!icon && dark) {
            path = cache.directory / (std::get<0>(entry->first) + L".ico");
            icon = static_cast<HICON>(LoadImageW(nullptr, path.c_str(), IMAGE_ICON, size, size, LR_LOADFROMFILE));
        }
        entry->second = icon;
    }
    return entry->second;
}
