#pragma once
#include <windows.h>
#include <string>
#include <optional>
struct Server {
    std::wstring host, password;
    UINT metadata = 7905, audio = 7906;
    bool tls = false, allowUntrusted = false;
    bool connectLocal = false, controlPlaybackOnServer = false;
};
std::optional<Server> EditServer(HWND parent, Server initial);

Server LoadServer();
void SaveServer(const Server& server);
