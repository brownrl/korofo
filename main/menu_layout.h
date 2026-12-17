#pragma once

// Shared by the renderer and touch hit testing, in portrait screen pixels.
namespace KoRoFoMenu {
constexpr int bar = 38;
struct Rect {
    int x, y, w, h;
    bool contains(unsigned px, unsigned py) const {
        return px >= static_cast<unsigned>(x) && py >= static_cast<unsigned>(y) &&
               px < static_cast<unsigned>(x + w) && py < static_cast<unsigned>(y + h);
    }
};
constexpr Rect save = {24, 136, 492, 100};
constexpr Rect reset = {24, 256, 492, 100};
constexpr Rect komoot = {24, 396, 492, 100};
constexpr Rect back = {24, 846, 130, 90};
constexpr Rect previous = {166, 846, 202, 90};
constexpr Rect next = {380, 846, 136, 90};
constexpr Rect retry = {170, 590, 200, 80};
constexpr Rect flip = {24, 750, 492, 78};
constexpr Rect remove = {24, 848, 492, 78};
constexpr Rect route_arrow(unsigned index) { return {452, 132 + static_cast<int>(index) * 140, 64, 78}; }
}
