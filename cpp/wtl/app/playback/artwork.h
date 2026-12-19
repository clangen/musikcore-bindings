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
    void Read(musik::core::api::Context& context, musik::core::api::Playback& playback, HWND owner);
    void Complete(HWND owner);
    void Draw(HDC dc, RECT rect);
    double Reveal() const { return this->reveal; }
    bool Animating() const { return this->animationStart != 0; }
    void Tick(HWND owner);
    void Dismiss(HWND owner);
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
    void SetImage(HWND owner, Picture next);
    void FadeCover(HWND owner);
    void StartTransition(HWND owner, double target);
    unsigned revision = 0;
    std::vector<Job> jobs;
    Picture image, previous;
    ULONGLONG animationStart = 0;
    double reveal = 0, initialReveal = 0, targetReveal = 0, blend = 1;
    double previousOpacity = 0;
    bool collapseAfterFade = false;
};
