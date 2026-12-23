#include "spectrum.h"
#include "shared/theme/theme.h"
#include "shared/drawing/panel.h"
#include <musikcore/visualizer.h>
#include <algorithm>
#include <cmath>

bool Spectrum::Update(const mc_context* context, int logicalWidth, bool playing) {
    auto now = std::chrono::steady_clock::now();
    float elapsed = std::chrono::duration<float>(now - last).count();
    last = now;
    int count = std::clamp(logicalWidth / 12, 8, 64);
    levels.resize(count);
    float bins[MC_VISUALIZER_SPECTRUM_BINS] {};
    uint32_t rate = 0;
    bool frame =
        playing && mc_visualizer_read_spectrum(context, bins, MC_VISUALIZER_SPECTRUM_BINS, &rate) == MC_OK && rate;
    if (frame && (edges.size() != count + 1 || rate != sampleRate)) {
        sampleRate = rate;
        edges.resize(count + 1);
        edges.front() = 1;
        int upper = std::clamp(int(11050.f * 512 / rate), count + 1, 256);

        for (int band = 1; band < count; ++band) {
            int ideal = int(65.f * std::pow(170.f, float(band) / count) * 512 / rate);
            edges[band] = std::clamp(ideal, edges[band - 1] + 1, upper - (count - band));
        }

        edges.back() = upper;
    }

    bool active = false;
    constexpr float fallPerSecond = 0.044f / 0.045f;

    for (int band = 0; band < count; ++band) {
        float level = 0.f;

        if (frame) {
            for (int i = edges[band]; i < edges[band + 1]; ++i) {
                if (std::isfinite(bins[i])) {
                    level = std::max(level, std::clamp((bins[i] - 26.f) / 59.f, 0.f, 1.f));
                }
            }
        }

        levels[band] = std::max(level, levels[band] - elapsed * fallPerSecond);
        active |= levels[band] > 0.f;
    }

    return active;
}

void Spectrum::Draw(HWND window, HDC dc, RECT rect) const {
    const auto isActive = [](float level) {
        return level > 0.f;
    };

    if (std::none_of(this->levels.begin(), this->levels.end(), isActive)) {
        return;
    }

    const int bands = int(levels.size());
    const int width = rect.right - rect.left, height = rect.bottom - rect.top - 2;

    // The caption is composited over the LEDs. A GDI fill would clear
    // their alpha before Windows blends the edges of the letters.
    const auto& palette = wtl::Theme::Current();
    const wtl::PanelBrush brush(window, palette.graphBackground, palette.background);

    // Paint each band once, then cut the horizontal gaps across all bands.
    // This keeps the number of acrylic fills small even at full volume.
    constexpr int rows = 8;
    for (int band = 0; band < bands; ++band) {
        const int lit = static_cast<int>(std::ceil(levels[band] * rows));
        if (!lit) {
            continue;
        }
        const RECT bar { rect.left + band * width / bands, rect.bottom - 1 - lit * height / rows,
            rect.left + (band + 1) * width / bands - 2, rect.bottom - 2 };
        if (!IsRectEmpty(&bar)) {
            brush.Fill(dc, bar);
        }
    }

    const wtl::PanelBrush background(window, palette.background);
    for (int row = 1; row < rows; ++row) {
        const int y = rect.bottom - 2 - row * height / rows;
        background.Fill(dc, { rect.left, y, rect.right, y + 1 });
    }
}
