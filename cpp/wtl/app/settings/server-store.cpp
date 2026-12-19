#include "server.h"
#include "shared/text/encoding.h"
#include <musikcore/settings.hpp>
#include <wincrypt.h>
#include <iomanip>
#include <sstream>
#include <vector>

namespace {
    namespace api = musik::core::api;
    constexpr auto ServerKey = "WtlProtectedServer";
    constexpr DWORD MaxProtectedSize = 65536;

    struct OwnedBytes {
        DATA_BLOB bytes {};
        ~OwnedBytes() { LocalFree(bytes.pbData); }
    };
}

Server LoadServer() {
    std::string encoded;

    try {
        const api::Settings settings(MC_SETTINGS_APPLICATION);
        encoded = settings.GetString(ServerKey);
    }
    catch (const api::Error&) {
        return {};
    }

    if (encoded.empty() || encoded.size() > 4 * ((MaxProtectedSize + 2) / 3)) {
        return {};
    }

    DWORD length = 0;

    if (!CryptStringToBinaryA(encoded.c_str(), static_cast<DWORD>(encoded.size()), CRYPT_STRING_BASE64, nullptr,
            &length, nullptr, nullptr) ||
        !length || length > MaxProtectedSize)
    {
        return {};
    }

    std::vector<BYTE> bytes(length);

    if (!CryptStringToBinaryA(encoded.c_str(), static_cast<DWORD>(encoded.size()), CRYPT_STRING_BASE64, bytes.data(),
            &length, nullptr, nullptr))
    {
        return {};
    }

    DATA_BLOB input { length, bytes.data() };
    OwnedBytes plain;

    if (!CryptUnprotectData(&input, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &plain.bytes)) {
        return {};
    }

    std::istringstream data(std::string((char*) plain.bytes.pbData, plain.bytes.cbData));
    Server s;
    std::string host, password;

    if (!(data >> std::quoted(host) >> s.metadata >> s.audio >> s.tls >> s.allowUntrusted >> std::quoted(password))) {
        return {};
    }

    s.host = wtl::Wide(host);
    s.password = wtl::Wide(password);
    data >> s.connectLocal >> s.controlPlaybackOnServer;

    return s;
}

void SaveServer(const Server& s) {
    std::ostringstream data;
    data << std::quoted(wtl::Utf8(s.host)) << ' ' << s.metadata << ' ' << s.audio << ' ' << s.tls << ' '
         << s.allowUntrusted << ' ' << std::quoted(wtl::Utf8(s.password)) << ' ' << s.connectLocal << ' '
         << s.controlPlaybackOnServer;
    auto bytes = data.str();
    DATA_BLOB input { (DWORD) bytes.size(), (BYTE*) bytes.data() };
    OwnedBytes encrypted;

    if (!CryptProtectData(
            &input, L"musikcube WTL server", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &encrypted.bytes))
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

    api::Settings settings(MC_SETTINGS_APPLICATION);
    settings.SetString(ServerKey, encoded.c_str());

    if (settings.Save() != MC_OK) {
        throw std::runtime_error("Could not save server settings.");
    }
}
