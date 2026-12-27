# Heading-up navigation

Recorded 15 December 2026. This is the working KoRoFo navigation approach and the findings from the emulator test.

## What we learned

- GPX Track derives a bearing from successive positions after a minimum movement distance. Its browser map uses the bearing to turn the direction of travel toward the top.
- KoRoFo applies the same principle directly to the decoded road coordinates. The [navigation filter](main/map_navigation.h) calculates bearings from local east/north displacements. The [renderer](main/map_renderer.cpp) rotates the road geometry around the GPS marker.
- The marker is a filled black triangle with a white border, horizontally centered and one-quarter of the map area height above the bottom. The earlier layout used one-third. Its tip points up while the map rotates beneath it. This leaves more space for roads ahead. The map remains 300 m wide.
- North is the initial orientation when no moving course is available. The GPS receiver's RMC course is used at 3 knots or faster. Otherwise, two consecutive displacement samples of at least 6 m, with bearings within 45°, confirm movement. After confirmation, the displayed position follows GPS fixes with a 2 m deadband. The filter holds the last heading while stationary.
- GPS course changes are blended by 75% along the shortest angular difference. The displacement fallback blends by 50%. Changes under 3° are ignored. A relocation over 250 m resets the track.
- The [refresh policy](main/map_refresh.h) redraws after approximately 5 m of displayed movement, an 8° heading change, or a newly saved tile. Full map refresh starts are at least four seconds apart. The serial console reports the heading and timing.

## Emulator verification

The test booted the standalone firmware with a local TF image containing seven H3D2 tiles built from previously cached OSM data. No production map request was needed.

1. The device rendered cached roads and showed the GPS marker in the lower third.
2. Repeated eastward 10 m arrow steps produced a logged heading of 90°.
3. Turning north produced a smoothed 45° heading in the final build. An earlier build also showed the next step at 22.5°.
4. Both emulator and device firmware profiles compiled. The host navigation, projection, H3 cell and request-limit tests passed, as did the emulator JavaScript tests.

To reproduce, boot **KoRoFo · standalone map firmware** in the [emulator](http://127.0.0.1:8010/), wait for **GPS ready**, then repeat an arrow direction. Allow the simulated GPS and e-paper refresh to catch up between steps. Change direction and watch the serial heading and device map.

## Limits and next checks

The filter derives course from positions. It does not currently use GPS speed, reported accuracy or RMC course. Large or sustained GPS errors can still look like movement, and the 250 m relocation rule can reset the heading after an outlier. The thresholds are initial choices for bicycle use.

The 26 December physical ride simulation measured 4.01 seconds between map starts at 10 km/h. The normal firmware was restored afterward. Check stationary drift, slow starts, sharp turns, real GPS reception and power use on an outdoor ride.
