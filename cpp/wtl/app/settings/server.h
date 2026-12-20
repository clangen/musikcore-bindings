#pragma once

#include <windows.h>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

using ServerId = int32_t;
inline constexpr ServerId LocalLibrary = 0;

struct Server {
    ServerId id = LocalLibrary;
    bool open = true;
    std::wstring name;
    std::wstring host;
    std::wstring password;
    UINT metadata = 7905;
    UINT audio = 7906;
    bool tls = false;
    bool allowUntrusted = false;
    bool controlPlaybackOnServer = false;

    std::wstring Title() const;
    bool SameEndpoint(const Server& other) const;
    bool CanReuse(const Server& other) const;
};

using Servers = std::vector<Server>;

const Server* FindServer(const Servers& profiles, ServerId id);
ServerId NextServerId(const Servers& profiles);
std::wstring ValidateServers(const Servers& profiles);

struct SavedConnections {
    Servers profiles;
    ServerId selected = LocalLibrary;
};

SavedConnections LoadConnections();
void SaveConnections(const Servers& profiles, ServerId selected);
void SaveSelectedConnection(ServerId selected);
std::vector<ServerId> LoadTabOrder();
void SaveTabOrder(const std::vector<ServerId>& order);

std::optional<Servers> EditConnections(
    HWND parent, const Servers& profiles, ServerId selected, const std::wstring& error);
