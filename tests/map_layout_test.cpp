#include "../main/map_layout.h"
#include "../main/map_navigation.h"

#include <cassert>
#include <cmath>

int main()
{
    using namespace KoRoFoMapLayout;
    static_assert(anchor_x == 270);
    static_assert(anchor_y == 672.5);
    static_assert(position_tip == 2 * position_base);
    static_assert(halo_tip > position_tip && halo_base > position_base && halo_half_width > position_half_width);
    for (double heading : {0.0, 90.0, 180.0, 270.0}) {
        MapRotation rotation(heading);
        auto origin = rotation.screen_point({0, 0}, anchor_x, anchor_y, 1);
        assert(origin.x == anchor_x && origin.y == anchor_y);
        auto forward = rotation.screen_point({std::sin(heading * 0.017453292519943295),
                                              std::cos(heading * 0.017453292519943295)}, anchor_x, anchor_y, 1);
        assert(std::fabs(forward.x - anchor_x) < 1e-8 && std::fabs(forward.y - (anchor_y - 1)) < 1e-8);
    }
}
