#pragma once
#include <filesystem>
#include <stdexcept>

inline std::filesystem::path GuiConfigDirectory() {
    if (auto path = _wgetenv(L"MUSIKCUBE_GUI_CONFIG"); path && *path) {
        return path;
    }
    if (auto path = _wgetenv(L"APPDATA"); path && *path) {
        return std::filesystem::path(path) / L"musikcube-wtl";
    }
    throw std::runtime_error("APPDATA is unavailable.");
}
