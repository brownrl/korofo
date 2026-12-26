#include "../main/map_refresh.h"
#include "../main/map_ride_simulation.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>

namespace {
constexpr double radians = 0.017453292519943295;
constexpr double radius = 6371008.8;
MapPoint position(double seconds)
{
    return KoRoFoRideSimulation::position(seconds);
}
}

int main()
{
    MapNavigation navigation;
    auto origin = position(0);
    navigation.update(origin.x, origin.y);
    double drawn_lat = origin.x, drawn_lng = origin.y, drawn_heading = 0;
    int64_t last_start = 0, busy_until = 1200000;
    int last_fix = 0, frames = 0, straight_frames = 0;
    bool dirty = false;
    double max_lag = 0, max_gap = 0;
    for (int tick = 1; tick <= 120; ++tick) {
        int64_t now = tick * 500000LL;
        if (now < busy_until) continue;
        int fix = static_cast<int>(now / 1000000);
        if (fix != last_fix) {
            auto gps = position(fix);
            navigation.update(gps.x, gps.y);
            last_fix = fix;
        }
        dirty |= map_view_changed(navigation, true, drawn_lat, drawn_lng, drawn_heading);
        if (!map_refresh_due(false, dirty, now, last_start)) continue;
        double gap = (now - last_start) / 1000000.0;
        // The first movement needs two 6 m samples to establish heading.
        assert(gap >= 4.0 && gap <= (frames == 0 ? 6.5 : 5.0));
        if (now >= 12000000 && now < 30000000) {
            ++straight_frames;
            max_gap = std::fmax(max_gap, gap);
        }
        auto gps = position(fix);
        auto lag = project_map_position(gps.x, gps.y, navigation.latitude, navigation.longitude);
        if (navigation.has_heading) max_lag = std::fmax(max_lag, std::hypot(lag.x, lag.y));
        drawn_lat = navigation.latitude;
        drawn_lng = navigation.longitude;
        drawn_heading = navigation.heading;
        last_start = now;
        busy_until = now + 1200000; // A display update can block the UI task.
        dirty = false;
        ++frames;
    }
    assert(frames >= 12 && straight_frames >= 3);
    assert(max_lag < 3.0);
    assert(std::fabs(map_bearing_difference(drawn_heading, 90)) < 5);
    std::printf("10 km/h ride: %d frames, straight gaps up to %.1fs, GPS lag %.2fm, final heading %.1f degrees\n",
                frames, max_gap, max_lag, drawn_heading);

    // Small stationary changes must not cause repeated map updates.
    MapNavigation stationary;
    stationary.update(origin.x, origin.y);
    for (int i = 0; i < 30; ++i) {
        stationary.update(origin.x + (i % 2 ? 1 : -1) / radius / radians, origin.y);
        assert(!map_view_changed(stationary, true, origin.x, origin.y, 0));
    }

    MapNavigation course_navigation;
    for (int second = 0; second <= 35; ++second) {
        auto gps = position(second);
        course_navigation.update(gps.x, gps.y, true, second < 30 ? 0 : 90);
        if (second == 32) assert(std::fabs(map_bearing_difference(course_navigation.heading, 90)) < 2);
    }
    assert(std::fabs(map_bearing_difference(course_navigation.heading, 90)) < 3);
}
