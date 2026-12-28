#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
temp_dir="$(mktemp -d)"
trap 'rm -rf "$temp_dir"' EXIT
for source in vendor/h3/*.c; do
    cc -std=c99 -O2 -I vendor/h3 -c "$source" -o "$temp_dir/$(basename "${source%.c}").o"
done
for source in tests/*_test.cpp; do
    name="$(basename "${source%.cpp}")"
    c++ -std=c++17 -Wall -Wextra -Werror -I vendor "$source" main/gpx_overlay.cpp main/activity_store.cpp main/activity_upload_status.cpp "$temp_dir"/*.o -lm -o "$temp_dir/$name"
    "$temp_dir/$name"
    printf 'Passed %s\n' "$name"
done
