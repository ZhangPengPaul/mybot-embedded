#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
board=${MYBOT_BOARD:-mosaico}
./scripts/idf.sh build
./scripts/idf.sh merge-bin
mkdir -p release
cp "build/$board/mybot_device.bin" "release/$board-app.bin"
cp "build/$board/merged-binary.bin" "release/$board.bin"
(
    cd release
    for image in "$board-app.bin" "$board.bin"; do
        shasum -a 256 "$image" > "$image.sha256"
    done
)
echo "Application: release/$board-app.bin"
echo "Full image: release/$board.bin (0x0, overwrites the NVS gap)"
