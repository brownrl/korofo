# KoRoFo

Battery percentage is read at startup and once per minute. USB connection status is checked every two seconds and again when Power Off is selected.

Remaining route distance and on-route status are checked at most once every 10 seconds when new GPS fixes arrive. Loading, flipping or removing a route and changes in GPS fix availability update the result immediately. The next screen refresh displays it. Ride recording and map movement continue independently.

KoRoFo is standalone ESP-IDF firmware for the LilyGO T5 E-Paper S3 Pro H752-01. It boots directly into a 300 m wide, heading-up map. The Home menu provides Save, Reset and a Komoot list of five planned routes per page. An active GPX route is held in memory.

The top bar shows battery and GPS status, with an asterisk while USB is connected. A filled circle beside WiFi means the hotspot has assigned an IP address. An outlined circle means it is disconnected. The indicator does not measure signal strength. The double-height bottom bar shows the ridden distance, local time and remaining route distance without vertical separators. The route field shows `--.-` when no route is loaded or the remaining distance is unavailable. Distances are in kilometres, without a unit label. The bar uses large bold text, narrowing or reducing it for unusually long values so fields remain readable.

The three bottom-bar cells reserve room for the distance, a 24-hour time such as `03:05`, and remaining route distance such as `12.3`. The ridden-distance field reserves space through 999.9 kilometres. Values above that are displayed as 999.9; the actual recorded distance is not capped. Unusually long route values may require a smaller font.

Read the [working baseline](BASELINE.md), [previous baseline](BASELINE_2026-12-17.md) and [heading-up notes](HEADING_UP.md) for behavior and verification history.

## Build

Install Git and Python 3.9 through 3.13, then run from the repository root.

```sh
./setup.sh
./build.sh emulator
./build.sh device
./test.sh
```

Setup downloads ESP-IDF 5.5.6 and a pinned EPDiy revision, applies the H752-01 board patch, and installs the required tools. Build outputs are in `build/emulator/` and `build/device/`. Set `T5_IDF_PYTHON` to select a Python interpreter. An existing compatible toolchain can be selected with an absolute `KOROFO_TOOLCHAIN_DIR` path.

The emulator build uses an 8 MHz display clock. The device build uses 17 MHz. A physical-board test confirmed TF-card mounting, an L76K GPS fix, map rendering, network time synchronization and a Komoot route list. See the [baseline](BASELINE.md) for later checks and remaining hardware verification.

For a physical timing check, `./build.sh device-ride-test` builds a 60-second synthetic ride at 10 km/h. This profile needs a configured TF card at startup and disables GPS, network and activity services. Build and flash the normal `device` profile afterward to restore regular operation.

## TF card

Copy `examples/SETTINGS.INI.example` to `SETTINGS.INI` at the root of a FAT-formatted TF card and fill in the values.

```ini
WIFI_NETWORK="your-network"
WIFI_PASSWORD="your-password"
OFFLINEMAPS_URL="https://your-offline-maps-service.example"
KOMOOT_LOGIN="your-komoot-email"
KOMOOT_PASSWORD="your-komoot-password"
KOMOOT_SPORT="mtb"
KOMOOT_ACTIVITY_NAME="MTB Ride"
KOMOOT_VISIBILITY="public"
```

`KOMOOT_ACTIVITY_NAME` sets the GPX and uploaded activity name and defaults to `MTB Ride`. The name is independent of the sport.

