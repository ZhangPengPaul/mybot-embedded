#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
cmake -P tests/studio_endpoint.cmake
dir=${CJSON_DIR:-managed_components/espressif__cjson/cJSON}
out=$(mktemp -d)
trap 'rm -f "$out/check"; rmdir "$out"' EXIT
cc -std=c11 -Wall -Wextra -Werror -I main -I boards/mosaico/components/board -I "$dir" tests/test.c boards/mosaico/components/board/frame.c main/protocol.c "$dir/cJSON.c" -lm -o "$out/check"
"$out/check"
board=boards/mosaico/components/board
cc -std=c11 -Wall -Wextra -Werror -I components/board_api/include -I "$board" -I "$board/display" -I main -I "$dir" tests/test_companion.c components/board_api/ui_text.c main/agent_state.c "$dir/cJSON.c" "$board"/display/companion.c "$board"/display/qr/qrcodegen.c "$board"/frame.c -o "$out/check"
"$out/check"
cc -std=c11 -Wall -Wextra -Werror -I "$board/display" tests/test_panel.c -o "$out/check"
"$out/check"
