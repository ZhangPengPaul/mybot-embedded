# Sources and dependencies

**English** · [简体中文](DEPENDENCIES.zh-CN.md) · [Project setup](README.md) · [Mosaico guide](boards/mosaico/README.md)

MyBot's device firmware manages conversations, connects to Agora RTSA, handles touch input and captures camera frames. This page describes the components used in this repository. The [third-party notices](licenses/THIRD_PARTY_NOTICES.md) and [vendored source inventory](licenses/VENDORED_SOURCES.md) also document the upstream project. Some paths and features in those records refer to the original snapshot.

## Board support and media

| Source | How the firmware uses it |
| --- | --- |
| [mybot-esp32s31](https://github.com/junlon2006/mybot-esp32s31/tree/81b34709d3a3fe2e1e9cbb0aef0e1c799326e1bb) | Mosaico V1.2 power, audio, display, touch, Wi-Fi, LVGL, AOSL, the RISC-V RTSA package and the partition layout. The default volume is 65. |
| [mybot-esp32](https://github.com/junlon2006/mybot-esp32/tree/a5f5393b664125579a202e0d567a240fc0288dfd) | Reference for the Agent Studio device protocol, RTC connection settings and publishing complete JPEG frames. Set the API root with `CONFIG_MYBOT_STUDIO_BASE_URL`. |
| [ESP-Mosaico BSP](https://github.com/esp-mosaico/esp-mosaico-bsp/tree/1179a0714eabce50a22ce8a396036ce1cf4ce4ea/components/mosaico_module_camera) | Camera pin assignments, power sequencing, SC101IOT clock settings and DVP end-of-frame handling. |
| [ESP-IDF v6.1](https://github.com/espressif/esp-idf/tree/v6.1/components/esp_driver_cam) | The board-local [camera driver](boards/mosaico/components/esp_driver_cam/) adds FIFO cleanup, short-frame filtering and DMA frame-tail handling without changing the system ESP-IDF installation. |

The board includes [Agora RTSA](boards/mosaico/components/agora_rtc/README.md) and [AOSL](boards/mosaico/components/aosl/LICENSE). It uses the ESP32-S31 RISC-V static library. The upstream translation runtime, standalone AOSL ESP32-S3 sample project and two legacy Wi-Fi setup screenshots are omitted.

## Display assets

The firmware ships with [companion.bin](boards/mosaico/components/board/display/companion.bin). A normal build uses the bundled file. To regenerate it after changing UI text or artwork, install Python 3, NumPy, Pillow and fontTools, then pass the font file explicitly.

```sh
python3 scripts/bake_companion.py /path/to/NotoSansSC-Regular.ttf
```

- [bake_companion.py](scripts/bake_companion.py) generates the companion and background from geometric shapes. The glyphs come from the LVGL test font at `tests/src/test_files/fonts/noto/NotoSansSC-Regular.ttf` in the upstream LVGL source tree. See the [SIL Open Font License](licenses/LVGL_VIEW_FONT_LICENSE.txt).
- The original 20-pixel font and [font_subset.py](scripts/font_subset.py) remain for reference. The application no longer links that font.
- The [QR encoder](boards/mosaico/components/board/display/qr/) comes from Project Nayuki's `qrcodegen.c` and header in LVGL's `src/libs/qrcode/`. The port retains the [MIT notice](boards/mosaico/components/lvgl/src/libs/qrcode/LICENSE.txt) and removes dependencies on LVGL feature flags and assertions so the device and preview can share one encoder.

## Versions and distribution

[dependencies.lock](dependencies.lock) pins managed components. ESP-SR, ESP-DL, video and sensor drivers retain their respective licenses. Agora RTSA has separate distribution terms. Review the [RTSA notice](licenses/THIRD_PARTY_NOTICES.md#retained-component-terms) and [AOSL license](boards/mosaico/components/aosl/LICENSE) before redistributing the source or firmware.