Komoot credentials are optional for map use. `KOMOOT_SPORT` defaults to `mtb`; use `racebike` for road cycling or `mtb_easy` for gravel. See the [Komoot sport codes](https://static.komoot.de/doc/external-api/v007/sports.html). `KOMOOT_VISIBILITY` accepts `public`, `private` or `friends` and defaults to `public`. An invalid visibility falls back to `private`. Komoot can initially apply the account's default visibility before the firmware updates it to the requested value. The optional `TZ` setting defaults to Central European time. Credentials are stored in plain text on the card. Keep the card and any card images private.

The IO48/FUNC button cycles the frontlight through 0%, 33%, 66% and 100%. It starts off after each boot. Use **FUNC** in the emulator to try it.

Press **BOOT** while KoRoFo is running to clean and redraw the current e-paper screen. The display may flash. The route and activity stay in memory. Holding BOOT during reset can enter firmware download mode.

Select **Power Off** in the main menu while running on battery. KoRoFo returns to the map, finishes pending activity and map-card writes, and clears the active ride journal and loaded route. It then draws **powered** and **off** in the center, keeping the map and final status bars visible, before asking the charger to cut battery power. Disconnect USB first; USB supplies power independently. The e-paper image remains visible after power-off. Hold **PWR** briefly to start a fresh ride. Previously saved GPX files and routes in Komoot are unaffected; power-off does not save or upload the active ride.

GPS auto-detection listens at 38400 and 9600 baud for the supported MIA-M10Q and L76K receivers. The device synchronizes its clock from a valid GPS fix or, when connected, network time. It writes that time to the hardware RTC in UTC and reads the RTC at startup. The RTC keeps time while it has power. If its supply is lost, GPS or network time is needed to set it again. The default display timezone is Central European time; configure `TZ` on the TF card to change it. LoRa does not supply time on its own.

## Map and Komoot

The device requests H3 resolution 7 cells from the [offline map service](https://github.com/brownrl/offlinemaps). It verifies and caches H3D2 compressed tiles on the TF card. The map can use cached tiles without an internet connection. New cells and ready neighbors are downloaded when the service is available.

The device also attempts a map-service request after 60 seconds without a map request, using the latest GPS position. This can help keep the phone hotspot and cloud application active. It starts after the first valid GPS fix and uses the last position if the fix is lost. If Wi-Fi is disconnected, the request can wake the reconnect task and wait up to eight seconds for an IP address. Normal map requests count toward the minute interval. Requests share the existing rate limit, and network delays can extend the interval. Each request can wake the service and check or queue nearby cells, so this may use additional battery and cloud resources.

While moving, the map can refresh every four seconds. The position follows GPS fixes with a 2 m deadband after movement is confirmed. At 3 knots or faster, the map uses the receiver's course over ground for heading. When that course is unavailable, it estimates heading from successive positions. A redraw is requested after 5 m of displayed movement, an 8° heading change or a new tile. The serial console reports the time between redraw starts, draw time and position movement.

Press Home to open the menu. Tap Komoot to load planned routes sorted by date. The `X`, `<<` and `>>` touch controls go back, to the previous page and to the next page. Home returns one screen. Tap a route’s right arrow to download its GPX and return to the menu. The menu shows the loaded route’s name, distance and elevation gain. Remove frees the device’s copy without changing Komoot. Flip toggles an in-memory flag and turns black when enabled. The loaded GPX is held in RAM, limited to 2 MB, and is lost on reboot. The map shows directional chevrons every 50 m and start/end markers. The bottom-right field shows remaining distance, or `--.-` when no route is loaded, a fix is unavailable or the nearest route sample is more than 50 m away. Flip reverses the displayed direction and remaining-distance calculation. The native C++ client follows the login, listing and GPX export requests used by kompy. Komoot may change these endpoints.

Tap **QR** beside the loaded route details to display a code linking to its Komoot tour. Tap **X** to close the modal. The phone can open the link in Komoot when its link settings allow it. Access depends on the route's visibility.

GPS activity recording starts automatically with a valid fix. The bottom status bar always shows total distance to one decimal kilometre on the map and menu screens. It first changes from 0.0 at roughly 50 m, with updates at most every five seconds. Save has a black X across it and is inactive at or below 1 km. Above 1 km the X disappears and Save becomes active. It exports a GPX to `/ACTIVITIES`, clears the active recording and attempts the Komoot upload. Power Off has an X and is inactive while saving, resetting, uploading or checking the tour. It becomes available when the operation finishes, including after a failed upload. Reset clears the active recording without saving or uploading. The menu shows whether the Komoot tour was verified or needs checking. The firmware checks up to four times for a map image and a distance within 10% or 100 m, whichever is larger. Detailed results are logged to the serial console. A failed or unconfirmed upload leaves the saved GPX on the card. Check Komoot before manually importing it to avoid a duplicate.

Beside each saved GPX, KoRoFo writes a file with the same base name and the extension `.uploaded` after the tour is verified, or `.error` when the upload or verification fails. Open the error file on the Mac for the reason and available diagnostics. A verified upload with a privacy-setting error can have both files. An unconfirmed upload may already exist in Komoot, so check before importing again. If the device loses power or cannot write to the card, neither status file is guaranteed to exist.

Activity GPX exports omit elevation entirely, including when exporting an older recording that contains GPS altitude. Komoot says it supplies elevation from its own data when an imported file has no elevation values. See [Komoot’s import guidance](https://support.komoot.com/hc/en-us/articles/10207928895386-Edit-completed-activities).

To test in the companion T5 emulator, load the emulator binary and a FAT card image containing `SETTINGS.INI`, then enable simulated GPS and configure the emulator's network relay. The emulator and card-image tooling are maintained separately.

The companion emulator can run a repeating 10 km/h ride with **Start 10 km/h ride** after GPS is ready. It turns every 30 seconds.

For offline indoor route testing, run `./build.sh indoor-test`. In the Mac emulator select `build/indoor-test/korofo-indoor-test.bin` and `build/indoor-test/indoor-test-card.img` as custom images, then enable simulated GPS. The build loads a synthetic route near the default simulated position. Use Home and Flip to reverse it, and move the GPS marker to test progress. This build is for the emulator only.

## Map data

Map data © [OpenStreetMap contributors](https://www.openstreetmap.org/copyright), available under the Open Database License. Vendored H3 license and notices are in `vendor/h3/`. The QR generator in `vendor/qrcodegen/` is Project Nayuki's version 1.8.0 under the MIT license, included in its source files.

## Fonts

The menu uses Fira Sans Bold under the SIL Open Font License in `assets/fonts/OFL.txt`. The generated EPDiy headers are checked in. To regenerate them, install `freetype-py` in your Python environment and run `python3 tools/generate-fonts.py` after setup.
