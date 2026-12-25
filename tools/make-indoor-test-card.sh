#!/usr/bin/env bash
set -euo pipefail

if [[ $# != 1 || "$1" != *.img ]]; then
    printf 'Usage: %s output.img\n' "$0" >&2
    exit 2
fi

test_dir="$(mktemp -d)"
trap 'rm -rf "$test_dir"' EXIT
mkdir -p "$test_dir/MAPS/TILES/871FA4"
cat > "$test_dir/SETTINGS.INI" <<'EOF'
WIFI_NETWORK=IndoorTest
WIFI_PASSWORD=not-a-real-password
OFFLINEMAPS_URL=https://indoor-test.invalid
TZ=CET-1CEST,M3.5.0,M10.5.0/3
EOF

# Four synthetic road segments around the emulator's default GPS location.
"$IDF_PYTHON_ENV_PATH/bin/python" - "$test_dir/MAPS/TILES/871FA4/70effffff.h3d.zlib" <<'PY'
import sys
from pathlib import Path
Path(sys.argv[1]).write_bytes(bytes.fromhex(
    '789cf330763162ffffff3f9ffbaf428ef093b1726f7ede67626160646228f9cfc020c1c80062'
    'cef9dff1ff04c30788a81b4cd406aa0400268e142f'))
PY

"$IDF_PYTHON_ENV_PATH/bin/python" "$IDF_PATH/components/fatfs/fatfsgen.py" "$test_dir" \
    --output_file "$1" --partition_size 16777216 --sector_size 512 --fat_type 16 \
    --long_name_support --use_default_datetime
printf 'Created synthetic indoor test card: %s\n' "$1"
