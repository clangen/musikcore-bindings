#include "../theme.h"
#include <windows.h>
#include <filesystem>
#include <string>

int wmain() {
    wchar_t temp[MAX_PATH] {};
    if (!GetTempPathW(MAX_PATH, temp)) return 1;
    auto directory = std::filesystem::path(temp) / (L"musikcube-theme-test-" + std::to_wstring(GetCurrentProcessId()));
    if (!CreateDirectoryW(directory.c_str(), nullptr)) return 1;
    if (!SetEnvironmentVariableW(L"MUSIKCUBE_GUI_CONFIG", directory.c_str())) return 1;

    Theme::Initialize();
    Theme::SetMode(Theme::Mode::Light);
    if (Theme::GetMode() != Theme::Mode::Light || Theme::IsDark()) return 1;
    const COLORREF light = Theme::Current().background;
    Theme::SetMode(Theme::Mode::Dark);
    if (Theme::GetMode() != Theme::Mode::Dark) return 1;
    HIGHCONTRASTW contrast { sizeof(contrast) };
    const bool highContrast = SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0) &&
        (contrast.dwFlags & HCF_HIGHCONTRASTON);
    if (!highContrast && (!Theme::IsDark() || Theme::Current().background == light)) return 1;
    Theme::Initialize();
    if (Theme::GetMode() != Theme::Mode::Dark) return 1;
    Theme::SetMode(Theme::Mode::GruvboxDarkMedium);
    if (Theme::GetMode() != Theme::Mode::GruvboxDarkMedium) return 1;
    if (!highContrast && (!Theme::IsDark() || Theme::Current().background != RGB(40, 40, 40))) return 1;
    Theme::Initialize();
    if (Theme::GetMode() != Theme::Mode::GruvboxDarkMedium) return 1;
    Theme::SetMode(Theme::Mode::System);
    Theme::Initialize();
    if (Theme::GetMode() != Theme::Mode::System) return 1;

    DeleteFileW((directory / L"appearance.ini").c_str());
    RemoveDirectoryW(directory.c_str());
    return 0;
}
