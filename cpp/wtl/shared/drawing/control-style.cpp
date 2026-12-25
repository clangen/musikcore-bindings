#include "control-style.h"
#include "panel.h"
#include "rounded.h"
#include "controls/sidebar.h"
#include "theme/theme.h"

namespace wtl {
    namespace {
        class SolidStyle final : public ControlStyle {
        public:
            SolidStyle()
            : ControlStyle(10, 2, 1) {}

            void DrawButton(HWND, HDC dc, RECT bounds, const Button& button) const override {
                const auto& [icon, size, enabled, hovered, pressed, focused] = button;
                const auto& palette = Theme::Current();
                const int centerX = (bounds.left + bounds.right - size) / 2;
                const int centerY = (bounds.top + bounds.bottom - size) / 2;
                COLORREF fill = pressed ? palette.controlPressed : hovered ? palette.controlHover : palette.control;
                SetDCBrushColor(dc, fill);
                FillRect(dc, &bounds, (HBRUSH) GetStockObject(DC_BRUSH));
                SetDCBrushColor(dc, palette.border);
                FrameRect(dc, &bounds, (HBRUSH) GetStockObject(DC_BRUSH));

                if (pressed) {
                    RECT inner = bounds;
                    InflateRect(&inner, -1, -1);
                    SetDCBrushColor(dc, palette.controlHover);
                    FrameRect(dc, &inner, (HBRUSH) GetStockObject(DC_BRUSH));
                }

                const int x = centerX + (pressed ? 1 : 0);
                const int y = centerY + (pressed ? 1 : 0);
                DrawIconEx(dc, x, y, icon, size, size, 0, nullptr, DI_NORMAL);
                if (!enabled) {
                    // The native disabled effect loses the alpha channel on themed icons.
                    constexpr BYTE disabledOverlayAlpha = 155;
                    Gdiplus::Graphics graphics(dc);
                    Gdiplus::SolidBrush shade(
                        Gdiplus::Color(disabledOverlayAlpha, GetRValue(fill), GetGValue(fill), GetBValue(fill)));
                    graphics.FillRectangle(&shade, x, y, size, size);
                }

                if (focused) {
                    SetDCBrushColor(dc, palette.accent);
                    FrameRect(dc, &bounds, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
                }
            }

            SidebarLayout DrawRow(HWND, HDC dc, RECT bounds, const SidebarRow& row) const override {
                const auto& palette = Theme::Current();
                auto brush = static_cast<HBRUSH>(GetStockObject(DC_BRUSH));
                const auto fill = row.heading ? palette.panel
                    : row.selected            ? palette.surface
                    : row.hovered             ? palette.hover
                                              : palette.background;
                SetDCBrushColor(dc, fill);
                FillRect(dc, &bounds, brush);
                if (!row.heading && (row.selected || row.hovered)) {
                    SetDCBrushColor(dc, row.selected ? palette.sidebarSelectionBorder : palette.border);
                    FrameRect(dc, &bounds, brush);
                    if (row.selected) {
                        RECT stripe = bounds;
                        stripe.right = stripe.left + SidebarMetrics(row.iconSize).stripe;
                        SetDCBrushColor(dc, palette.accent);
                        FillRect(dc, &stripe, brush);
                    }
                }
                if (row.focused) {
                    DrawFocusRect(dc, &bounds);
                }
                return { row.iconSize / 2, 0, palette.panel };
            }

            void DrawSlider(HWND bar, HDC dc, const Slider& slider) const override {
                const auto& [channel, fill, marker, vertical, focused] = slider;
                const int length = vertical ? channel.bottom - channel.top : channel.right - channel.left;
                RECT frame = channel;
                InflateRect(&frame, trackBorder, trackBorder);
                auto brush = static_cast<HBRUSH>(GetStockObject(DC_BRUSH));
                SetDCBrushColor(dc, Theme::Current().border);
                FrameRect(dc, &frame, brush);
                SetDCBrushColor(dc, Theme::Current().accent);
                FillRect(dc, &fill, brush);

                const int dpi = GetDpiForWindow(bar);
                const int thumbSize = std::min(length, MulDiv(9, dpi, USER_DEFAULT_SCREEN_DPI));
                const int outset = MulDiv(2, dpi, USER_DEFAULT_SCREEN_DPI);
                const int start = vertical ? channel.top : channel.left;
                const int leading = std::clamp(marker - thumbSize / 2, start, start + length - thumbSize);
                RECT thumb = vertical
                    ? RECT { channel.left - outset, leading, channel.right + outset, leading + thumbSize }
                    : RECT { leading, channel.top - outset, leading + thumbSize, channel.bottom + outset };
                SetDCBrushColor(dc, Theme::Current().surface);
                FillRect(dc, &thumb, brush);
                SetDCBrushColor(dc, Theme::Current().border);
                FrameRect(dc, &thumb, brush);

                if (focused) {
                    RECT client {};
                    GetClientRect(bar, &client);
                    DrawFocusRect(dc, &client);
                }
            }
        };

