#pragma once

#include "status_bar_layout.h"

namespace KoRoFoMapLayout {
constexpr double anchor_x = KoRoFoStatusBar::width / 2.0;
// Measure from the bottom of the map area, between the two status bars.
constexpr double anchor_y = KoRoFoStatusBar::bottom_y -
    (KoRoFoStatusBar::bottom_y - KoRoFoStatusBar::top_height) / 4.0;

constexpr int position_tip = 22;
constexpr int position_base = 11;
constexpr int position_half_width = 13;
constexpr int halo_tip = 26;
constexpr int halo_base = 15;
constexpr int halo_half_width = 17;
}
