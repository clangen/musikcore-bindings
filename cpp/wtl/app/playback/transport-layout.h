#pragma once

#include "playback-panel.h"
#include <algorithm>
#include <cmath>

// All measurements are logical pixels. The frame supplies a placement function
// that converts to the destination window's DPI and queues each child once.
namespace TransportLayout {
    constexpr int CompactThreshold = 300;
    constexpr int CompactSeekTop = 88;
    constexpr int MaxButtonsWidth = 160;
    constexpr int ButtonHeight = 24;
    constexpr int ButtonGap = 2;
    constexpr int CoverSize = 50;
    constexpr int CoverGap = 8;
    constexpr int MinVolumeWidth = 24;
    constexpr int MaxVolumeWidth = 76;
    constexpr int PercentWidth = 34;
    constexpr int LabelGap = 4;
    constexpr int SeekHeight = 22;
    constexpr int CompactHeight = CompactSeekTop + SeekHeight + 5;
    constexpr int TimeWidth = 34;
    constexpr int DurationWidth = 37;

    template<typename Move>
    int PlaceVolume(PlaybackPanel& transport, int available, int right, int center, Move&& move) {
        const int width = std::clamp(available / 3, MinVolumeWidth, MaxVolumeWidth);
        const int left = right - width - PercentWidth - LabelGap;
        constexpr int labelWidth = 24;
        constexpr int labelHeight = 16;
        constexpr int sliderHeight = 20;

        move(transport.volumeLabel, left - labelWidth - LabelGap, center - labelHeight / 2, labelWidth, labelHeight);
        move(transport.volume, left, center - sliderHeight / 2, width, sliderHeight);
        move(transport.volumePercent, left + width + LabelGap, center - labelHeight / 2, PercentWidth, labelHeight);

        return left - labelWidth - 2 * LabelGap;
    }

    template<typename Move>
    void PlaceDetails(
        int info, int top, int right, HWND coverView, PlaybackPanel& transport, double coverReveal, Move&& move) {
        // Advance the labels by the same fraction as the artwork and its gap.
        const int coverWidth = (int) std::lround(CoverSize * coverReveal);
        move(coverView, info, top + 5, coverWidth, CoverSize, coverWidth > 0);
        info += (int) std::lround((CoverSize + CoverGap) * coverReveal);

        const int volumeCenter = top + 20;
        const int textRight = PlaceVolume(transport, right - info, right, volumeCenter, move);
        const bool showCredits = transport.playingId || transport.loadingTrack;
        move(transport.nowPlaying, info, showCredits ? top + 5 : volumeCenter - 8, textRight - info, 16);
        move(transport.credits, info, top + 21, textRight - info, 15, showCredits);

        const int seekTop = top + 35;
        move(transport.elapsed, info, seekTop, TimeWidth, SeekHeight);
        move(transport.position, info + TimeWidth, seekTop, right - info - TimeWidth - DurationWidth, SeekHeight);
        move(transport.durationLabel, right - DurationWidth, seekTop, DurationWidth, SeekHeight);
    }

    template<typename Move>
    void Arrange(
        RECT playback, HWND coverView, HWND visualizer, PlaybackPanel& transport, double coverReveal, Move&& move) {
        const int left = playback.left;
        const int top = playback.top;
        const int width = std::max(0L, playback.right - playback.left);
        const bool compact = width < CompactThreshold;

        const HWND options[] { transport.shuffle, transport.repeat, transport.mute, visualizer };
        const HWND buttons[] { transport.previous, transport.playPause, transport.stop, transport.next };
        constexpr int count = _countof(buttons);
        static_assert(count == _countof(options));

        // In a narrow pane, place the artwork beside the buttons and move
        // the track details and seek bar into the space below both rows.
        const int controlsWidth = std::max(0, width - 4);
        const int coverSize = std::min(CoverSize, controlsWidth / 4);
        const int coverSpace = (int) std::lround((coverSize + 6) * coverReveal);
        const int rowWidth = compact ? std::max(0, controlsWidth - coverSpace) : std::min(MaxButtonsWidth, width / 3);
        const int rowLeft = compact ? left : left + 4;
        const int rowTop = compact ? top + 3 : top + 7;
        const int usable = rowWidth - (count - 1) * ButtonGap;

        for (int i = 0; i < count; ++i) {
            const int x = rowLeft + usable * i / count + i * ButtonGap;
            const int buttonWidth = usable * (i + 1) / count - usable * i / count;
            move(options[i], x, rowTop, buttonWidth, ButtonHeight);
            move(buttons[i], x, rowTop + ButtonHeight + ButtonGap, buttonWidth, ButtonHeight);
        }

        if (!compact) {
            const int lastButtonRight = rowLeft + rowWidth;
            PlaceDetails(lastButtonRight + CoverGap, top, playback.right - 5, coverView, transport, coverReveal, move);
            return;
        }

        const int right = left + controlsWidth;
        const int volumeCenter = top + 73;
        const int textRight = PlaceVolume(transport, controlsWidth, right, volumeCenter, move);
        const bool showCredits = transport.playingId || transport.loadingTrack;
        const int textLeft = left + 2;

        move(transport.nowPlaying, textLeft, showCredits ? top + 54 : volumeCenter - 8, textRight - textLeft, 16);
        move(transport.credits, textLeft, top + 71, textRight - textLeft, 15, showCredits);

        const int seekTop = top + CompactSeekTop;
        move(transport.elapsed, textLeft, seekTop, TimeWidth - 2, SeekHeight);
        move(transport.position, left + TimeWidth, seekTop, controlsWidth - 2 * TimeWidth, SeekHeight);
        move(transport.durationLabel, right - TimeWidth, seekTop, TimeWidth, SeekHeight);

        const int coverWidth = (int) std::lround(coverSize * coverReveal);
        move(coverView, left + rowWidth + 4, rowTop, coverWidth, coverSize, coverWidth > 0);
    }
}
