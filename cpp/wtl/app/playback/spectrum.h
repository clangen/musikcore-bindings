#pragma once
#include <windows.h>
#include <musikcore/context.h>
#include <vector>
#include <chrono>

class Spectrum {
public:
    bool Update(const mc_context* context, int logicalWidth, bool playing);
    void Draw(HWND window, HDC dc, RECT rect) const;

private:
    std::vector<float> levels;
    std::vector<int> edges;
    unsigned sampleRate = 0;
    std::chrono::steady_clock::time_point last = std::chrono::steady_clock::now();
};
