#include "loaded_route.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <climits>

namespace {
// A synthetic straight route around the emulator's default GPS position. The
// position starts approximately 300 m from the start and 700 m from the end.
constexpr char gpx[] =
    "<gpx><trk><trkseg>"
    "<trkpt lat='50.94358710037514' lon='4.823294045331577'/>"
    "<trkpt lat='50.95258710037514' lon='4.823294045331577'/>"
    "</trkseg></trk></gpx>";
}

bool indoor_test_load_route()
{
    KomootDownload download = {};
    download.gpx = static_cast<char *>(std::malloc(sizeof(gpx)));
    if (!download.gpx) return false;
    std::memcpy(download.gpx, gpx, sizeof(gpx));
    download.size = sizeof(gpx) - 1;
    if (gpx_overlay_build(download.gpx, download.size, download.overlay) != GpxOverlayResult::Ok) {
        std::free(download.gpx);
        return false;
    }
    std::snprintf(download.route.name, sizeof(download.route.name), "Indoor test route");
    download.route.has_distance = true;
    download.route.distance_km = download.overlay.total_distance / 1000;
    if (!loaded_route_set(download)) {
        gpx_overlay_free(download.overlay);
        std::free(download.gpx);
        return false;
    }
    puts("Indoor test route loaded; GPS position is simulated.");
    return true;
}

void indoor_test_report_progress(const GpxRouteProgress &progress, bool flipped)
{
    static long last_tenths = LONG_MIN;
    static bool last_flipped = false;
    long tenths = progress.has_route && progress.on_route ? std::lround(progress.remaining / 100) : -1;
    if (tenths == last_tenths && flipped == last_flipped) return;
    last_tenths = tenths;
    last_flipped = flipped;
    if (tenths < 0) puts("Indoor test: remaining distance unavailable.");
    else std::printf("Indoor test: %.1f km remaining (%s).\n", tenths / 10.0, flipped ? "flipped" : "forward");
}
