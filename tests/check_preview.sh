#!/bin/sh
# Native/WebAssembly pixel comparison and end-to-end gestures on the packaged payload.
set -eu
cd "$(dirname "$0")/.."
b=boards/mosaico/components/board
p=$b/display
tmp=$(mktemp -d)
trap 'rm -f "$tmp/render" "$tmp/"*.rgb; rmdir "$tmp"' EXIT
cc -std=c11 -Wall -Wextra -Werror -O2 -I "$b" -I "$p" -I components/board_api/include \
  tests/demo.c components/board_api/ui_text.c "$p/scene.c" "$p/companion.c" "$p/qr/qrcodegen.c" -lm -o "$tmp/render"
for s in 0 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 20 21 22 23 24 25 26 27 28; do
  "$tmp/render" "$p/companion.bin" "$s" "$tmp/$s.rgb"
done
for s in 4 21; do
  "$tmp/render" "$p/companion.bin" "$s" "$tmp/$s-zh.rgb" 1
done
node tests/check_preview.cjs "$tmp"
