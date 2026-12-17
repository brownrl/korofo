#pragma once

#include <cmath>

struct MapPoint {
    double x;
    double y;
};

// Match the spherical azimuthal equidistant projection used by the tile builder.
inline MapPoint project_map_position(double latitude, double longitude,
                                     double origin_latitude, double origin_longitude)
{
    constexpr double radians = 0.017453292519943295;
    constexpr double earth_radius_metres = 6371008.8;
    const double lat = latitude * radians;
    const double origin = origin_latitude * radians;
    const double delta = std::remainder(longitude - origin_longitude, 360.0) * radians;
    const double cosine = std::fmax(-1.0, std::fmin(1.0,
        std::sin(origin) * std::sin(lat) + std::cos(origin) * std::cos(lat) * std::cos(delta)));
    const double distance = std::acos(cosine);
    const double sine = std::sin(distance);
    const double scale = std::fabs(sine) < 1e-12 ? 1.0 : distance / sine;
    return {
        earth_radius_metres * scale * std::cos(lat) * std::sin(delta),
        earth_radius_metres * scale * (std::cos(origin) * std::sin(lat)
            - std::sin(origin) * std::cos(lat) * std::cos(delta)),
    };
}
