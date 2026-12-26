# KoRoFo working baseline

Updated 26 December 2026. The [previous map baseline](BASELINE_2026-12-17.md) preserves the state before the Home menu and Komoot list. This is the minimum working experience to preserve as KoRoFo and the offline map service evolve. The emulator has demonstrated the full map flow. Physical checks cover selected behavior, including the synthetic ride timing described below.

The [heading-up navigation notes](HEADING_UP.md) record the movement filter, screen layout, emulator results and remaining hardware checks.

## What works today

- Standalone ESP-IDF firmware boots straight into the map on the LilyGO T5 E-Paper S3 Pro H752-01. There is no factory menu to enter. The factory-based prototypes remain available separately.
- The white view is 300 m wide. Roads and paths are drawn two pixels thick for visibility. A filled, elongated black triangle marks the GPS position one-third of the map height above the bottom. Its tip points up as the map turns to keep the direction of travel up. There are no building or garden outlines, points of interest, street names, or debug text on the map.
- The top bar shows battery percentage, an asterisk only while USB is connected, GPS signal bars and Wi-Fi signal bars. Debug information goes to the serial console. The map has no bottom-left label.
- The firmware mounts the TF card, reads its Wi-Fi and service settings, starts GPS and connects Wi-Fi. A missing card displays “You must supply a TF card for this device to work” and retries mounting. Missing settings show a configuration message.
- GPS movement changes the map view. The firmware reads saved tiles from the TF card and downloads ready tiles from the service. When the network is unavailable, previously saved tiles can still be drawn. An uncached area may remain blank until a tile is available.
- In the emulator, click the GPS position map or use the arrow keys after **GPS ready**. Each arrow step moves 10 m. **Start 10 km/h ride** follows a repeating path with a turn every 30 seconds. The device map updates after the e-paper refresh.

- Home opens a full-screen menu below the status bar with a centered bold KoRoFo title and a full-width divider. **Save** and **Reset** share a row, followed by a 60% divider and a full-width **Komoot** button. Home returns from the menu to the map.
- The bottom bar shows accumulated distance in kilometres to one decimal on every screen. Its fixed-width field accommodates up to 999.9; higher totals display as 999.9 but continue to be recorded accurately. GPS recording continues in the background, including while menus are open. The TF card holds a sampled active journal in `/ACTIVITIES/ACTIVE.BIN`; an unexpected reboot restores distance and starts a new track segment, while the Power Off action clears the active journal. Invalid fixes, large jumps and long gaps break segments. Stationary noise is filtered.
- **Save** is always visible in its normal style, with a large black X across it while inactive at or below 1 km. It becomes active above 1 km, with no threshold message. It writes a uniquely named `MTB-YYYYMMDD-HHMMSS-NNN.gpx` in `/ACTIVITIES`, then clears the active recording and attempts to upload the saved GPX to Komoot with the configured activity name, defaulting to **MTB Ride**. The saved GPX remains on the card even if upload fails. Activity results go to the serial console, with no save, upload or reset messages on the menu. **Reset** clears only the active recording without saving or uploading. Neither action removes saved files or deletes anything from Komoot.
- Upload uses the configured Komoot account. `KOMOOT_ACTIVITY_NAME` defaults to `MTB Ride`. `KOMOOT_SPORT` defaults to `mtb` and `KOMOOT_VISIBILITY` defaults to `public` in `SETTINGS.INI`. Supported visibility values are `public`, `private` and `friends`. If the upload response does not match the requested visibility, the firmware attempts to update it and warns if that fails. Komoot may briefly use the account default. An unconfirmed upload should be checked in Komoot before retrying. There is no automatic upload retry or FIT export yet.
- The double-height bottom status bar remains visible on map and menu screens. It has cells for the ridden distance, 24-hour local time with a leading zero, and remaining GPX distance without vertical separators. The route cell shows `--.-` when no route is loaded or the remaining distance is unavailable. Distances are in kilometres without a unit label. Text is double-height and bold, with a narrower font or smaller fallback for long values. Recording starts automatically with valid GPS fixes and the distance is rounded to one decimal kilometre. There is no separate recording indicator. In the emulator, select the rebuilt KoRoFo image and boot again to load firmware changes. Move the simulated GPS at least about 50 m to see the distance change from 0.0.
- Komoot opens a paginated list of the five most recent planned routes, sorted by date descending. The centered bold Komoot Routes title sits above a full-width divider. Each item shows a smaller bold name and regular-weight distance and elevation in metres. Centered separators divide the items. The touch controls show `X`, `<<` and `>>` for Back, Previous and Next. Home returns to the menu from the list. Long names wrap onto a second line when possible.
- Komoot requests run in a background task over HTTPS. The firmware reads `KOMOOT_LOGIN` and `KOMOOT_PASSWORD` from the TF card. The native C++ client follows the same login and listing requests as the existing Python kompy prototype. A failed request shows a message and a Retry button. Each route has a right-arrow button that downloads its GPX. A successful download returns to the Home menu and displays the loaded route. The selected route is displayed with directional chevrons and endpoint markers.

