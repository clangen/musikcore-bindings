#include "server.h"
#include "text.h"
#include "config-path.h"
#include <wincrypt.h>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>
namespace {
    std::filesystem::path Location() {
        return GuiConfigDirectory() / L"server.dat";
    }
    struct OwnedBytes {
        DATA_BLOB bytes {};
        ~OwnedBytes() { LocalFree(bytes.pbData); }
    };
}
Server LoadServer() {
    std::ifstream file(Location(), std::ios::binary);
    if (!file) {
        return {};
    }
    std::string bytes((std::istreambuf_iterator<char>(file)), {});
    if (bytes.empty() || bytes.size() > 65536) {
        return {};
    }
    DATA_BLOB input { (DWORD) bytes.size(), (BYTE*) bytes.data() };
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
    s.host = Wide(host);
    s.password = Wide(password);
    return s;
}
void SaveServer(const Server& s) {
    std::ostringstream data;
    data << std::quoted(Utf8(s.host)) << ' ' << s.metadata << ' ' << s.audio << ' ' << s.tls << ' ' << s.allowUntrusted
         << ' ' << std::quoted(Utf8(s.password));
    auto bytes = data.str();
    DATA_BLOB input { (DWORD) bytes.size(), (BYTE*) bytes.data() };
    OwnedBytes encrypted;
    if (!CryptProtectData(
            &input, L"musikcube WTL server", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &encrypted.bytes))
    {
        throw std::runtime_error("Could not protect server settings.");
    }
    auto destination = Location();
    std::filesystem::create_directories(destination.parent_path());
    auto temporary = destination;
    temporary += std::to_wstring(GetCurrentProcessId()) + L".tmp";
    std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
    file.write((const char*) encrypted.bytes.pbData, encrypted.bytes.cbData);
    file.close();
    if (!file ||
        !MoveFileExW(temporary.c_str(), destination.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
    {
        throw std::runtime_error("Could not save server settings.");
    }
}
