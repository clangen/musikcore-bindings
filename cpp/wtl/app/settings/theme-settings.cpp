#include "theme-settings.h"
#include <musikcore/settings.hpp>

namespace {
    constexpr auto ThemeKey = "WtlTheme";
    constexpr auto AcrylicKey = "WtlAcrylic";
    bool acrylicEnabled = true;
    namespace api = musik::core::api;

    bool SaveMode(wtl::Theme::Mode value) {
        try {
            api::Settings settings(MC_SETTINGS_APPLICATION);
            settings.SetInt(ThemeKey, static_cast<int32_t>(value));

            return settings.Save() == MC_OK;
        }
        catch (const api::Error&) {
            return false;
        }
    }
}

void InitializeTheme() {
    std::filesystem::path directory;
    wchar_t executable[32768];
    const DWORD length = GetModuleFileNameW(nullptr, executable, _countof(executable));

    if (length && length < _countof(executable)) {
        directory = std::filesystem::path(executable).parent_path() / L"resources/wtl/themes";
    }

    int saved = 0;

    try {
        const api::Settings settings(MC_SETTINGS_APPLICATION);
        saved = settings.GetInt(ThemeKey, 0);
        acrylicEnabled = settings.GetBool(AcrylicKey, true);
    }
    catch (const api::Error&) {
        // Use the system theme if the settings store is unavailable.
    }

    using wtl::Theme::Mode;
    const auto mode = saved >= static_cast<int>(Mode::System) && saved <= static_cast<int>(Mode::GruvboxDarkMedium)
        ? static_cast<Mode>(saved)
        : Mode::System;
    using wtl::Theme::Palette;

    // Preserve existing player theme files, including names used by Carbon.
    wtl::Theme::Initialize(mode, directory,
        {
            { L"playing", &Palette::activeRow },
            { L"playingText", &Palette::activeRowText },
            { L"spectrumBackground", &Palette::graphBackground },
            { L"categoryHeading", &Palette::sectionHeading },
            { L"categoryFilterText", &Palette::filterText },
        });
}

bool SetApplicationTheme(wtl::Theme::Mode value) {
    wtl::Theme::SetMode(value);

    return SaveMode(value);
}

bool AcrylicEnabled() {
    return acrylicEnabled;
}

bool SetAcrylicEnabled(bool enabled) {
    acrylicEnabled = enabled;
    try {
        api::Settings settings(MC_SETTINGS_APPLICATION);
        settings.SetBool(AcrylicKey, enabled);
        return settings.Save() == MC_OK;
    }
    catch (const api::Error&) {
        return false;
    }
}
