#pragma once

#include "h3/h3api.h"

#include <cmath>
#include <cstdio>

inline bool map_cell_at(double latitude, double longitude, char *cell, size_t capacity)
{
    constexpr double radians = 0.017453292519943295;
    if (cell == nullptr || capacity < 16 || !std::isfinite(latitude) ||
        !std::isfinite(longitude) || latitude < -90 || latitude > 90 ||
        longitude < -180 || longitude > 180) return false;

    LatLng point = {latitude * radians, longitude * radians};
    H3Index index = H3_NULL;
    if (latLngToCell(&point, 7, &index) != E_SUCCESS || index == H3_NULL) return false;
    const int length = std::snprintf(cell, capacity, "%llx", static_cast<unsigned long long>(index));
    return length > 0 && static_cast<size_t>(length) < capacity;
}
