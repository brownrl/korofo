#pragma once

#include "komoot_service.h"

// Owned by the main UI task. The GPX remains in memory until replaced or removed.
// Other tasks must coordinate access before reading it.
struct LoadedRoute {
    KomootRoute route;
    const char *gpx;
    size_t size;
    bool flipped;
    GpxOverlay overlay;
};

const LoadedRoute *loaded_route();
// Takes ownership of the GPX and overlay on success.
bool loaded_route_set(KomootDownload &download);
void loaded_route_clear();
// Returns false when no route is loaded.
bool loaded_route_toggle_flip();