        static void DrawPanelIcon(HDC dc, HICON icon, int x, int y, int size, bool enabled) {
            if (!enabled) {
                // Dim the icon alone. A rectangular disabled overlay would cover the backdrop.
                RECT bounds { x, y, x + size, y + size };
                BLENDFUNCTION blend { AC_SRC_OVER, 0, 102, AC_SRC_ALPHA };
                BP_PAINTPARAMS params { sizeof(params), BPPF_ERASE, nullptr, &blend };
                HDC buffer = nullptr;
                if (auto handle = BeginBufferedPaint(dc, &bounds, BPBF_TOPDOWNDIB, &params, &buffer)) {
                    DrawIconEx(buffer, x, y, icon, size, size, 0, nullptr, DI_NORMAL);
                    EndBufferedPaint(handle, TRUE);
                    return;
                }
            }
            DrawIconEx(dc, x, y, icon, size, size, 0, nullptr, DI_NORMAL);
        }

        class AcrylicStyle final : public ControlStyle {
        public:
            AcrylicStyle()
            : ControlStyle(5, 9, 0) {}

            void DrawButton(HWND window, HDC dc, RECT bounds, const Button& button) const override {
                FillPanel(window, dc, bounds, Theme::Current().background);
                if (button.pressed || button.hovered || button.focused) {
                    const auto highlight = button.pressed ? PanelHighlight::Pressed : PanelHighlight::Hover;
                    DrawPanelHighlight(window, dc, bounds, highlight, button.focused);
                }
                const int x = (bounds.left + bounds.right - button.size) / 2;
                const int y = (bounds.top + bounds.bottom - button.size) / 2;
                DrawPanelIcon(dc, button.icon, x, y, button.size, button.enabled);
            }

            SidebarLayout DrawRow(HWND window, HDC dc, RECT bounds, const SidebarRow& row) const override {
                const int inset = MulDiv(row.iconSize, 5, 16);
                FillPanel(window, dc, bounds, Theme::Current().background);
                if (!row.heading && (row.selected || row.hovered || row.focused)) {
                    InflateRect(&bounds, -inset, -MulDiv(row.iconSize, 1, 16));
                    const auto highlight = row.selected ? PanelHighlight::Selection : PanelHighlight::Hover;
                    DrawPanelHighlight(window, dc, bounds, highlight, row.focused);
                }
                return { SidebarMetrics(row.iconSize).iconLeft, inset, CLR_INVALID };
            }

            void DrawSlider(HWND bar, HDC dc, const Slider& slider) const override {
                const auto& [channel, fill, marker, vertical, focused] = slider;
                const auto& colors = Theme::Current();
                const int dpi = GetDpiForWindow(bar);
                Gdiplus::Graphics graphics(dc);
                graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
                graphics.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
                const float radius = (channel.bottom - channel.top) / 2.f;
                RoundedBox(graphics, channel, radius, Tint(colors.foreground, 46));
                RoundedBox(graphics, fill, radius, Tint(IsWindowEnabled(bar) ? colors.accent : colors.border));

                const int width = MulDiv(10, dpi, USER_DEFAULT_SCREEN_DPI);
                const int height = MulDiv(14, dpi, USER_DEFAULT_SCREEN_DPI);
                const int x = marker - width / 2;
                const int y = (channel.top + channel.bottom - height) / 2;
                const bool light = !Theme::IsDark();
                const auto thumb = light ? colors.surface : colors.foreground;
                const auto edge = focused ? colors.accent : colors.border;
                RoundedBox(graphics, { x, y, x + width, y + height }, width / 2.f, Tint(thumb), Tint(edge),
                    focused || light ? dpi / float(USER_DEFAULT_SCREEN_DPI) : 0);
            }
        };
    }

    const ControlStyle& ControlStyle::Solid() {
        static const SolidStyle solid;
        return solid;
    }

    const ControlStyle& ControlStyle::For(HWND window) {
        static const AcrylicStyle acrylic;
        return HasBackdrop(window) ? acrylic : Solid();
    }
}
