#include "animation.h"
#include <commctrl.h>

namespace wtl {
    double Animation::Progress(ULONGLONG elapsedMs, UINT durationMs, Easing easing) {
        if (elapsedMs >= durationMs) {
            return 1;
        }
        const double t = static_cast<double>(elapsedMs) / durationMs;
        switch (easing) {
            case Easing::Smooth:
                return t * t * (3 - 2 * t);
            case Easing::EaseOut:
                return t * (2 - t);
            default:
                return t;
        }
    }

    void Animation::Start(HWND owner, UINT durationMs, Easing easing, std::function<void(double)> update) {
        Stop();
        if (!update) {
            return;
        }
        auto callback = std::make_shared<Callback>(std::move(update));
        BOOL enabled = FALSE;
        if (owner && durationMs && SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &enabled, 0) && enabled &&
            SetWindowSubclass(owner, Input, Id(), 0))
        {
            constexpr UINT intervalMs = 15;
            if (SetTimer(owner, Id(), intervalMs, nullptr)) {
                window = owner;
                duration = durationMs;
                start = GetTickCount64();
                curve = easing;
                tick = callback;
                (*callback)(0);
                return;
            }
            RemoveWindowSubclass(owner, Input, Id());
        }
        (*callback)(1);
    }

    void Animation::Stop() {
        if (window) {
            KillTimer(window, Id());
            RemoveWindowSubclass(window, Input, Id());
            window = nullptr;
            tick = {};
        }
    }

    LRESULT CALLBACK Animation::Input(HWND hwnd, UINT message, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR) {
        auto& self = *reinterpret_cast<Animation*>(id);
        if (message == WM_TIMER && w == id) {
            const double progress = Progress(GetTickCount64() - self.start, self.duration, self.curve);
            // The callback can stop this animation or start a second phase.
            auto update = self.tick;
            if (progress == 1) {
                self.Stop();
            }
            (*update)(progress);
            return 0;
        }
        if (message == WM_NCDESTROY) {
            self.Stop();
        }
        return DefSubclassProc(hwnd, message, w, l);
    }
}
