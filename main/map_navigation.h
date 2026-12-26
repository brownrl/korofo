#pragma once

#include <cmath>
#include "map_projection.h"

// Bearings are degrees clockwise from north. Prefer a moving GPS course and
// use consistent displacement samples when course is unavailable.
inline double map_bearing_difference(double to, double from)
{
    return std::remainder(to - from, 360.0);
}

inline double map_normalize_bearing(double bearing)
{
    double result = std::fmod(bearing, 360.0);
    return result < 0 ? result + 360.0 : result;
}

inline double map_vector_bearing(MapPoint delta)
{
    constexpr double degrees = 57.29577951308232;
    return map_normalize_bearing(std::atan2(delta.x, delta.y) * degrees);
}

struct MapNavigation {
    bool initialized = false;
    bool has_candidate = false;
    bool has_heading = false;
    double latitude = 0;
    double longitude = 0;
    double sample_latitude = 0;
    double sample_longitude = 0;
    double heading = 0;
    double candidate = 0;

    void reset() { *this = {}; }

    void update(double lat, double lng, bool has_course = false, double course = 0)
    {
        if (!std::isfinite(lat) || !std::isfinite(lng) ||
            std::fabs(lat) > 90 || std::fabs(lng) > 180) return;
        has_course = has_course && std::isfinite(course) && course >= 0 && course <= 360;
        if (!initialized) {
            initialized = true;
            latitude = sample_latitude = lat;
            longitude = sample_longitude = lng;
            if (has_course) { heading = map_normalize_bearing(course); has_heading = true; }
            return;
        }
        MapPoint delta = project_map_position(lat, lng, sample_latitude, sample_longitude);
        double distance = std::hypot(delta.x, delta.y);
        // A large relocation starts a new track, as when the device is moved while off.
        if (distance > 250.0) {
            reset();
            update(lat, lng, has_course, course);
            return;
        }
        if (has_course) {
            if (!has_heading) heading = map_normalize_bearing(course);
            else {
                double change = map_bearing_difference(course, heading);
                if (std::fabs(change) >= 3.0) heading = map_normalize_bearing(heading + change * 0.75);
            }
            has_heading = true;
        }
        // Once movement is confirmed, follow each fix with a small deadband.
        // Heading samples remain independent of the displayed position.
        if (has_heading) {
            const MapPoint position_delta = project_map_position(lat, lng, latitude, longitude);
            if (std::hypot(position_delta.x, position_delta.y) >= 2.0) {
                latitude = lat;
                longitude = lng;
            }
        }
        // Accumulate small movements against the last sample.
        if (distance < 6.0) return;
        sample_latitude = lat;
        sample_longitude = lng;
        double bearing = map_vector_bearing(delta);
        if (has_candidate && std::fabs(map_bearing_difference(bearing, candidate)) <= 45.0) {
            // Only move the map after two consistent displacements.
            latitude = lat;
            longitude = lng;
            double confirmed = map_normalize_bearing(candidate + map_bearing_difference(bearing, candidate) * 0.5);
            if (!has_course && !has_heading) {
                heading = confirmed;
                has_heading = true;
            } else if (!has_course) {
                double change = map_bearing_difference(confirmed, heading);
                if (std::fabs(change) >= 3.0) heading = map_normalize_bearing(heading + change * 0.5);
            }
        }
        candidate = bearing;
        has_candidate = true;
    }
};

// Compute the rotation once per frame, then transform local east/north points.
struct MapRotation {
    double cosine;
    double sine;

    explicit MapRotation(double heading)
    {
        constexpr double radians = 0.017453292519943295;
        cosine = std::cos(heading * radians);
        sine = std::sin(heading * radians);
    }

    MapPoint screen_point(MapPoint displacement, double anchor_x, double anchor_y, double pixels_per_metre) const
    {
        double right = displacement.x * cosine - displacement.y * sine;
        double forward = displacement.x * sine + displacement.y * cosine;
        return {anchor_x + right * pixels_per_metre, anchor_y - forward * pixels_per_metre};
    }
};
