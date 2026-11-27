#pragma once
#include <windows.h>
#include <musikcore/musikcore.hpp>
#include <atlimage.h>
#include <future>
#include <functional>
#include <filesystem>

class Artwork {
public:
    ~Artwork();
    void Read(musik::core::api::Context& context, musik::core::api::Playback& playback, HWND owner, std::string source);
    void Complete(HWND owner);
    void Draw(HDC dc, RECT rect);
    bool Available() const { return bool(image); }
    void Clear();
    static constexpr UINT Ready = WM_APP + 10;

private:
    using Bytes = std::vector<uint8_t>;
    using Picture = std::unique_ptr<CImage>;
    struct Job {
        std::thread worker;
        unsigned revision;
        std::future<Picture> work;
        std::function<void()> miss;
    };
    void Decode(HWND owner, std::filesystem::path file, Bytes bytes, std::function<void()> miss = {});
    unsigned revision = 0;
    std::vector<Job> jobs;
    Picture image;
};
