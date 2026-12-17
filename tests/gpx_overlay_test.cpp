#include "../main/gpx_overlay.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace {
constexpr double R = 6371008.8;
constexpr double DEG = 57.29577951308232;
double degrees(double metres) { return metres / R * DEG; }
bool near(double a, double b, double tolerance = 0.02) { return std::fabs(a - b) < tolerance; }
GpxOverlayResult build(const char *xml, GpxOverlay &overlay)
{
    return gpx_overlay_build(xml, std::strlen(xml), overlay);
}
}

int main()
{
    GpxOverlay overlay = {};
    char xml[1024];
    // Two 75 m legs, east then north. The second arrow falls on the second leg.
    std::snprintf(xml, sizeof(xml),
        "<gpx><trk><trkseg><trkpt lat='0' lon='0'/>"
        "<trkpt lon='%0.12f' lat='0'><ele>1</ele></trkpt>"
        "<trkpt lat='%0.12f' lon='%0.12f'/></trkseg></trk></gpx>",
        degrees(75), degrees(75), degrees(75));
    assert(build(xml, overlay) == GpxOverlayResult::Ok);
    assert(overlay.count == 3);
    assert(near(overlay.items[0].longitude, degrees(50), 1e-8));
    assert(near(overlay.items[0].bearing, 90));
    assert(near(overlay.items[1].latitude, degrees(25), 1e-8));
    assert(near(overlay.items[1].bearing, 0));
    assert(near(overlay.items[2].latitude, degrees(75), 1e-8));
    assert(overlay.has_endpoints && near(overlay.start.latitude, 0) && near(overlay.start.longitude, 0));
    assert(near(overlay.end.latitude, degrees(75), 1e-8));
    assert(near(overlay.total_distance, 150));
    assert(near(overlay.items[0].distance_from_start, 50));
    assert(near(overlay.items[1].distance_from_start, 100));
    auto progress = gpx_route_progress(overlay, degrees(25), degrees(75), false, true);
    assert(progress.has_route && progress.on_route && near(progress.remaining, 50));
    progress = gpx_route_progress(overlay, degrees(25), degrees(75), true, true);
    assert(progress.on_route && near(progress.remaining, 100));
    progress = gpx_route_progress(overlay, degrees(51), 0, false, true);
    assert(progress.has_route && !progress.on_route);
    assert(!gpx_route_progress(overlay, 0, 0, false, false).on_route);
    auto normal = gpx_route_endpoints(overlay, false);
    auto flipped = gpx_route_endpoints(overlay, true);
    assert(near(normal.start.latitude, overlay.start.latitude, 1e-12));
    assert(near(normal.end.latitude, overlay.end.latitude, 1e-12));
    assert(near(flipped.start.latitude, overlay.end.latitude, 1e-12));
    assert(near(flipped.end.longitude, overlay.start.longitude, 1e-12));
    assert(near(overlay.start.latitude, 0, 1e-12));
    assert(near(gpx_chevron_screen_angle(90, 30, false), 60));
    assert(near(gpx_chevron_screen_angle(90, 30, true), 240));
    assert(near(gpx_chevron_screen_angle(10, 350, false), 20));
    assert(near(gpx_chevron_screen_angle(10, 350, true), 200));

    // At a bend, the bearing uses the points 10 m on either side.
    std::snprintf(xml, sizeof(xml),
        "<gpx><trk><trkseg><trkpt lat='0' lon='0'/>"
        "<trkpt lat='0' lon='%.12f'/><trkpt lat='%.12f' lon='%.12f'/>"
        "</trkseg></trk></gpx>", degrees(50), degrees(30), degrees(50));
    assert(build(xml, overlay) == GpxOverlayResult::Ok);
    assert(overlay.count == 1 && near(overlay.items[0].bearing, 45, 0.1));

    // Short routes still have endpoints even when there are no arrows.
    assert(build("<gpx><rte><rtept lat='0' lon='0'/><rtept lat='0' lon='0.0001'/></rte></gpx>",
        overlay) == GpxOverlayResult::Ok);
    assert(!overlay.count && overlay.has_endpoints && near(overlay.end.longitude, 0.0001, 1e-9));
    progress = gpx_route_progress(overlay, 0, 0, false, true);
    assert(progress.on_route && near(progress.remaining, overlay.total_distance));
    progress = gpx_route_progress(overlay, 0, 0.0001, true, true);
    assert(progress.on_route && near(progress.remaining, overlay.total_distance));

    // Disconnected segments contribute length without counting the gap.
    std::snprintf(xml, sizeof(xml), "<gpx><trk><trkseg><trkpt lat='0' lon='0'/>"
        "<trkpt lat='0' lon='%.12f'/></trkseg><trkseg>"
        "<trkpt lat='0' lon='%.12f'/><trkpt lat='0' lon='%.12f'/></trkseg></trk></gpx>",
        degrees(30), degrees(1000), degrees(1030));
    assert(build(xml, overlay) == GpxOverlayResult::Ok);
    assert(near(overlay.total_distance, 60) && overlay.anchor_count == 4);
    progress = gpx_route_progress(overlay, 0, degrees(1000), false, true);
    assert(progress.on_route && near(progress.remaining, 30));
    progress = gpx_route_progress(overlay, 0, degrees(1000), true, true);
    assert(progress.on_route && near(progress.remaining, 30));

    // At a closed route's shared start/end, preserve progress across the finish.
    std::snprintf(xml, sizeof(xml), "<gpx><rte><rtept lat='0' lon='0'/>"
        "<rtept lat='0' lon='%.12f'/><rtept lat='0' lon='0'/></rte></gpx>", degrees(100));
    assert(build(xml, overlay) == GpxOverlayResult::Ok && near(overlay.total_distance, 200));
    progress = gpx_route_progress(overlay, 0, 0, false, true);
    assert(progress.on_route && near(progress.remaining, 200));
    progress = gpx_route_progress(overlay, 0, 0, true, true);
    assert(progress.on_route && near(progress.remaining, 200));
    progress = gpx_route_progress(overlay, 0, 0, false, true, 190);
    assert(progress.on_route && near(progress.remaining, 0));
    progress = gpx_route_progress(overlay, 0, 0, true, true, 10);
    assert(progress.on_route && near(progress.remaining, 0));

    // Namespaces, comments and extensions must not introduce points.
    std::snprintf(xml, sizeof(xml),
        "<?xml version='1.0'?><g:gpx xmlns:g='urn:gpx'><g:trk>"
        "<g:trkseg><g:trkpt lat='0' lon='0'/><!-- <trkpt lat='4' lon='4'/> -->"
        "<g:trkpt lat='0' lon='%0.12f'><extensions><trkpt lat='5' lon='5'/></extensions></g:trkpt>"
        "</g:trkseg><g:trkseg><g:trkpt lat='20' lon='20'/>"
        "<g:trkpt lat='20' lon='20.001'/></g:trkseg></g:trk></g:gpx>", degrees(60));
    assert(build(xml, overlay) == GpxOverlayResult::Ok);
    assert(overlay.count == 3);
    assert(near(overlay.items[0].bearing, 90));
    assert(overlay.items[1].latitude > 19);

    // Route fallback, including a crossing of the antimeridian.
    std::snprintf(xml, sizeof(xml), "<gpx><rte><rtept lat='0' lon='179.9998'/>"
        "<rtept lat='0' lon='-179.9992'/></rte></gpx>");
    assert(build(xml, overlay) == GpxOverlayResult::Ok);
    assert(overlay.count == 2);
    assert(near(overlay.items[0].bearing, 90) && near(overlay.items[1].bearing, 90));
    assert(overlay.items[1].longitude < -179);

    // Invalid coordinates break continuity instead of connecting distant points.
    assert(build("<gpx><trk><trkseg><trkpt lat='0' lon='0'/>"
        "<trkpt lat='NaN' lon='0'/><trkpt lat='20' lon='20'/>"
        "</trkseg></trk></gpx>", overlay) == GpxOverlayResult::NoTrack);
    assert(overlay.count == 0);
    assert(build("<gpx><wpt lat='1' lon='2'/></gpx>", overlay) == GpxOverlayResult::NoTrack);
    assert(build("<gpx><trk></gpx>", overlay) == GpxOverlayResult::Invalid);
    assert(build("<!DOCTYPE gpx><gpx/>", overlay) == GpxOverlayResult::Invalid);
    assert(build("<gpx><rte><rtept lat='0' lon='0'/><rtept lat='0' lon='90'/></rte></gpx>",
        overlay) == GpxOverlayResult::TooLong);
    assert(!overlay.items && !overlay.count);
    gpx_overlay_free(overlay);
}
