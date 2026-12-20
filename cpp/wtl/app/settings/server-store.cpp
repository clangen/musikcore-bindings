#include "server.h"
#include "shared/text/encoding.h"
#include <musikcore/settings.hpp>
#include <wincrypt.h>
#include <algorithm>
#include <iomanip>
#include <sstream>
#include <stdexcept>
#include <unordered_set>

namespace {
    namespace api = musik::core::api;
    constexpr auto ProfilesKey = "WtlProtectedConnections";
    constexpr auto TabOrderKey = "WtlLibraryTabOrder";
    constexpr auto SelectedKey = "WtlSelectedConnection";
    constexpr auto LegacyServerKey = "WtlProtectedServer";
    constexpr auto LegacySelectionKey = "WtlRemoteLibrarySelected";
    constexpr DWORD MaxProtectedSize = 65536;

    struct OwnedBytes {
        DATA_BLOB bytes {};
        ~OwnedBytes() { LocalFree(bytes.pbData); }
    };

    std::string Unprotect(const std::string& encoded) {
        if (encoded.empty() || encoded.size() > 4 * ((MaxProtectedSize + 2) / 3)) {
            throw std::runtime_error("Could not read the protected connection settings.");
        }

        DWORD length = 0;

        if (!CryptStringToBinaryA(encoded.c_str(), static_cast<DWORD>(encoded.size()), CRYPT_STRING_BASE64, nullptr,
                &length, nullptr, nullptr) ||
            !length || length > MaxProtectedSize)
        {
            throw std::runtime_error("Could not read the protected connection settings.");
        }

        std::vector<BYTE> bytes(length);

        if (!CryptStringToBinaryA(encoded.c_str(), static_cast<DWORD>(encoded.size()), CRYPT_STRING_BASE64,
                bytes.data(), &length, nullptr, nullptr))
        {
            throw std::runtime_error("Could not read the protected connection settings.");
        }

        DATA_BLOB input { length, bytes.data() };
        OwnedBytes plain;

        if (!CryptUnprotectData(&input, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &plain.bytes)) {
            throw std::runtime_error("Could not read the protected connection settings.");
        }

        return { reinterpret_cast<const char*>(plain.bytes.pbData), plain.bytes.cbData };
    }

    std::string Protect(const std::string& bytes) {
        if (bytes.size() > MaxProtectedSize) {
            throw std::runtime_error("The connection settings are too large.");
        }

        DATA_BLOB input { (DWORD) bytes.size(), (BYTE*) bytes.data() };
        OwnedBytes encrypted;

        if (!CryptProtectData(&input, L"musikcube WTL connections", nullptr, nullptr, nullptr,
                CRYPTPROTECT_UI_FORBIDDEN, &encrypted.bytes))
        {
            throw std::runtime_error("Could not protect server settings.");
        }

        constexpr DWORD encoding = CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF;
        DWORD length = 0;

        if (encrypted.bytes.cbData > MaxProtectedSize ||
            !CryptBinaryToStringA(encrypted.bytes.pbData, encrypted.bytes.cbData, encoding, nullptr, &length))
        {
            throw std::runtime_error("Could not encode server settings.");
        }

        std::string encoded(length, '\0');

        if (!CryptBinaryToStringA(encrypted.bytes.pbData, encrypted.bytes.cbData, encoding, encoded.data(), &length)) {
            throw std::runtime_error("Could not encode server settings.");
        }

        encoded.resize(length);
        return encoded;
    }

    Server ReadEndpoint(std::istream& data, bool legacy) {
        Server server;
        std::string host;
        std::string password;
        if (!(data >> std::quoted(host) >> server.metadata >> server.audio >> server.tls >> server.allowUntrusted >>
                std::quoted(password)))
        {
            throw std::runtime_error("Invalid saved server.");
        }

        server.host = wtl::Wide(host);
        server.password = wtl::Wide(password);

        // The first single-server format predates the two playback options.
        bool usedDaemon = false;
        if (!(data >> usedDaemon >> server.controlPlaybackOnServer) && !legacy) {
            throw std::runtime_error("Invalid saved server options.");
        }

        // Daemon profiles ignored the saved endpoint fields. Never reuse those
        // credentials or silently connect to an unverified loopback service.
        if (usedDaemon) {
            const bool control = server.controlPlaybackOnServer;
            server = Server {};
            server.host = L"localhost";
            server.open = false;
            server.controlPlaybackOnServer = control;
        }

        return server;
    }

    void Save(api::Settings& settings) {
        if (settings.Save() != MC_OK) {
            throw std::runtime_error("Could not save connection settings.");
        }
    }
}

std::wstring Server::Title() const {
    return name.empty() ? host : name;
}

bool Server::SameEndpoint(const Server& other) const {
    return _wcsicmp(host.c_str(), other.host.c_str()) == 0 && metadata == other.metadata && audio == other.audio &&
        tls == other.tls;
}

