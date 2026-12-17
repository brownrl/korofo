#include "../main/map_navigation.h"

#include <cassert>
#include <cmath>

namespace {
constexpr double degrees_per_metre = 180.0 / (3.141592653589793 * 6371008.8);

void near(double actual, double expected, double tolerance = 0.01)
{
    assert(std::fabs(actual - expected) < tolerance);
}
}

int main()
{
    MapNavigation navigation;
    navigation.update(0, 0);
    for (int i = 0; i < 20; i++) navigation.update((i % 2 ? 2 : -2) * degrees_per_metre, 0);
    assert(!navigation.has_heading);
    near(navigation.latitude, 0, 1e-10);

    navigation.update(10 * degrees_per_metre, 0);
    assert(!navigation.has_heading);
    near(navigation.latitude, 0, 1e-10);
    navigation.update(20 * degrees_per_metre, 0);
    assert(navigation.has_heading);
    near(navigation.heading, 0);
    // A stationary fix preserves the last heading.
    navigation.update(21 * degrees_per_metre, 0);
    near(navigation.heading, 0);

    navigation.reset();
    navigation.update(0, 0);
    navigation.update(0, 10 * degrees_per_metre);
    navigation.update(0, 20 * degrees_per_metre);
    near(navigation.heading, 90);

    // Alternating fixes beyond the movement threshold must not establish a heading.
    navigation.reset();
    navigation.update(0, 0);
    for (int i = 0; i < 10; i++) navigation.update((i % 2 ? 0 : 10) * degrees_per_metre, 0);
    assert(!navigation.has_heading);
    near(navigation.latitude, 0, 1e-10);

    navigation.update(1000 * degrees_per_metre, 0);
    assert(!navigation.has_heading);
    near(navigation.latitude, 1000 * degrees_per_metre, 1e-10);

    near(map_bearing_difference(2, 358), 4);
    near(map_bearing_difference(358, 2), -4);
    MapRotation north(0), east(90), south(180), west(270);
    MapPoint point = north.screen_point({0, 10}, 270, 650, 2);
    near(point.x, 270); near(point.y, 630);
    point = east.screen_point({10, 0}, 270, 650, 2);
    near(point.x, 270); near(point.y, 630);
    point = east.screen_point({0, 10}, 270, 650, 2);
    near(point.x, 250); near(point.y, 650);
    point = south.screen_point({0, -10}, 270, 650, 2);
    near(point.x, 270); near(point.y, 630);
    point = west.screen_point({-10, 0}, 270, 650, 2);
    near(point.x, 270); near(point.y, 630);
}
