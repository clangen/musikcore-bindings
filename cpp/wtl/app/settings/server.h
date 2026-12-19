#pragma once
#include <windows.h>
#include <string>
#include <optional>
struct Server {
    std::wstring host, password;
    UINT metadata = 7905, audio = 7906;
    bool tls = false, allowUntrusted = false;
    bool connectLocal = false, controlPlaybackOnServer = false;
    bool MatchesEndpoint(const Server& other) const {
        return host == other.host && password == other.password && metadata == other.metadata && audio == other.audio &&
            tls == other.tls && allowUntrusted == other.allowUntrusted;
    }
};

std::optional<Server> EditServer(HWND parent, Server initial);

Server LoadServer();
void SaveServer(const Server& server);
