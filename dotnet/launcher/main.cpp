#include <windows.h>
#include <filesystem>
#include <string>
#include <vector>

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR arguments, int) {
    std::vector<wchar_t> path(32768);
    DWORD length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
    if (!length || length >= path.size()) {
        MessageBoxW(nullptr, L"Could not locate the WinUI application.", L"musikcube", MB_OK | MB_ICONERROR);
        return 1;
    }
    auto directory = std::filesystem::path(path.data()).parent_path() / L"winui";
    auto executable = directory / L"musikcube-winui.exe";
    std::wstring command = L"\"" + executable.wstring() + L"\"";
    if (arguments && *arguments) {
        command += L" ";
        command += arguments;
    }
    STARTUPINFOW startup { sizeof(startup) };
    PROCESS_INFORMATION process {};
    if (!CreateProcessW(executable.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr,
            directory.c_str(), &startup, &process)) {
        MessageBoxW(nullptr, L"Could not start the WinUI application. Check the winui directory.",
            L"musikcube", MB_OK | MB_ICONERROR);
        return 1;
    }
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return 0;
}
