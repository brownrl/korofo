#include "loaded_route.h"

#include <cstdlib>

namespace {
LoadedRoute current = {};
}

const LoadedRoute *loaded_route()
{
    return current.gpx ? &current : nullptr;
}

void loaded_route_clear()
{
    std::free(const_cast<char *>(current.gpx));
    current = {};
}

bool loaded_route_set(KomootDownload &download)
{
    if (!download.gpx || !download.size || download.error[0]) return false;
    loaded_route_clear();
    current = {download.route, download.gpx, download.size, false};
    download.gpx = nullptr;
    download.size = 0;
    return true;
}

bool loaded_route_toggle_flip()
{
    if (!current.gpx) return false;
    current.flipped = !current.flipped;
    return true;
}
