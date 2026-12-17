#pragma once

#include <cstddef>

struct GpxChevron {
    double latitude;
    double longitude;
    float bearing;
    double distance_from_start;
};

struct GpxPosition {
    double latitude;
    double longitude;
};

struct GpxAnchor {
    double latitude, longitude, distance_from_start;
};

struct GpxOverlay {
    GpxChevron *items;
    size_t count;
    GpxPosition start, end;
    bool has_endpoints;
    GpxAnchor *anchors;
    size_t anchor_count;
    double total_distance;
};

struct GpxRouteProgress {
    bool has_route, on_route;
    double remaining, total;
};

// Match the GPS fix to the nearest 50 m sample or segment endpoint.
GpxRouteProgress gpx_route_progress(const GpxOverlay &overlay, double latitude,
                                    double longitude, bool flipped, bool gps_fix,
                                    double previous_distance_from_start = -1);

struct GpxEndpoints {
    GpxPosition start, end;
};

inline GpxEndpoints gpx_route_endpoints(const GpxOverlay &overlay, bool flipped)
{
    return flipped ? GpxEndpoints{overlay.end, overlay.start} : GpxEndpoints{overlay.start, overlay.end};
}

enum class GpxOverlayResult { Ok, Invalid, NoTrack, TooLong, NoMemory };

// Build once when the GPX is downloaded. The source GPX is never modified.
GpxOverlayResult gpx_overlay_build(const char *gpx, size_t size, GpxOverlay &output);
void gpx_overlay_free(GpxOverlay &overlay);

// Screen angle clockwise from up, accounting for map rotation and Flip.
double gpx_chevron_screen_angle(double bearing, double map_heading, bool flipped);
