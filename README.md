# mybot-embedded

**English** · [简体中文](README.zh-CN.md)

MyBot is a desktop AI companion that can remember what you showed it earlier in a conversation. This repository contains its firmware. Pair the device with Agent Studio for voice chat. When you turn on the camera, the live preview and the companion share the screen.

**Supported board** · ESP-Mosaico CoreBoard V1.2 (ESP32-S31). The official H2 camera module with the SC101IOT sensor has been tested on hardware. OV3640 detection is implemented and awaits hardware testing.

[Try the preview](#try-the-preview) · [Set up a board](#set-up-a-board) · [How continuous vision works](#how-continuous-vision-works) · [Mosaico guide](boards/mosaico/README.md)

## Try the preview

You can explore the home screen, camera consent prompt, viewfinder and call controls without a board. Install Zig 0.13 and Python 3, then run this command from the project root. If Zig is outside your `PATH`, set `ZIG` to its executable path.

```sh
./scripts/preview.sh
```

Open the generated `release/mosaico-preview.html` in a browser. The preview uses the same C state machine and renderer as the device. It simulates audio, video and pairing data and runs offline, without accessing your microphone or camera.

## Display language

The screen starts in **English**. Tap the sliders in the top-right corner of the home screen, then choose **Settings → Language → 简体中文**. Select **English** in the same row to switch back. Changes take effect immediately and survive a restart.

During Wi-Fi setup and pairing, the button in the top right switches languages without changing the QR code or pairing code. The offline preview has the same controls and remembers its own selection in the browser. Set the bot's conversation language separately in Agent Studio.

## Set up a board

### 1. Prepare the hardware and services

- Connect the board with a USB data cable. For video, power off the board before attaching the official camera to the H2 connector on the left.
- Set up MyBot Server and Agent Studio. The current firmware uses Agora's CN region and requires RTC, RTM and Conversational AI. The backend issues runtime credentials, so you can keep the Agora App Certificate and model API keys off the board.
- Create a bot in Agent Studio using the standard ASR → LLM → TTS cascade. For video, enable both video input and continuous observation. The backend must handle device camera consent, observation heartbeats and session cleanup. The firmware does not support simultaneous interpretation, digital avatars or Agent Studio's Companion mode.

### 2. Configure the API address

**Before the first build**, copy the [configuration template](sdkconfig.local.example).

```sh
cp sdkconfig.local.example sdkconfig.local
```

Edit `sdkconfig.local`. Replace the example below with your deployment's HTTPS API root, including any path prefix such as `/api`.

```ini
CONFIG_MYBOT_STUDIO_BASE_URL="https://studio.example.org/api"
```

Git ignores `sdkconfig.local`, but the firmware contains the configured URL. Leave credentials, query strings and fragments out of the URL. The build removes trailing slashes.

**Already built the firmware?** ESP-IDF reuses `build/mosaico/sdkconfig`. Run `./scripts/idf.sh menuconfig`, change **MyBot Agent Studio → HTTPS API base URL**, save and rebuild. Editing the defaults alone leaves the existing configuration in effect.

You can build with the URL empty. The device then displays **Set the API URL and rebuild.** Pairing and calls require a build with an API address. Pair again when switching to a new service.

### 3. Build and test

Use ESP-IDF v6.1.0 with preview support for `esp32s31`, the RISC-V toolchain, Python 3.10+, CMake, Ninja and a host C compiler. Activate your ESP-IDF environment, for example with `. "$IDF_PATH/export.sh"`. The first build downloads the managed components pinned in [dependencies.lock](dependencies.lock).

```sh
./scripts/idf.sh build
./tests/run.sh
./scripts/package.sh
python3 tests/check_firmware.py
```

The default board is `mosaico`. The scripts prefer a matching toolchain in `.local/` when present. Set `USE_SYSTEM_IDF=1` to use your active ESP-IDF installation. The firmware check reports whether an API address is configured and runs without contacting the service.

The packaging script produces two images and a SHA-256 checksum file for each.

| Image | When to use it |
| --- | --- |
| `release/mosaico-app.bin` | Application update. Write to `0x20000` only after confirming the current partition table and the `ota_0` boot slot. |
| `release/mosaico.bin` | Full image for a blank board, starting at `0x0`. |

**Writing the full image overwrites non-volatile storage (NVS), including Wi-Fi and pairing data.** For a board already in use, follow the segmented flashing procedure below.

### 4. Flash and pair

Power off the board. Hold **BOOT** while powering it back on, then release it after about two seconds. Run `python -m serial.tools.list_ports -v` to identify the download port.

Replace the example port in each command with the port the board is using at that step. With the supplied partition table, ESP-IDF's segmented flash preserves NVS and updates the initial OTA slot selection.

```sh
./scripts/idf.sh -p /dev/ttyACM0 flash
./scripts/idf.sh -p /dev/ttyACM0 monitor
```

The port may change after reboot. The application's USB CDC port carries logs. Enter download mode again before flashing. See [Mosaico flashing notes](boards/mosaico/README.md#flashing-notes) for application-only updates.

1. On first boot, scan the Wi-Fi QR code with your phone or join the `MyBot-xxxxxx` network shown on the screen. Use this open network in a controlled environment. If the setup page does not appear, open `http://192.168.4.1`.
2. In Agent Studio, add a device and enter the six-digit code shown on the board. The home screen appears once pairing succeeds.
3. Tap **Let's chat** (聊一聊) or briefly press the AI button for voice chat. For video, tap **Let's look** (一起看), then **Allow & start** (同意并开启). The camera requires fresh consent for each video call.
4. Adjust the volume or mute the microphone during the call. **Muting leaves the camera on.** Tap the red hang-up button or press the AI button to end the call.

## How continuous vision works

The device joins one RTC channel. **Agent A** handles the conversation. **Agent B** observes the camera feed while A listens or speaks. Once RTSA accepts the first JPEG, the device starts sending heartbeats. The server triggers observations about once a second. Toybox supplies A with visual memories from the current session. Only A's RTM messages drive the companion's listening, thinking and speaking states.

| On-screen label | What it means |
| --- | --- |
| Camera on · 画面已开启 | The local preview is available. The device is waiting for the first observation. |
| Watching · 正在看 | The preview is fresh and the latest heartbeat confirmed that observation is active. |
| Vision paused · 观察暂缓 | The preview and audio stay on while the device waits for confirmation of new observations. |

**Try a memory test.** While the companion tells a story, show two different objects for a few seconds each. Move them out of view and ask which one appeared first. This tests recall of an earlier frame.

The device keeps camera frames out of flash. It ends the video call after 4 seconds without a successful frame upload or 12 seconds without a heartbeat acknowledgment. If the network drops, the device retries session cleanup after reconnecting.

The device token and any session ID awaiting cleanup live in an NVS namespace specific to the API root. Flash and NVS encryption are disabled in the current configuration.

## Project layout

| Path | Contents |
| --- | --- |
| [main/](main/) | Wi-Fi setup, pairing, device API, session lifecycle, RTSA and RTM |
| [components/board_api/](components/board_api/) | Shared audio, camera, display and input interfaces |
| [boards/mosaico/](boards/mosaico/) | Drivers, partition table, SDKs, display assets and audio settings |
| [scripts/](scripts/) | Build, packaging, preview and optional asset generation |
| [tests/](tests/) | Protocol, UI, video frame, configuration and firmware checks |

To add a board, create `board.cmake`, `sdkconfig.defaults` and `components/board` under `boards/<name>/`. Supply the SDKs for the target chip, implement [board.h](components/board_api/include/board.h) and provide `board_audio_config.h`. Build separately with `MYBOT_BOARD=<name> ./scripts/idf.sh build`.

To test the browser preview, install Node.js, generate the preview, then run `./tests/check_preview.sh`. This compares native and WebAssembly rendering and exercises the controls. The firmware includes `companion.bin`. If you change the artwork or UI text, regenerate it with `python3 scripts/bake_companion.py /path/to/NotoSansSC-Regular.ttf`.

## Third-party components

See [Dependencies](DEPENDENCIES.md) for the sources of the SDKs, drivers and fonts. Agora RTSA has separate distribution terms. AOSL has additional conditions of use. Review the [third-party notices](licenses/THIRD_PARTY_NOTICES.md) and the [AOSL license](boards/mosaico/components/aosl/LICENSE) before distributing source code or firmware.
