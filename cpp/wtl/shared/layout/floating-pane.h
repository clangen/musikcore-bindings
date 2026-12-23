#pragma once
#include "child-layout.h"
#include "drawing/frame.h"
#include <functional>
#include <utility>
#include <vector>

namespace wtl {
    // The host owns the pane object and can reparent the children back into its
    // dock when it receives the close message. User data is borrowed by the HWND.
    struct FloatingPane {
        HWND owner = nullptr;
        int index = 0;
        UINT movingMessage = 0;
        UINT movedMessage = 0;
        UINT closeMessage = 0;
        HWND window = nullptr;
        HWND heading = nullptr;
        bool moving = false;
        Frame frame;
        SIZE initial {};
        std::vector<std::pair<HWND, RECT>> children;

        static constexpr int HeaderHeight = 20;
        std::function<void()> dpiChanged;
        std::function<int(int)> scale;
        std::function<HFONT()> font;
        // An optional content height leaves only the side borders resizable.
        std::function<int(int)> clientHeight;
        std::function<void(ChildLayout&, int)> arrangeContent;
        bool fixedHeading = false;

        void Arrange(int width, int height);
        void RefreshLayout();
        void AttachHeading();
        static LRESULT CALLBACK WindowProc(HWND hwnd, UINT message, WPARAM w, LPARAM l);
        static LRESULT CALLBACK HeadingInput(HWND hwnd, UINT message, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR data);
    };
}
