#include "../main/status_bar_layout.h"
#include <cassert>

int main()
{
    using namespace KoRoFoStatusBar;
    static_assert(bottom_height == 2 * top_height);
    static_assert(distance_inset == padding + 3);
    Layout layout;
    assert(place(140, 105, 140, layout));
    assert(layout.distance_x == distance_inset);
    assert(layout.time_x == (width - 105) / 2);
    assert(layout.route_x + 140 == width - distance_inset);
    assert(!place(200, 150, 220, layout));
    assert(!place(-1, 100, 100, layout));
    assert(display_distance_km(135.4) == 135.4);
    assert(display_distance_km(1000.0) == 999.9);
    assert(display_distance_km(-1.0) == 0.0);

    // Every accepted layout keeps the three fields separated and inset.
    for (int d = 50; d <= 220; d += 10) {
        for (int t = 70; t <= 130; t += 10) {
            for (int r = 40; r <= 300; r += 10) {
                if (!place(d, t, r, layout)) continue;
                assert(layout.distance_x + d + gap <= layout.time_x);
                assert(layout.time_x + t + gap <= layout.route_x);
                assert(layout.route_x + r == width - distance_inset);
            }
        }
    }
}
