#!/bin/sh
# Keep each board's target, generated configuration and output separate.
set -eu
cd "$(dirname "$0")/.."
root=$PWD
board=${MYBOT_BOARD:-mosaico}
case "$board" in ""|*[!a-zA-Z0-9_-]*) echo "Invalid board" >&2; exit 2;; esac
test -f "boards/$board/board.cmake" || { echo "Unknown board: $board" >&2; exit 2; }
if [ -x "$root/.local/py61/bin/python" ] && [ "$board" = mosaico ] && [ "${USE_SYSTEM_IDF:-0}" != 1 ]; then
    export IDF_PATH="$root/.local/esp-idf-v6.1"
    export IDF_PYTHON_ENV_PATH="$root/.local/py61"
    export IDF_TOOLS_PATH="$root/.local/tools61"
    export IDF_COMPONENT_CACHE_PATH="$root/.local/cache"
    export ESP_IDF_VERSION=6.1
    export PATH="$IDF_PYTHON_ENV_PATH/bin:$root/.local/riscv32-esp-elf/bin:$IDF_PATH/tools:$PATH"
    unset IDF_TARGET SDKCONFIG SDKCONFIG_DEFAULTS
fi
: "${IDF_PATH:?Activate ESP-IDF first}"
export IDF_COMPONENT_STORAGE_URL=${IDF_COMPONENT_STORAGE_URL:-https://components-file.espressif.com}
if [ "$#" = 0 ]; then set -- build; fi
exec idf.py --preview -B "build/$board" -DMYBOT_BOARD="$board" "$@"