bool Server::CanReuse(const Server& other) const {
    return SameEndpoint(other) && password == other.password && allowUntrusted == other.allowUntrusted;
}

const Server* FindServer(const Servers& profiles, ServerId id) {
    for (const auto& profile : profiles) {
        if (profile.id == id) {
            return &profile;
        }
    }

    return nullptr;
}

ServerId NextServerId(const Servers& profiles) {
    ServerId next = 1;
    for (const auto& profile : profiles) {
        next = std::max(next, profile.id + 1);
    }

    return next;
}

std::wstring ValidateServers(const Servers& profiles) {
    for (auto it = profiles.begin(); it != profiles.end(); ++it) {
        if (it->host.empty() || !it->metadata || it->metadata > UINT16_MAX || !it->audio || it->audio > UINT16_MAX) {
            return L"Enter a host and ports from 1 to 65535.";
        }

        const auto title = it->Title();
        for (auto prior = profiles.begin(); prior != it; ++prior) {
            if (CompareStringOrdinal(title.c_str(), -1, prior->Title().c_str(), -1, TRUE) == CSTR_EQUAL) {
                return L"Connection names must be unique.";
            }
        }
    }

    return {};
}

SavedConnections LoadConnections() {
    const api::Settings settings(MC_SETTINGS_APPLICATION);
    const auto encoded = settings.GetString(ProfilesKey);
    SavedConnections saved;

    if (encoded.empty()) {
        const auto legacy = settings.GetString(LegacyServerKey);
        if (legacy.empty()) {
            return saved;
        }

        std::istringstream data(Unprotect(legacy));
        auto server = ReadEndpoint(data, true);
        server.id = NextServerId(saved.profiles);
        server.open = server.open && settings.GetBool(LegacySelectionKey);
        saved.selected = server.open ? server.id : LocalLibrary;
        saved.profiles.push_back(std::move(server));
        SaveConnections(saved.profiles, saved.selected);
        return saved;
    }

    std::istringstream data(Unprotect(encoded));
    std::unordered_set<ServerId> ids;
    while (data >> std::ws && !data.eof()) {
        ServerId id;
        bool open;
        std::string name;
        if (!(data >> id >> open >> std::quoted(name)) || id <= LocalLibrary || id == INT32_MAX ||
            !ids.insert(id).second)
        {
            throw std::runtime_error("Invalid saved connection.");
        }

        auto server = ReadEndpoint(data, false);
        server.id = id;
        server.name = wtl::Wide(name);
        server.open = server.open && open;
        saved.profiles.push_back(std::move(server));
    }

    const auto problem = ValidateServers(saved.profiles);
    if (!problem.empty()) {
        throw std::runtime_error(wtl::Utf8(problem));
    }

    const auto* selected = FindServer(saved.profiles, settings.GetInt(SelectedKey));
    if (selected && selected->open) {
        saved.selected = selected->id;
    }

    return saved;
}

void SaveConnections(const Servers& profiles, ServerId selected) {
    std::ostringstream data;
    // Protect the entire list together, including the empty list after the last removal.
    data << '\n';
    // Preserve the old field position for readers of the protected profile format.
    constexpr bool legacyDaemon = false;
    for (const auto& s : profiles) {
        data << s.id << ' ' << s.open << ' ' << std::quoted(wtl::Utf8(s.name)) << ' ' << std::quoted(wtl::Utf8(s.host))
             << ' ' << s.metadata << ' ' << s.audio << ' ' << s.tls << ' ' << s.allowUntrusted << ' '
             << std::quoted(wtl::Utf8(s.password)) << ' ' << legacyDaemon << ' ' << s.controlPlaybackOnServer << '\n';
    }

    const auto encoded = Protect(data.str());
    api::Settings settings(MC_SETTINGS_APPLICATION);
    settings.Write({ api::Setting(ProfilesKey, std::string_view(encoded)), api::Setting(SelectedKey, selected),
        api::Setting(LegacyServerKey, std::string_view("")), api::Setting(LegacySelectionKey, false) });
    Save(settings);
}

void SaveSelectedConnection(ServerId selected) {
    api::Settings settings(MC_SETTINGS_APPLICATION);
    settings.SetInt(SelectedKey, selected);
    Save(settings);
}

std::vector<ServerId> LoadTabOrder() {
    const api::Settings settings(MC_SETTINGS_APPLICATION);
    std::istringstream data(settings.GetString(TabOrderKey));
    std::vector<ServerId> order;
    ServerId id;
    while (data >> id) {
        order.push_back(id);
    }
    return order;
}

void SaveTabOrder(const std::vector<ServerId>& order) {
    std::ostringstream data;
    for (auto id : order) {
        data << id << ' ';
    }

    api::Settings settings(MC_SETTINGS_APPLICATION);
    settings.SetString(TabOrderKey, data.str().c_str());
    Save(settings);
}