- The loaded route is held in external RAM as its Komoot ID, name, distance, elevation gain and GPX bytes. The main menu shows the route name and closely spaced details between 60% width separators, with **Flip** and **Remove** sharing a row. Flip toggles the route’s in-memory boolean and is shown black with white text when active. A newly loaded route starts unflipped. Flip reverses chevrons and swaps the endpoint markers and remaining-distance calculation. Remove frees the device's copy and restores the original menu. It never deletes or changes anything in Komoot.
- The loaded route also has a **QR** button beside its details. It opens a modal with a large QR code for `https://www.komoot.com/tour/<id>` and an **X** button to return to the menu. The code is generated locally using [Project Nayuki's QR Code generator](https://github.com/nayuki/QR-Code-generator) version 1.8.0, with a white border for scanning. Route access depends on its visibility in Komoot.
- A new selection replaces the old route only after a successful download. The GPX download is limited to 2 MB. Errors leave the previous route intact and offer Retry or Back. The active route is not yet saved to the TF card and is lost on reboot.

### Current menu and activity behavior

- Komoot’s list uses **X** to return. Save and Reset leave the menu free of activity status messages. A successful save clears the counter and disables Save; Reset clears the counter. Upload outcomes go to the serial console.
- Set `KOMOOT_ACTIVITY_NAME` in `SETTINGS.INI` to customize the GPX and upload name. The default is `MTB Ride`. The sport and visibility remain independently configurable.
- Activity GPX exports omit all elevation elements, even for older journals containing GPS altitude. Komoot documents that it fills missing elevation values during import. KoRoFo does not query Overpass for elevation.

### Frontlight

- The button labeled IO48/FUNC cycles the frontlight through 0%, 33%, 66% and 100%, then back to 0%. Each debounced press advances once, including while a menu is open. The level starts at 0% on boot.
- On H752-01 the button is active-low on PCA9535 port 1 bit 2. GPIO48 is the panel clock. GPIO11 drives the frontlight through 500 Hz PWM. The emulator's FUNC button uses the same expander input.
- The [LilyGO factory settings code](https://github.com/Xinyuan-LilyGO/T5S3-4.7-e-paper-PRO/blob/H752-01/examples/factory/main/ui_port.cpp) also uses four levels, with different intermediate duty values. KoRoFo uses the requested percentages. Check actual brightness and power consumption on the physical board when available.

### Manual screen cleaning

- A short BOOT press while KoRoFo is running performs a full e-paper clean and redraws the current map or menu. It preserves the loaded route, recording and navigation state. Holding the button does not repeat the clean.
- BOOT is GPIO0. Holding it during reset can still enter the ESP32-S3 download mode. The clean can flash the display and take longer than a normal update. Verify physical ghosting and refresh time on the board when available.

### Power-off screen

- On battery, **Power Off** returns to the last map, drains and clears the active ride journal, stops the map worker, and unloads the current Komoot route. It preserves the final status and distance on the powered-off screen, then adds a large, centered **powered / off** label with a narrow white outline. Only the label area is updated; the surrounding map and status remain visible after the charger cuts power. USB must be disconnected for power-off. Previously saved GPX files and Komoot routes are unaffected.
- The 25 December emulator check used a synthetic cached tile and confirmed four roads on the restored map, the two-line label, and unchanged map pixels outside the label area. A second check started with a synthetic 1.1 km active ride and saved GPX: the powered-off screen retained 1.1 km, the journal was empty, the saved GPX remained byte-for-byte unchanged, and the next boot showed 0.0 km. Device and emulator builds and host tests passed; the previous check also passed the emulator JavaScript tests. The new shutdown behavior has not been tested on the physical board, and the full map and Komoot regression checklist was not repeated for this change.

## How we got here

1. The early LilyGO factory-based apps proved that the emulator could run ESP32-S3 firmware, drive the panel, read the TF card and receive simulated GPS. The Offline Maps screen proved the HTTPS, tile download and drawing path.
2. The Laravel service was designed around small H3 resolution 7 cells. Resolution sets the geographic size of a stored cell. Screen zoom and road detail are separate choices. A center cell and its immediate neighbors are useful for warming the cache ahead of a cyclist.
3. Dense map output initially looked like an engineering drawing. The service now selects road and path highway classes, excludes areas and tagged sidewalks and crossings, simplifies geometry, and sends line segments. This keeps buildings, gardens and other unrelated shapes out of the map.
4. The standalone KoRoFo firmware replaced the factory UI for this experience. It owns startup, status, GPS, Wi-Fi, TF storage and rendering. The first live test exposed missing FAT long-filename support and a decompression stack overflow. Long filenames are enabled and the large decompressor is allocated in external RAM.
5. The status bar was refined after the first successful render. The charging bolt is thicker and farther right, and the GPS bars have extra spacing. The bottom-left attribution was removed from the map at the user's request. Map data credit remains in the README. Public distribution needs a review of [OSM attribution guidance](https://osmfoundation.org/wiki/Licence/Attribution_Guidelines) and an accessible attribution mechanism.

## Map and service contract

- The device computes the H3 resolution 7 index from latitude and longitude using the vendored H3 C library. It requests `GET /map?lat=...&lng=...` on entering a different cell. The service returns metadata for the requested cell and its immediate neighbors.
- Laravel stores cell and batch metadata in PostgreSQL and tile objects on its configured filesystem. A request can queue missing or expired cells in its own neighbor ring. Separate requests are not merged. The worker groups that request's eligible cells into an Overpass query and clips geometry into individual files. It does not recursively expand the ring.
- The service defaults to two years of freshness. The public object key is deterministic, `tiles/<H3-index>.h3d.zlib`, and is overwritten when that cell is regenerated. Keep the Overpass key on the server. The worker streams the XML response through `XMLReader` and removes the temporary response file after parsing to reduce memory use.
- Keep the service's Overpass requests serialized and respect provider backoff. The device limits map API calls to ten per minute. Ready responses use HTTP 200, pending responses 202, and deferred failures may use 503. KoRoFo retries 202 after five seconds, uses a valid 503 retry hint when supplied, and otherwise backs off for 60 seconds.
- Tiles use `H3D2+zlib`. The header contains the resolution, H3 index, cell center coordinates and segment count. Segments carry a class and signed, delta-encoded metre coordinates. The device decodes them using the same local projection as the builder. Keep the encoder and decoder in sync.
- Ready tile URLs point to deterministic object names. The device verifies size and SHA-256, then saves files under `/MAPS/TILES/<first-six-H3-digits>/<remaining-digits>.h3d.zlib`. It also downloads ready neighbors from the response. A temporary file protects the local cache during download.
- The renderer uses the requested cell and its immediate neighbors when available. At 3 knots or faster, navigation uses the GPS receiver's recent RMC course and smooths changes across the shortest angle. Without a usable course, two consecutive displacement bearings from 6 m samples within 45 degrees establish a heading. Once confirmed, the displayed position follows GPS fixes with a 2 m deadband. Heading changes below 3 degrees are ignored. The last heading is held while stationary. A GPS reacquisition or relocation over 250 m starts a new track.
- The TF mount reserves a 4 KB internal DMA buffer for FatFs sector transfers. This avoids allocating a bounce buffer during TLS activity. Tile downloads open their temporary file before starting TLS and check the file close result. A local save failure retries after 10 seconds, subject to the map request limit. Failure logs include the free DMA memory and largest available block.
- mbedTLS allocates its dynamic memory in PSRAM. Hardware AES is disabled to avoid competing for internal DMA descriptors during TLS reads; software AES remains enabled. Certificate and hostname verification remain enabled. HTTPS failures report available memory, including the largest DMA block on tile read failures. PSRAM can contain TLS secrets, so review flash encryption and physical access risks before deploying beyond the personal prototype.
- The map redraws after approximately 5 m of displayed movement, an 8-degree heading change, or a newly saved tile, with at least four seconds between the starts of full map refreshes. The serial console reports the displayed heading, start gap, draw time, GPS lag and movement since the last frame. Status changes can update the top bar separately, while clock and distance changes update the bottom bar, at least five seconds apart. These are firmware thresholds, which can be extended by GPS timing and display work.
- Selecting a Komoot route prepares bold black chevrons at 50 m intervals along its GPX track on the Komoot worker. They have a white border for visibility. Direction is calculated from samples up to 10 m before and after each chevron to reduce abrupt changes at individual GPX points. The source coordinates remain unchanged. Flip rotates each chevron 180 degrees without changing the GPX or its point order. Removing the route removes the overlay. Separate GPX track segments are not connected.
- A small O marks the route start and an X marks the route end. Flip swaps their positions along with the chevron directions. When both endpoints coincide on screen, the X appears inside the O.
- With a route loaded, the bottom-right bar shows remaining GPX distance in kilometres. The nearest 50 m sample or segment endpoint must be within 50 m. Otherwise, or without a GPS fix or a loaded route, the value is `--.-`. Flip measures toward the original start. Equal-distance samples on loops use the previous match to resolve ties.

The separate gpxtrack JavaScript project interpolates between original points at roughly 50 m spacing in `js/data/track-data-store.js` and derives arrow bearings from adjacent points in `js/map/track-renderer.js`. KoRoFo places arrows at cumulative 50 m distances and uses a short distance window for their bearings. Neither process smooths the original track geometry.

## Build and reproduce

Run from the repository root. Install ESP-IDF and EPDiy with `./setup.sh` first.

```sh
./build.sh emulator
./build.sh device
./build.sh device-ride-test
./test.sh
```

The optional `device-ride-test` profile runs a 60-second synthetic ride on the physical display. It uses a synthetic map, disables GPS, network and activity services, and stops moving after the ride. Flash the normal `device` profile afterward to resume regular use.

The merged images are written to `build/emulator/korofo-emulator.bin` and `build/device/korofo-device.bin`. The emulator profile uses an 8 MHz display clock and the device profile uses 17 MHz. The configuration enables a 64-byte data-cache line, 240 MHz CPU, PSRAM and FAT long filenames. Emulator timing and panel appearance are approximate.

The companion T5 emulator can load the emulator image with a TF card containing `SETTINGS.INI`. Enable simulated GPS and configure its network relay to test online requests. Keep credentials and relay tokens out of source control and logs. See the [README](README.md) for configuration.

## Regression checklist

Use this checklist when changing the firmware, tile format, service or emulator. Keep a working build available while experimenting.

1. Build both profiles. Run `./test.sh` for projection, navigation, H3 coordinates, request limits and menu layout. The companion emulator has its own JavaScript tests.
2. Boot with a card and network relay. Confirm the map appears without opening a factory menu. Check the status bar and ensure no diagnostic text or bottom-left label appears over the map.
3. Wait for GPS and the requested cell to load. Confirm the serial console reports the cell, saved tile and rendered road segments. Verify neighboring tiles are saved when ready.
4. Move the simulated GPS in a straight line using repeated arrow steps, then turn. Confirm the serial heading changes, the road view rotates, and the marker stays in the lower third. Hold still and check that the heading stays fixed. Cross a cell boundary and confirm the new cell is requested and saved tiles are reused when returning.
5. Test a cold cell and check pending retries and the request limit. Check that the existing map stays usable while a new tile downloads. With a saved tile, disconnect the network and confirm it can still be drawn.
6. Boot without a card and confirm the exact missing-card message. With USB power toggled, verify the charging indicator and status bar. Check the console for crashes, stack overflows and display errors.
7. Press Home from the map. Verify Save has a black X and is inactive at or below 1 km, Reset clears the active distance, and open Komoot. With a configured card and network relay, verify five routes, their distances and gains, Next and Previous, and return to the menu and map. Check the missing-credentials or network-error message and Retry.
8. The 17 December emulator test loaded live Komoot pages 1 and 2, returned to page 1, and returned to the menu and map. A separate offline run showed the connection error and Retry. Both firmware profiles compiled, and the host and emulator JavaScript tests passed. Real touch, Home behavior, HTTPS memory use and display timing still need hardware verification.

9. Select a route using its right arrow. Confirm the GPX downloads, the menu shows its name, distance and elevation, and Remove restores the original menu. Toggle Flip twice and verify its black and white appearance changes each time. Check that selecting a new route resets the flag. Selecting another route replaces the active route only after a successful download.
10. The 17 December emulator smoke test downloaded a live Komoot GPX, displayed its details and removed it from the menu. Host tests cover route ownership and replacement. Both firmware profiles compiled. The DMA buffer change passed an emulator smoke test with an isolated cached H3D2 tile. The physical board still needs verification under TLS load. Oversized GPX handling remains untested.

The current host tests and emulator cover digital behavior. Check display quality, real GPS reception, power use, charging and refresh speed on the physical board when it is available. Overview zoom remains future work.

The revised menu and both Flip states were verified in the emulator on 17 December. Both build profiles and all host tests passed.

11. The 17 December TLS smoke test used an empty emulator card at a public Brussels location. The firmware validated HTTPS certificates, downloaded and saved the requested tile and neighbors, and rendered 5,699 road segments. Stopping and booting the emulator again downloaded the tiles again because it reloads the original card image. Physical TF cards retain writes. The reported allocation failure still needs verification on the physical board with the new firmware.
12. The 17 December emulator test loaded “The Classic” from Komoot near its starting point. The map displayed direction chevrons, and enabling Flip reversed them. Turning Flip off restored the original direction. Host tests cover 50 m spacing, turns, separate segments, route points, invalid coordinates and angle rotation. Both firmware profiles compiled. Physical display behavior remains untested.
13. Check the bold chevrons and O/X endpoints with a loaded route. Flip should reverse the chevrons and swap O/X. For a closed route, inspect the combined endpoint marker. Host tests cover the direction window and endpoints on short routes.
14. Record more than 1 km with simulated GPS. Save should export a GPX, clear the distance and attempt a Komoot upload. Check the upload result and verify the activity in Komoot. Reset should clear the active journal without touching saved GPX files. Host tests cover sampling, recovery, GPX segments and reset. Verify TF durability and GPS behavior on the physical board.

The 17 December isolated emulator smoke test used a synthetic public-location GPS track. Save changed the distance from 1.1 km to 0.0 km and displayed the successful upload message. A read-only Komoot lookup confirmed [MTB ride](https://www.komoot.com/tour/3427867423) was recorded as `mtb`, private, and 1.14 km. The test activity remains in the account for manual cleanup. Both firmware profiles compiled and the host tests passed. The emulator does not establish physical TF-card durability or GPS accuracy.

After disabling hardware AES, a separate 17 December emulator test at a public Brussels location downloaded the requested tile and all six neighbors and rendered 9,536 road segments. No AES allocation errors appeared in that run. Both profiles built and host tests passed. This does not establish physical-board behavior.

An isolated emulator run with a synthetic 1 km route verified the right-hand distance, Flip, the off-route minus sign and removal of the route text. A live Komoot list request timed out during this run. Host tests cover the 50 m threshold, reversed distance, disconnected segments and closed routes.

On 24 December, the device build started on a physical T5 with an L76K receiver, mounted the TF card, received checksum-valid GPS NMEA sentences at 9600 baud, and obtained an outdoor GPS fix and map according to the user. The hotspot connected, network time synchronized, the user confirmed the displayed time was correct, and the Komoot route list loaded. A prior hotspot connection dropped once. The user reported that the Power Off menu showed a shutdown message and PWR restarted the device. GPS clock correction independently of network time, recording, and display performance need further physical verification. Both builds and host tests passed after adding automatic 38400/9600 baud detection, clock synchronization, and shutdown. The original 16 MB flash image was backed up and verified against the device before flashing.

On 25 December, an emulator check confirmed the double-height status bar with and without synthetic GPX progress, time in the bottom bar, the top USB asterisk appearing and disappearing, five-route page controls above the enlarged bar, and the power-off screen retaining final statistics. Device and emulator builds, host tests, and emulator JavaScript tests passed. The updated status bars have not been tested on the physical board; live Komoot requests and the full navigation regression checklist were not repeated for this layout change.

Later on 25 December, cached map roads and paths were made two pixels thick. An offline emulator check of a synthetic tile showed the thicker horizontal, vertical and diagonal roads; a comparison with the previous rendering found more dark map pixels and no lighter ones. Both firmware profiles, host tests and emulator JavaScript tests passed. Physical legibility, dense maps, movement and the full network and route regression checklist remain to be checked on the board.

The 25 December device build was subsequently flashed to the connected T5, with the bootloader, partition table and application verified by the flashing tool. A full backup of the preceding flash was saved alongside the original factory backup. On restart, KoRoFo mounted the TF card and received GPS sentences at 9600 baud; the initial map had no GPS fix and Wi-Fi reported that its configured access point was not found. The updated screen, outdoor GPS/map legibility, connectivity and shutdown still require user verification.

The user subsequently reported that the outdoor test worked well. A further status-bar update removed kilometre labels from the ridden and route distances, moved top-bar text down two pixels and inset the battery gauge by three pixels. Both firmware profiles and host tests passed; the emulator displayed sample route progress with the new layout. The application was flashed and verified on the T5; the TF card mounted and GPS sentences arrived at 9600 baud. The hotspot was not found during startup, and the final visual layout and route display still need physical confirmation.

A later 25 December update reserved a fixed distance field for values through 999.9, with the displayed value capped at 999.9 while recording continues normally. Both builds and host tests passed, including divider placement and the display cap. An emulator fixture showed 999.9 alongside synthetic route progress. The application was flashed and verified; startup mounted the TF card and received GPS sentences, but the hotspot was not found. Physical display and network behavior after this update still need confirmation.

A subsequent update reserves cells for the `HH:MM` clock and route progress even when no route is loaded. Emulator fixtures showed 03:05 with route progress and 23:59 without it, keeping the cell positions; both profiles and host tests passed. The application was flashed and verified on the T5. Startup mounted the TF card and received GPS sentences, while the configured hotspot was not found. The physical display and connectivity remain to be checked after this update.

A later update removed the spaces around the route progress slash, showing values such as `12.3/25.4`. Both profiles and host tests passed, and an emulator fixture showed the compact route data with a 999.9 ride distance. The application was flashed and verified; startup mounted the TF card and received GPS sentences, while the hotspot was not found. Physical legibility and live route progress after the update remain to be checked.

A subsequent update changed the route cell to show remaining distance only. The existing GPX tests passed for normal and flipped directions, as did the rest of the host tests and both builds. An emulator fixture showed a single remaining value beside the maximum displayed ridden distance. The firmware was flashed and verified; the TF card mounted and GPS sentences arrived, while the hotspot was not found. Real-world route progress and Flip on the updated display still need checking.

The indoor-test profile now loads a synthetic route near the Mac emulator's default GPS position. An emulator run verified 0.7 km remaining forward and 0.3 km after Flip. The latest status bar removes the vertical separators, adds three pixels of side inset and shows `--.-` when remaining distance is unavailable. Device, emulator and indoor-test builds and host tests passed. The device application was flashed and verified without a new backup. Startup mounted the card and received GPS sentences, while the hotspot was not found. Physical layout and live route progress still need checking.

The clock update now writes valid GPS or network time to the PCF8563 RTC in UTC. The firmware reads the RTC at startup and limits writes to once per six hours unless the time changes. Host tests cover the UTC register encoding. Both builds passed and the device application was flashed and verified. Startup mounted the card and received GPS sentences, but the hotspot was unavailable. RTC write and retention across battery power-off still need a physical test after a valid GPS or network sync.

On 26 December, the user confirmed that the QR code opened the Komoot route. A 10 km/h synthetic ride on the physical board produced 15 map starts 4.01 seconds apart, with the displayed position moving 7.9–11.1 m per frame. The simulated turn reached 88.6° on the display. The ESP32 emulator produced 11 starts 4.00–4.01 seconds apart. Both use synthetic GPS and cannot establish real receiver accuracy or timing. Host tests and both builds passed. The normal device application was flashed and verified afterward, and startup received NMEA at 9600 baud.

## Where to look

- [Startup](main/main.cpp) and [refresh policy](main/map_refresh.h)
- [Board initialization, GPS, Wi-Fi and TF card](main/hardware.cpp)
- [Tile requests, cache and retry handling](main/map_service.cpp)
- [Map drawing and status bar](main/map_renderer.cpp)
- [Home menu layout and touch hit areas](main/menu_layout.h)
- [Touch and Home input](main/touch_input.cpp), [Komoot requests](main/komoot_service.cpp) and [loaded route state](main/loaded_route.cpp)
- [Movement filtering and rotation](main/map_navigation.h)
- [Laravel cell service](https://github.com/brownrl/offlinemaps/blob/main/app/Services/H3/MapCellService.php) and [tile builder](https://github.com/brownrl/offlinemaps/blob/main/app/Services/H3/MapTileBuilder.php)
- [H3D2 encoder](https://github.com/brownrl/offlinemaps/blob/main/app/Services/H3/H3TileEncoder.php) and [batch job](https://github.com/brownrl/offlinemaps/blob/main/app/Jobs/ProcessH3Batch.php)
