#!/usr/bin/env bash
set -euo pipefail

cd "$(dirname "$0")"
toolchain="${KOROFO_TOOLCHAIN_DIR:-$PWD/.toolchain}"
idf="$toolchain/esp-idf"
idf_version=v5.5.6
epdiy="$toolchain/epdiy-upstream"
epdiy_rev=42c16127dc5d4bca15e830624f22666ad914575f

if [[ -n "${T5_IDF_PYTHON:-}" ]]; then
    python="$T5_IDF_PYTHON"
elif [[ "$(uname -s)" == Darwin && -x /usr/bin/python3 ]]; then
    python=/usr/bin/python3
else
    python=python3
fi

"$python" -c 'import sys; sys.exit(0 if (3, 9) <= sys.version_info[:2] < (3, 14) else "Set T5_IDF_PYTHON to a Python 3.9 through 3.13 interpreter.")'

mkdir -p "$toolchain/venv"
if [[ ! -f "$idf/tools/idf.py" ]]; then
    git clone --depth 1 --branch "$idf_version" https://github.com/espressif/esp-idf.git "$idf"
fi
git -C "$idf" submodule update --init --recursive --depth 1 --jobs 8

if [[ ! -d "$epdiy/.git" ]]; then
    git init "$epdiy"
    git -C "$epdiy" remote add origin https://github.com/vroland/epdiy.git
fi
if [[ "$(git -C "$epdiy" rev-parse --verify HEAD 2>/dev/null || true)" != "$epdiy_rev" ]]; then
    git -C "$epdiy" fetch --depth 1 origin "$epdiy_rev"
    git -C "$epdiy" checkout --detach FETCH_HEAD
fi

# The H752-01 uses PCA9535 port 1 bit 2 for the function button.
if ! git -C "$epdiy" apply --reverse --check "$PWD/epdiy-h752-01.patch" 2>/dev/null; then
    git -C "$epdiy" apply "$PWD/epdiy-h752-01.patch"
fi

export IDF_PATH="$idf"
export IDF_TOOLS_PATH="$toolchain/tools"
export IDF_PYTHON_ENV_PATH="$toolchain/venv"
export PIP_CACHE_DIR="$toolchain/pip-cache"

"$python" "$idf/tools/idf_tools.py" install xtensa-esp-elf cmake ninja
"$python" "$idf/tools/idf_tools.py" install-python-env --features=core
