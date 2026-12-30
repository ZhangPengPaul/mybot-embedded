# mybot-embedded

**English** · [简体中文](README.zh-CN.md)

Turn an **ESP-Mosaico CoreBoard V1.2 (ESP32-S31)** into a desktop voice companion. With the optional H2 camera, you can show it two objects, put them away and ask which one it saw first.

[Open Agent Studio China](https://agentstudio.shengwang.cn/) · [Pair a flashed board](#pair-in-agent-studio) · [Display language](#display-language) · [Offline preview](#try-the-preview) · [Mosaico guide](boards/mosaico/README.md)

## Set up a board

Use [Agent Studio China](https://agentstudio.shengwang.cn/) with a Shengwang account and a CN project. The hosted service runs the backend and issues device credentials. Keep the App Certificate and model API keys off the board.

| What you have | Where to start |
| --- | --- |
| A board showing a six-digit code | [Choose a bot](#1-prepare-your-bot), then [enter the code](#pair-in-agent-studio). |
| A board running this firmware for Agent Studio China | [Connect to Wi-Fi](#connect-to-wi-fi) and pair it. |
| A new board or firmware pointing at another service | Follow steps 1–4 below. |

### 1. Prepare your bot

1. Sign in to [Agent Studio](https://agentstudio.shengwang.cn/). In [My Bots](https://agentstudio.shengwang.cn/agents), choose **+ Create Bot → Conversation assistant**, or edit an existing conversation assistant.
2. Under **Core**, name the bot and select or create a **Project** with RTC, RTM and Conversational AI enabled. Use the standard ASR → LLM → TTS cascade. This firmware supports conversation assistants only.
3. For voice only, save the bot. For camera calls, open **Capabilities → Video modality**, select **Enable video modality**, then **Continuous observation**, and click **Save**. Keep **Companion mode** and digital avatars off. The animated character on the board works with a standard conversation assistant.
4. If the board already shows a code, choose **Yes, pair a device** after creating the bot and [finish pairing](#pair-in-agent-studio). Otherwise, you can open the pairing wizard later from the bot's menu.

### 2. Configure the API address

For a fresh checkout, copy the [CN configuration template](sdkconfig.local.example) **before the first build**.

```sh
git clone https://github.com/ZhangPengPaul/mybot-embedded.git
cd mybot-embedded
cp sdkconfig.local.example sdkconfig.local
```

The template points to the hosted service. Use [Agent Studio](https://agentstudio.shengwang.cn/) in your browser. The firmware needs the full address ending in `/api`.

```ini
CONFIG_MYBOT_STUDIO_BASE_URL="https://agentstudio.shengwang.cn/api"
```

**Already built this project?** Edit the URL in `sdkconfig.local` for future clean builds. ESP-IDF also caches the active value in `build/mosaico/sdkconfig`. Run `./scripts/idf.sh menuconfig` in your ESP-IDF environment, set **MyBot Agent Studio → HTTPS API base URL** to the same URL, save, rebuild and flash. Each API root has its own pairing, so pair again when switching services.

For a compatible self-hosted deployment, substitute its HTTPS API root. Changing the URL leaves the RTC region set to CN. Git ignores `sdkconfig.local`, but the URL is embedded in the firmware. Keep credentials, query strings and fragments out of it.

### 3. Build and test

Use a macOS or Linux shell with ESP-IDF v6.1.0, preview support for `esp32s31`, the RISC-V toolchain, Python 3.10+, CMake, Ninja, `shasum` and a host C compiler. Activate the ESP-IDF environment in your terminal, for example with `. "$IDF_PATH/export.sh"` if `IDF_PATH` is set. The first build downloads the components in [dependencies.lock](dependencies.lock).

```sh
./scripts/package.sh
grep '^CONFIG_MYBOT_STUDIO_BASE_URL=' build/mosaico/sdkconfig
python3 tests/check_firmware.py
```

Check that the printed URL matches the one in step 2 and the check reports `Agent Studio API: configured`. This offline check also verifies both packaged images against their SHA-256 checksums. The default board is `mosaico`. The scripts prefer a matching toolchain in `.local/` when present. Set `USE_SYSTEM_IDF=1` to use your active ESP-IDF installation.

### 4. Flash and pair

For video, power off the board before plugging the official camera into the **left H2 connector**. SC101IOT has been tested on hardware. OV3640 detection is implemented and awaits hardware testing.

Connect a USB data cable. Hold **BOOT** while powering on, then release it after about two seconds. Find the **ESP32-S31** download port and replace `/dev/ttyACM0` below with your port.

```sh
python -m serial.tools.list_ports -v
./scripts/idf.sh -p /dev/ttyACM0 flash
```

With the supplied partition layout, this command preserves Wi-Fi and pairing storage and initializes the OTA boot selection. After reboot the application appears as **MyBot Mosaico**. Its USB port is for logs and may have a different name. To monitor it, list the ports again and run `./scripts/idf.sh -p PORT monitor` with the application port.

| Packaged image | Use |
| --- | --- |
| `release/mosaico-app.bin` | [Application-only update](boards/mosaico/README.md#flashing-notes) at `0x20000` after verifying the partition table and active `ota_0` slot. |
| `release/mosaico.bin` | Full image at `0x0` for a blank board. **Overwrites Wi-Fi and pairing data.** |

#### Connect to Wi-Fi

Scan the Wi-Fi QR code on the screen or join the displayed `MyBot-xxxxxx` hotspot from your phone. Use this open network in a controlled environment. If the setup page does not open, visit `http://192.168.4.1` while connected to the hotspot. Select your Wi-Fi network and wait for **Pair MyBot** and a six-digit code.

#### Pair in Agent Studio

1. In [My Bots](https://agentstudio.shengwang.cn/agents), click **⋮** on your bot’s card and select **Devices → + Pair a new device**. If the wizard is already open, continue there.
2. On **Flash Firmware**, select **Conversation firmware is already flashed — skip download**. On the Wi-Fi step, confirm the board is online and click **Next**.
3. Read the six digits on the **Mosaico screen**. Enter them in the browser and click **Bind device**. The board opens its home screen once paired.

#### Make your first call

- **Voice** — Tap **Let's chat** or briefly press the AI button. Ask a question and wait for a spoken reply.
- **Video** — Tap **Let's look → Allow & start**. The camera preview and character share the screen. Wait for **Watching** before trying the [visual memory test](#how-continuous-vision-works).

Each video call asks for consent before sending camera frames to the service for analysis. **Muting leaves the camera on.** Tap the red hang-up button or press the AI button to end the call and turn off the camera.

### Troubleshooting

| Symptom | What to check |
| --- | --- |
| **Set the API URL and rebuild.** | The active URL is empty. Set it in `menuconfig`, rebuild and flash. |
| The site rejects the code | Check that the site and firmware use the same service. Use the current code on the screen. |
| **Continuous observation** is missing or disabled | Select a project, use a conversation assistant with the standard cascade, turn off Companion mode and digital avatars, then enable video modality first. |
| The camera preview appears but **Watching** never does | Verify both video settings on the paired bot and check project access to RTM and Conversational AI. See the [Mosaico troubleshooting guide](boards/mosaico/README.md#troubleshooting). |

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

## Try the preview

You can explore the home screen, camera consent prompt, viewfinder and call controls without a board. Install Zig 0.13 and Python 3, then run this command from the project root. If Zig is outside your `PATH`, set `ZIG` to its executable path.

```sh
./scripts/preview.sh
```

Open the generated `release/mosaico-preview.html` in a browser. The preview uses the same C state machine and renderer as the device. It simulates audio, video and pairing data and runs offline, without accessing your microphone or camera.

## Display language

The screen starts in **English**. Tap the sliders in the top-right corner of the home screen, then choose **Settings → Language → 简体中文**. Select **English** in the same row to switch back. Changes take effect immediately and survive a restart.

During Wi-Fi setup and pairing, the button in the top right switches languages without changing the QR code or pairing code. The offline preview has the same controls and remembers its own selection in the browser. Set the bot's conversation language separately in Agent Studio.

## Project layout

| Path | Contents |
| --- | --- |
| [main/](main/) | Wi-Fi setup, pairing, device API, session lifecycle, RTSA and RTM |
| [components/board_api/](components/board_api/) | Shared audio, camera, display and input interfaces |
| [boards/mosaico/](boards/mosaico/) | Drivers, partition table, SDKs, display assets and audio settings |
| [scripts/](scripts/) | Build, packaging, preview and optional asset generation |
| [tests/](tests/) | Protocol, UI, video frame, configuration and firmware checks |

To add a board, create `board.cmake`, `sdkconfig.defaults` and `components/board` under `boards/<name>/`. Supply the SDKs for the target chip, implement [board.h](components/board_api/include/board.h) and provide `board_audio_config.h`. Build separately with `MYBOT_BOARD=<name> ./scripts/idf.sh build`.

Run `./tests/run.sh` after the first build to check the protocol, display, language switching and camera frame handling. To test the browser preview, install Node.js, generate the preview, then run `./tests/check_preview.sh`. This compares native and WebAssembly rendering and exercises the controls. The firmware includes `companion.bin`. If you change the artwork or UI text, regenerate it with `python3 scripts/bake_companion.py /path/to/NotoSansSC-Regular.ttf`.

## Third-party components

See [Dependencies](DEPENDENCIES.md) for the sources of the SDKs, drivers and fonts. Agora RTSA has separate distribution terms. AOSL has additional conditions of use. Review the [third-party notices](licenses/THIRD_PARTY_NOTICES.md) and the [AOSL license](boards/mosaico/components/aosl/LICENSE) before distributing source code or firmware.
