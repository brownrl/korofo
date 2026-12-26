#!/usr/bin/env bash
set -euo pipefail

cd "$(dirname "$0")"
profile="${1:-emulator}"
if [[ "$profile" != emulator && "$profile" != device && "$profile" != indoor-test && "$profile" != device-ride-test ]]; then
    printf 'Usage: %s [emulator|device|indoor-test|device-ride-test]\n' "$0" >&2
    exit 2
fi
toolchain="${KOROFO_TOOLCHAIN_DIR:-$PWD/.toolchain}"
export KOROFO_TOOLCHAIN_DIR="$toolchain"
export IDF_PATH="$toolchain/esp-idf"
export IDF_TOOLS_PATH="$toolchain/tools"
export IDF_PYTHON_ENV_PATH="$toolchain/venv"
if [[ ! -x "$IDF_PYTHON_ENV_PATH/bin/python" ]]; then
    printf 'Run ./setup.sh first.\n' >&2
    exit 1
fi
for package in xtensa-esp-elf cmake ninja; do
    for directory in "$IDF_TOOLS_PATH/tools/$package/"*{,/bin,/*/bin,/CMake.app/Contents/bin}; do
        if [[ -d "$directory" ]]; then PATH="$directory:$PATH"; fi
    done
done
export PATH="$IDF_PYTHON_ENV_PATH/bin:$IDF_PATH/tools:$PATH"
build_dir="$PWD/build/$profile"
mkdir -p "$build_dir"
if ! cmp -s "$PWD/sdkconfig.defaults" "$build_dir/sdkconfig.defaults.snapshot"; then
    rm -f "$build_dir/sdkconfig"
    cp "$PWD/sdkconfig.defaults" "$build_dir/sdkconfig.defaults.snapshot"
fi
emulator_flag=OFF
indoor_flag=OFF
ride_flag=OFF
if [[ "$profile" == emulator || "$profile" == indoor-test ]]; then emulator_flag=ON; fi
if [[ "$profile" == indoor-test ]]; then indoor_flag=ON; fi
if [[ "$profile" == device-ride-test ]]; then ride_flag=ON; fi
idf.py -C "$PWD" -B "$build_dir" -D "SDKCONFIG=$build_dir/sdkconfig" \
    -D IDF_TARGET=esp32s3 -D "KOROFO_EMULATOR=$emulator_flag" \
    -D "KOROFO_INDOOR_TEST=$indoor_flag" -D "KOROFO_RIDE_TEST=$ride_flag" merge-bin --fill-flash-size 16MB
cp "$build_dir/merged-binary.bin" "$build_dir/korofo-$profile.bin"
if [[ "$profile" == indoor-test ]]; then
    "$PWD/tools/make-indoor-test-card.sh" "$build_dir/indoor-test-card.img"
fi
printf 'Built %s\n' "$build_dir/korofo-$profile.bin"
