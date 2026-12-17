# KoRoFo

KoRoFo is standalone ESP-IDF firmware for the LilyGO T5 E-Paper S3 Pro H752-01. It boots directly into a 300 m wide, heading-up map. The Home menu provides placeholder Save and Reset buttons and a Komoot list of five planned routes per page and an active GPX route in memory. Route following is future work.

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
```

Komoot credentials are optional for map use. The optional `TZ` setting accepts a POSIX time zone string and defaults to Central European time. Credentials are stored in plain text on the card. Keep the card and any card images private.

## Map and Komoot

The device requests H3 resolution 7 cells from the [offline map service](https://github.com/brownrl/offlinemaps). It verifies and caches H3D2 compressed tiles on the TF card. The map can use cached tiles without an internet connection. New cells and ready neighbors are downloaded when the service is available.

Press Home to open the menu. Tap Komoot to load planned routes sorted by date. The `<--`, `<<` and `>>` touch controls go back, to the previous page and to the next page. Home returns one screen. Tap a route’s right arrow to download its GPX and return to the menu. The menu shows the loaded route’s name, distance and elevation gain. Remove frees the device’s copy without changing Komoot. Flip toggles an in-memory flag and turns black when enabled. Save and Reset are placeholders. The active GPX is held in RAM, limited to 2 MB, and is lost on reboot. The native C++ client follows the login, listing and GPX export requests used by kompy. Komoot may change these endpoints.

To test in the companion T5 emulator, load the emulator binary and a FAT card image containing `SETTINGS.INI`, then enable simulated GPS and configure the emulator's network relay. The emulator and card-image tooling are maintained separately.

## Map data

Map data © [OpenStreetMap contributors](https://www.openstreetmap.org/copyright), available under the Open Database License. Before public distribution, provide accessible attribution on the device. Vendored H3 license and notices are in `vendor/h3/`.

## Fonts

The menu uses Fira Sans Bold under the SIL Open Font License in `assets/fonts/OFL.txt`. The generated EPDiy headers are checked in. To regenerate them, install `freetype-py` in your Python environment and run `python3 tools/generate-fonts.py` after setup.
