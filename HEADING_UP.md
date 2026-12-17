# Heading-up navigation

Recorded 15 December 2026. This is the working KoRoFo navigation approach and the findings from the emulator test.

## What we learned

- GPX Track derives a bearing from successive positions after a minimum movement distance. Its browser map uses the bearing to turn the direction of travel toward the top.
- KoRoFo applies the same principle directly to the decoded road coordinates. The [navigation filter](main/map_navigation.h) calculates bearings from local east/north displacements. The [renderer](main/map_renderer.cpp) rotates the road geometry around the GPS marker.
- The marker is a filled, elongated black triangle, horizontally centered and one-third of the map area height above the bottom, below the status bar. Its tip points up while the map rotates beneath it. This leaves more space for roads ahead. The map remains 300 m wide.
- North is the initial orientation. Two consecutive displacement samples of at least 6 m, with bearings within 45°, confirm movement. The filter advances the displayed position only after confirmation and holds the last heading while stationary.
- Subsequent heading changes are blended halfway along the shortest angular difference. Changes under 3° are ignored. A relocation over 250 m resets the track to north-up until movement establishes a new heading.
- The [refresh policy](main/main.cpp) redraws after approximately 20 m of accepted movement, an 8° heading change, or a newly saved tile. Full map refreshes are at least eight seconds apart. The serial console reports the heading actually drawn.

## Emulator verification

The test booted the standalone firmware with a local TF image containing seven H3D2 tiles built from previously cached OSM data. No production map request was needed.

1. The device rendered cached roads and showed the GPS marker in the lower third.
2. Repeated eastward 10 m arrow steps produced a logged heading of 90°.
3. Turning north produced a smoothed 45° heading in the final build. An earlier build also showed the next step at 22.5°.
4. Both emulator and device firmware profiles compiled. The host navigation, projection, H3 cell and request-limit tests passed, as did the emulator JavaScript tests.

To reproduce, boot **KoRoFo · standalone map firmware** in the [emulator](http://127.0.0.1:8010/), wait for **GPS ready**, then repeat an arrow direction. Allow the simulated GPS and e-paper refresh to catch up between steps. Change direction and watch the serial heading and device map.

## Limits and next checks

The filter derives course from positions. It does not currently use GPS speed, reported accuracy or RMC course. Large or sustained GPS errors can still look like movement, and the 250 m relocation rule can reset the heading after an outlier. The thresholds are initial choices for bicycle use.

The physical T5 has not been tested. Check stationary drift, slow starts, sharp turns, real GPS reception, refresh time and power use on hardware before treating these thresholds as final.
