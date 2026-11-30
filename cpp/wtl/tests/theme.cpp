#include "../theme.h"
#include "../app-icons.h"
#include <objbase.h>
#include <windows.h>
#include <musikcore/settings.hpp>
#include <filesystem>
#include <string>


int wmain() {
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 1;
    wchar_t temp[MAX_PATH] {};
    if (!GetTempPathW(MAX_PATH, temp)) return 1;
    auto directory = std::filesystem::path(temp) / (L"musikcube-theme-test-" + std::to_wstring(GetCurrentProcessId()));
    if (!CreateDirectoryW(directory.c_str(), nullptr)) return 1;
    if (!SetEnvironmentVariableW(L"APPDATA", directory.c_str())) return 1;
    Theme::Initialize();
    using musik::core::api::Settings;
    const Settings settings(MC_SETTINGS_APPLICATION);
    if (Theme::GetMode() != Theme::Mode::System) return 1;
    if (!Theme::SetMode(Theme::Mode::Light)) return 1;
    if (Theme::GetMode() != Theme::Mode::Light || Theme::IsDark()) return 1;
    const COLORREF light = Theme::Current().background;
    if (!Theme::SetMode(Theme::Mode::Dark)) return 1;
    if (Theme::GetMode() != Theme::Mode::Dark) return 1;
    HIGHCONTRASTW contrast { sizeof(contrast) };
    const bool highContrast = SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0) &&
        (contrast.dwFlags & HCF_HIGHCONTRASTON);
    if (!highContrast && (!Theme::IsDark() || Theme::Current().background == light)) return 1;
    Theme::Initialize();
    if (Theme::GetMode() != Theme::Mode::Dark) return 1;
    if (!Theme::SetMode(Theme::Mode::GruvboxDarkMedium)) return 1;
    if (Theme::GetMode() != Theme::Mode::GruvboxDarkMedium) return 1;
    if (!highContrast && (!Theme::IsDark() || Theme::Current().background != RGB(40, 40, 40))) return 1;
    Theme::Initialize();
    if (Theme::GetMode() != Theme::Mode::GruvboxDarkMedium) return 1;
    if (!Theme::SetMode(Theme::Mode::System)) return 1;
    Theme::Initialize();
    if (Theme::GetMode() != Theme::Mode::System) return 1;

    if (settings.GetInt("WtlTheme", -1) != 0) return 1;
    std::filesystem::remove_all(directory);
    return 0;
}
