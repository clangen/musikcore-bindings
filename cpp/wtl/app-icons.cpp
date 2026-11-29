#include "app-icons.h"
#include <filesystem>
#include <map>
#include <string>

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
        std::map<std::pair<std::wstring, int>, HICON> handles;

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
    auto [entry, inserted] = cache.handles.try_emplace(std::make_pair(std::wstring(name), size), nullptr);
    if (inserted) {
        auto path = cache.directory / (entry->first.first + L".ico");
        entry->second = static_cast<HICON>(LoadImageW(nullptr, path.c_str(), IMAGE_ICON, size, size, LR_LOADFROMFILE));
    }
    return entry->second;
}