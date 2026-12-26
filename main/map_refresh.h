#pragma once

#include <cstdint>
#include <cmath>
#include "map_navigation.h"

constexpr int64_t map_refresh_min_us = 4 * 1000000;
constexpr double map_redraw_distance_metres = 5.0;
constexpr double map_redraw_heading_degrees = 8.0;

inline bool map_view_changed(const MapNavigation &navigation, bool drawn_fix,
                             double drawn_latitude, double drawn_longitude, double drawn_heading)
{
    if (!drawn_fix) return true;
    const MapPoint movement = project_map_position(navigation.latitude, navigation.longitude,
                                                   drawn_latitude, drawn_longitude);
    return std::hypot(movement.x, movement.y) >= map_redraw_distance_metres ||
        std::fabs(map_bearing_difference(navigation.heading, drawn_heading)) >= map_redraw_heading_degrees;
}

inline bool map_refresh_due(bool force, bool dirty, int64_t now_us, int64_t last_start_us)
{
    return force || (dirty && now_us - last_start_us >= map_refresh_min_us);
}
