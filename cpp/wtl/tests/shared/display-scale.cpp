#include "layout/display-scale.h"
#undef NDEBUG
#include <cassert>
#include <cmath>
#include <initializer_list>

int main() {
    // Non-integer DPI and zoom must be combined before rounding. This
    // keeps 8-point text and adjacent controls on the same scale.
    for (UINT dpi : { 96, 110, 120, 132, 144, 168, 192, 216, 240, 288 }) {
        for (int zoom : { 70, 90, 100, 110, 125, 150, 180 }) {
            const wtl::DisplayScale scale(dpi, zoom);
            const auto factor = dpi / 96.0 * zoom / 100;
            assert(scale.FontHeight(8) == -static_cast<int>(8 * dpi * zoom / 7200.0 + 0.5));

            for (int logical : { 3, 4, 8, 16, 26, 34, 62, 650, 1000 }) {
                const int pixels = scale.Pixels(logical);
                assert(std::abs(pixels - logical * factor) <= 0.500001);
                assert(std::abs(scale.Logical(pixels) - logical) <= 1);
            }
        }
    }

    // Changing monitors and changing app zoom are independent operations.
    const wtl::DisplayScale zoomed(120, 120);
    const wtl::DisplayScale native(144);
    assert(zoomed.Pixels(26) == 39);
    assert(zoomed.Pixels(26) == native.Pixels(26));
    assert(zoomed.FontHeight(8) == native.FontHeight(8));
}
