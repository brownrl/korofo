#pragma once

#include <algorithm>
#include <cmath>
#include "map_projection.h"

namespace KoRoFoRideSimulation {
constexpr double origin_latitude = 50.9462871;
constexpr double origin_longitude = 4.8232940;
constexpr double speed_metres_per_second = 10.0 / 3.6;
constexpr double radians = 0.017453292519943295;
constexpr double earth_radius_metres = 6371008.8;

// Ride north for 30 seconds, then east for 30 seconds, then stop.
inline MapPoint position(double seconds)
{
    double elapsed = std::clamp(seconds, 0.0, 60.0);
    double north = speed_metres_per_second * std::min(elapsed, 30.0);
    double east = speed_metres_per_second * std::max(0.0, elapsed - 30.0);
    return {origin_latitude + north / earth_radius_metres / radians,
            origin_longitude + east / (earth_radius_metres * std::cos(origin_latitude * radians)) / radians};
}
}
