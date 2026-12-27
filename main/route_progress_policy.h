#pragma once

#include <cstdint>

namespace KoRoFoRouteProgress {
constexpr int64_t check_interval_us = 10000000;

// Route changes and GPS fix transitions should be reflected immediately.
constexpr bool check_due(int64_t now_us, int64_t last_check_us, bool route_changed,
                         bool has_fix, bool had_fix, bool new_fix)
{
    return route_changed || has_fix != had_fix ||
        (has_fix && new_fix && (last_check_us < 0 || now_us - last_check_us >= check_interval_us));
}
}
