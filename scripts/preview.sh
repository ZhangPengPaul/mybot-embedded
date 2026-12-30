#!/bin/sh
# Build a self-contained demo of the actual board renderer. No IDF or browser plug-ins.
set -eu
cd "$(dirname "$0")/.."
b=boards/mosaico/components/board
p=$b/display
tmp=$(mktemp -d)
trap 'rm -f "$tmp/preview.wasm" "$tmp/preview.wasm.o"; rmdir "$tmp"' EXIT
zig=${ZIG:-"$PWD/.local/preview-tools/ziglang/zig"}
test -x "$zig" || zig=zig
export ZIG_GLOBAL_CACHE_DIR="${ZIG_GLOBAL_CACHE_DIR:-"$PWD/.local/zig-cache"}"
"$zig" cc -target wasm32-wasi -mexec-model=reactor -Oz -flto -DNDEBUG -I "$b" -I "$p" \
    -I components/board_api/include tests/demo.c components/board_api/ui_text.c "$p/scene.c" "$p/companion.c" \
    "$p/qr/qrcodegen.c" -o "$tmp/preview.wasm"
mkdir -p release
python3 - "$tmp/preview.wasm" "$p/companion.bin" <<'PY'
import sys,base64
from pathlib import Path
def b64(i):
    return base64.b64encode(Path(sys.argv[i]).read_bytes()).decode()
page = Path("tests/companion.html").read_text()
assert Path(sys.argv[2]).stat().st_size <= 1600000
page = page.replace('__MODULE__',b64(1)).replace('__ART__',b64(2))
for license in ['licenses/LVGL_VIEW_FONT_LICENSE.txt','boards/mosaico/components/lvgl/src/libs/qrcode/LICENSE.txt']:
    page += '\n<!--\n'+Path(license).read_text().replace('--','—')+'\n-->'
Path("release/mosaico-preview.html").write_text(page)
print('release/mosaico-preview.html')
PY
