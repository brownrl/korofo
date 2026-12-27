#pragma once
#include "status_bar_layout.h"

// Shared by the renderer and touch hit testing, in portrait screen pixels.
namespace KoRoFoMenu {
constexpr int bar = KoRoFoStatusBar::bottom_height;
struct Rect {
    int x, y, w, h;
    bool contains(unsigned px, unsigned py) const {
        return px >= static_cast<unsigned>(x) && py >= static_cast<unsigned>(y) &&
               px < static_cast<unsigned>(x + w) && py < static_cast<unsigned>(y + h);
    }
};
constexpr Rect save = {24, 136, 240, 100};
constexpr Rect reset = {276, 136, 240, 100};
constexpr int menu_divider_y = 266;
constexpr Rect komoot = {24, 300, 492, 100};
constexpr int route_top_y = 432, route_bottom_y = 565;
constexpr Rect route_qr = {414, 451, 102, 94};
constexpr Rect qr_modal = {20, 150, 500, 635};
constexpr Rect qr_close = {442, 164, 60, 60};
constexpr Rect back = {24, 805, 130, 70};
constexpr Rect previous = {166, 805, 202, 70};
constexpr Rect next = {380, 805, 136, 70};
constexpr Rect retry = {170, 590, 200, 80};
constexpr Rect flip = {24, 590, 240, 90};
constexpr Rect remove = {276, 590, 240, 90};
constexpr Rect power_off = {24, 750, 492, 80};
constexpr bool power_off_locked(bool activity_busy, bool upload_pending) {
    return activity_busy || upload_pending;
}
constexpr Rect route_arrow(unsigned index) { return {452, 132 + static_cast<int>(index) * 140, 64, 78}; }
}
