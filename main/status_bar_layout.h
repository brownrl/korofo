#pragma once

#include <algorithm>
#include <cmath>

namespace KoRoFoStatusBar {
constexpr int width = 540;
constexpr int height = 960;
constexpr int top_height = 38;
constexpr int bottom_height = 76;
constexpr int bottom_y = height - bottom_height;
constexpr int padding = 8;
constexpr int distance_inset = padding + 3;
constexpr int gap = 12;
constexpr double max_display_distance_km = 999.9;

inline double display_distance_km(double distance)
{
    return std::isfinite(distance) ? std::clamp(distance, 0.0, max_display_distance_km) : 0.0;
}

struct Layout {
    int distance_x = distance_inset;
    int time_x = 0;
    int route_x = 0;
};

// Text widths come from the font's measured bounds, not assumed character widths.
inline bool place(int distance_width, int time_width, int route_width, Layout &out)
{
    if (distance_width < 0 || time_width < 0 || route_width < 0) return false;
    const int distance_end = distance_inset + distance_width;
    const int route_x = width - distance_inset - route_width;
    const int min_time_x = distance_end + gap;
    const int max_time_x = route_x - time_width - gap;
    if (min_time_x > max_time_x) return false;
    out = {};
    out.distance_x = distance_inset;
    out.time_x = std::clamp((width - time_width) / 2, min_time_x, max_time_x);
    out.route_x = route_x;
    return true;
}
}
