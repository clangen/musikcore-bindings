#include "acrylic.h"
#include "shared/drawing/panel.h"
#include <dwmapi.h>

namespace {
    bool TransparencyAllowed() {
        HIGHCONTRASTW contrast { sizeof(contrast) };
        if (!SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0) ||
            (contrast.dwFlags & HCF_HIGHCONTRASTON))
        {
            return false;
        }

        DWORD transparency = 0;
        DWORD size = sizeof(transparency);
        return RegGetValueW(HKEY_CURRENT_USER, LR"(Software\Microsoft\Windows\CurrentVersion\Themes\Personalize)",
                   L"EnableTransparency", RRF_RT_REG_DWORD, nullptr, &transparency, &size) == ERROR_SUCCESS &&
            transparency;
    }
}

Acrylic::Acrylic()
: initialized(SUCCEEDED(BufferedPaintInit())) {
}

Acrylic::~Acrylic() {
    if (initialized) {
        BufferedPaintUnInit();
    }
}

void Acrylic::Apply(HWND window, bool requested) {
    const bool allowed = initialized && TransparencyAllowed();
    const auto type = requested && allowed ? DWMSBT_TRANSIENTWINDOW : DWMSBT_AUTO;
    available = SUCCEEDED(DwmSetWindowAttribute(window, DWMWA_SYSTEMBACKDROP_TYPE, &type, sizeof(type))) && allowed;

    // A single sheet covers the entire client area, independent of docking,
    // splitters and resize previews. Only native controls need an opaque layer.
    const MARGINS full { -1, -1, -1, -1 };
    if (requested && available && SUCCEEDED(DwmExtendFrameIntoClientArea(window, &full)) &&
        SetPropW(window, wtl::BackdropProperty, reinterpret_cast<HANDLE>(this)))
    {
        active = true;
        return;
    }

    RemovePropW(window, wtl::BackdropProperty);
    if (active || type == DWMSBT_TRANSIENTWINDOW) {
        const MARGINS none {};
        DwmExtendFrameIntoClientArea(window, &none);
        const auto reset = DWMSBT_AUTO;
        DwmSetWindowAttribute(window, DWMWA_SYSTEMBACKDROP_TYPE, &reset, sizeof(reset));
    }
    active = false;
}

void Acrylic::ExcludeLayeredChildren(HWND frame, HDC dc) {
    // Windows can erase behind a layered list while the resize preview takes
    // over or hands it back. Keep those pixels intact on screen. The preview
    // bitmap itself needs the complete background before it draws the lists.
    if (GetObjectType(dc) != OBJ_DC) {
        return;
    }
    for (HWND child = GetWindow(frame, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
        if (!(GetWindowLongPtrW(child, GWL_EXSTYLE) & WS_EX_LAYERED) || !IsWindowVisible(child)) {
            continue;
        }
        RECT bounds {};
        GetWindowRect(child, &bounds);
        MapWindowPoints(nullptr, frame, reinterpret_cast<POINT*>(&bounds), 2);
        ExcludeClipRect(dc, bounds.left, bounds.top, bounds.right, bounds.bottom);
    }
}

void Acrylic::Opaque(HWND child) const {
    if (!child) {
        return;
    }
    const auto style = GetWindowLongPtrW(child, GWL_EXSTYLE);
    if (active && !(style & WS_EX_LAYERED)) {
        SetWindowLongPtrW(child, GWL_EXSTYLE, style | WS_EX_LAYERED);
        if (!SetLayeredWindowAttributes(child, 0, 255, LWA_ALPHA)) {
            SetWindowLongPtrW(child, GWL_EXSTYLE, style);
        }
    }
    else if (!active && (style & WS_EX_LAYERED)) {
        SetWindowLongPtrW(child, GWL_EXSTYLE, style & ~WS_EX_LAYERED);
    }
}
