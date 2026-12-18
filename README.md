# KoRoFo

KoRoFo is standalone ESP-IDF firmware for the LilyGO T5 E-Paper S3 Pro H752-01. It boots directly into a 300 m wide, heading-up map. The Home menu provides Save, Reset and a Komoot list of five planned routes per page. An active GPX route is held in memory.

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

The emulator build uses an 8 MHz display clock. The device build uses 17 MHz. The physical board has not yet been tested.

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

## Map and Komoot

The device requests H3 resolution 7 cells from the [offline map service](https://github.com/brownrl/offlinemaps). It verifies and caches H3D2 compressed tiles on the TF card. The map can use cached tiles without an internet connection. New cells and ready neighbors are downloaded when the service is available.

Press Home to open the menu. Tap Komoot to load planned routes sorted by date. The `X`, `<<` and `>>` touch controls go back, to the previous page and to the next page. Home returns one screen. Tap a route’s right arrow to download its GPX and return to the menu. The menu shows the loaded route’s name, distance and elevation gain. Remove frees the device’s copy without changing Komoot. Flip toggles an in-memory flag and turns black when enabled. The loaded GPX is held in RAM, limited to 2 MB, and is lost on reboot. The map shows directional chevrons every 50 m and start/end markers. The bottom-right bar shows remaining / total distance while a route is loaded, or a dash for the remaining distance when more than 50 m off route. Flip reverses the displayed direction and remaining-distance calculation. The native C++ client follows the login, listing and GPX export requests used by kompy. Komoot may change these endpoints.

GPS activity recording starts automatically with a valid fix. The bottom status bar always shows total distance to one decimal kilometre on the map and menu screens. It first changes from 0.0 KM at roughly 50 m, with updates at most every five seconds. Save has a black X across it and is inactive at or below 1 km. Above 1 km the X disappears and Save becomes active. It exports a GPX to `/ACTIVITIES`, clears the active recording and attempts the Komoot upload. Reset clears the active recording without saving or uploading. Activity results are logged to the serial console without adding messages to the menu.

Activity GPX exports omit elevation entirely, including when exporting an older recording that contains GPS altitude. Komoot says it supplies elevation from its own data when an imported file has no elevation values. See [Komoot’s import guidance](https://support.komoot.com/hc/en-us/articles/10207928895386-Edit-completed-activities).

To test in the companion T5 emulator, load the emulator binary and a FAT card image containing `SETTINGS.INI`, then enable simulated GPS and configure the emulator's network relay. The emulator and card-image tooling are maintained separately.

## Map data

Map data © [OpenStreetMap contributors](https://www.openstreetmap.org/copyright), available under the Open Database License. Before public distribution, provide accessible attribution on the device. Vendored H3 license and notices are in `vendor/h3/`.

## Fonts

The menu uses Fira Sans Bold under the SIL Open Font License in `assets/fonts/OFL.txt`. The generated EPDiy headers are checked in. To regenerate them, install `freetype-py` in your Python environment and run `python3 tools/generate-fonts.py` after setup.
