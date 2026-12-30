# ESP-Mosaico CoreBoard V1.2

**English** · [简体中文](README.zh-CN.md) · [Project setup](../../README.md)

Use this guide to check board compatibility, verify the media pipeline and diagnose problems during a call. For the first build, follow the [firmware setup guide](../../README.md#set-up-a-board).

## Hardware

| Component | Configuration |
| --- | --- |
| SoC and memory | ESP32-S31, 16 MB NOR flash, 16 MB octal PSRAM |
| Display and input | CO5300 480 × 480 QSPI display, CST9220 touch controller, I²C0 on SDA 56 and SCL 3, AI button on GPIO 7 |
| Audio | ES8311, I²S0 on TX 52, RX 40, BCLK 37, WS 49 and MCLK 54, amplifier enable on GPIO 45 |
| Camera | Left H2 connector, module EEPROM at `0x50`, I²C1 on SDA 0 and SCL 1, SCCB detection for OV3640 and SC101IOT |
| Connectivity | Wi-Fi station, first-boot setup hotspot, native high-speed USB CDC logs, UART0 retained |
| RTSA | S31 RISC-V v1.10.1 build 1366494 with string accounts, RTM, G.722 and JPEG support |

Check the CoreBoard revision before connecting the camera. At startup, the firmware reads the board eFuse and rejects V1.0. It uses the V1.2 pin map for V1.1 and falls back to that map if the revision is blank or unknown. Use an official camera module with a programmed identification EEPROM. **Power off the board before inserting or removing the module.**

The camera shares GPIO 33 and 34 with USB Serial/JTAG. The running application therefore sends logs over native USB OTG CDC.

## Camera and live preview

The DVP driver captures 640 × 480 UYVY frames into two buffers. The firmware discards the startup frames and keeps draining the capture queue. During the network handshake, the preview task reads the camera. Once RTC is ready, it hands off at a frame boundary so only one task reads DVP at a time.

| Path | Processing |
| --- | --- |
| Local preview | Scales to 5/8 of the source dimensions and converts to RGB565 using BT.601. The preview is 300 × 400 by default, or 400 × 300 with rotation off. |
| Agent B | Selects about one frame per second, rotates it 90° counterclockwise by default and encodes a 480 × 640 JPEG with 4:2:2 sampling. Default quality is 65 and the size limit is 128 KiB per image. |

Both paths use the same orientation. Only the camera image goes to Agent B. The viewfinder border, controls and companion stay on the display. Camera frames stay out of flash.

Preview processing runs at most once every 120 ms. The sensor clock and system load determine the actual rate. The display reuses two 240,000-byte PSRAM buffers and one 460,800-byte compositing buffer. Capture can proceed while display DMA runs. The UI clears a stale preview after 850 ms and clears the buffers when the call ends.

### Companion and controls

- [companion.c](components/board/display/companion.c) handles touch, the AI button, consent, muting and sleep. Sliding off a button or losing touch cancels the gesture. Observation updates and lease renewals preserve the call timer.
- [scene.c](components/board/display/scene.c) draws the companion, text, waveform and preview in RGB565. One LVGL thread owns the display updates. The audio tasks pass short-term levels to the UI for mouth and waveform animation. The UI retains no audio samples.
- Tapping the preview briefly draws the companion's gaze toward the touch point. This gesture affects the animation only.
- The firmware includes [companion.bin](components/board/display/companion.bin). After changing the artwork or UI text, run `python3 scripts/bake_companion.py /path/to/NotoSansSC-Regular.ttf` from the project root and repackage. See [Dependencies](../../DEPENDENCIES.md) for the font and QR code sources.

## Language preferences

English is the default. The settings screen switches languages in place. The device stores the selection in the `language` key of the `screen` NVS namespace, independently of the current bot and Wi-Fi network. If the preference is missing or invalid, it falls back to English.

The [string catalog](../../components/board_api/include/ui_strings.def) pairs each English label with its Simplified Chinese translation. Rebuild the font assets after adding new characters. The captive portal uses the current language when it redirects a phone to the setup page.

## Audio

Voice and video calls use [board_audio_config.h](components/board/board_audio_config.h). Both request cloud audio processing (`features.cloud_aec`) and AI QoS (`features.ai_qos`). The server's default fast-send multiplier is 2. Agent A uses cloud echo cancellation, noise suppression and automatic gain control. Local ESP-SR echo cancellation is disabled. Agent B stays in manual turn mode.

The ES8311 supplies the microphone in RX slot 0 and the synchronized DAC playback reference in slot 1. Every 60 ms, RTSA receives 960 interleaved pairs of 16-bit samples, or 3,840 bytes. Both `enable_audio_downlink_aec` and `enable_audio_ai_qos` are enabled. For playback, `pcm_channel_num` stays at 1. Each decoded G.722 packet contains 1,920 bytes of mono PCM.

Check the first uplink message in the serial log for `bytes=3840 cloud_aec=1 ai_qos=1`. Test sustained playback, interruptions and microphone mute. Muting keeps the capture cadence and zeros both uplink channels. Each new call starts unmuted.

## Conversation state

[rtc.c](../../main/rtc.c) subscribes to the RTM channel. Before parsing JSON, [agent_state.c](../../main/agent_state.c) checks the channel and Agent A's sender account. Only the active flags and timestamps for `state.listening`, `state.thinking` and `state.speaking` reach the display thread. Agent B still publishes to the same channel, so its messages consume network bandwidth even though the device discards them. Logs record state changes without message bodies.

The UI favors the most recent activity. For example, a late end-of-thinking event cannot clear a speaking state that has already started. The firmware drops stale or duplicate events by timestamp.

| Screen label | Display rule |
| --- | --- |
| Listening · 我在听 | Idle and active listening share a label to avoid flicker from background noise. |
| Thinking · 思考中 | Appears after about 170 ms of continuous thinking. |
| Speaking · 说话中 | When RTM state is unavailable, sustained playback triggers this label after about 160 ms. Pauses shorter than 650 ms keep it visible. |
| Muted · 已静音 | Appears immediately. Ending the call clears the session state. |

## Display and JPEG diagnostics

### Horizontal lines in the preview

The CO5300 requires 4 × 4 alignment for the origin and extent of a partial refresh. The preview refresh region is 320 pixels wide, so a 38,400-byte DMA buffer holds exactly 60 full RGB565 rows. The previous 312-pixel width made LVGL split transfers at 61 rows and produced three lines roughly 122 rows apart.

Keep the transfer buffer aligned to full rows. Run `./tests/run.sh` after changes, then inspect a solid background on the board. Check the full frame again after changing the camera orientation or driver.

### JPEG timeouts or green vertical stripes

In ESP-IDF 6.1, the YUV422-to-YUV420 entry `enc_hb_tbl[1][2]` in `esp_driver_jpeg/jpeg_param.c` is zero. The driver can accept the parameters and write a zero horizontal block width into the DMA2D descriptor. Matching 4:2:2 input and output uses `enc_hb_tbl[1][1]`, which is 64. Keep the 350 ms timeout. When upgrading ESP-IDF, recheck this table and the encoder configuration layout used by [check_firmware.py](../../tests/check_firmware.py).

The S31 enum `JPEG_ENCODE_IN_FORMAT_YUV422` maps to FourCC `YVYU`. With `pixel_reverse=false`, the H2 camera and DMA path use `U Y0 V Y1`, as in the Mosaico BSP's `wifi_http_cam` example. Reordering bytes to `Y0 V Y1 U` can produce green stripes even in a decodable JPEG. Rotation averages U and V separately across adjacent source rows and keeps Y in the second and fourth bytes. Without rotation, the firmware copies valid row data and skips padding.

### Color-bar self-test

After starting capture and before requesting a cloud session, the firmware encodes synthetic red, green and blue bars through the same packing and hardware path as real frames. It reuses the DMA buffers and uses `esp_new_jpeg` only for the self-test. The decoder checks all four components at the center of each bar. A maximum absolute error above 24 stops startup. The test pattern stays local.

Check `JPEG color test` for the readback result and `JPEG camera` for encoding time. The serial log reports the first accepted JPEG, progress every 15 frames and final accepted and rejected counts. Verify observation writes and recall separately on the server for the same session.

## Troubleshooting

| Symptom | What to check |
| --- | --- |
| No pairing screen | Check Wi-Fi, clock synchronization and TLS. A valid stored device token takes you directly to the home screen. |
| Pairing succeeds but call startup returns HTTP 400 | Check the server's device vision protocol, video input and continuous observation settings, and the bot's cascade mode. |
| Camera not detected | Power off, check the left H2 connector and inspect the EEPROM and sensor detection logs. |
| JPEG encoding times out | If the bars fail too, check sampling, DMA block width and memory alignment. If the bars pass, check frame length, stride and cache timing. |
| A JPEG decodes with green stripes | Inspect `JPEG test bar` UYVY values and `JPEG color test`. Compare with a real image received by the observer. |
| Observation never starts | Check `first JPEG accepted`, then verify heartbeats, HTTP Think requests, snapshot callbacks and Redis writes. |
| Echo or no sound | Check the ES8311, audio callbacks, G.722 and 60 ms packet settings, Agent A's string account and speaker output. |
| The flasher cannot connect | Hold BOOT while powering on and check for the ESP32-S31 USB device. |

## Flashing notes

Keep power and the USB data connection stable. Hold BOOT while powering on and release it after about two seconds. Download mode enumerates as ESP32-S31. The application enumerates as MyBot Mosaico, sometimes on a different port.

- The [partition table](partitions.csv) places `nvs` at `0x9000` and `ota_0` at `0x20000`. For segmented flashing, see [Flash and pair](../../README.md#4-flash-and-pair).
- For an application-only update, first confirm this partition table and the active `ota_0` boot slot. Activate ESP-IDF and replace `PORT` with the download port in the command below. The command leaves the bootloader and partition table intact.
- **Writing the merged image at `0x0` overwrites Wi-Fi and pairing data.**

```sh
python -m esptool --chip esp32s31 -p PORT -b 460800 --before no-reset --after hard-reset --no-stub write-flash 0x20000 release/mosaico-app.bin
```

## Hardware validation

On 2026-12-29, the test board reported an ESP32-S31NRV16 with 16 MB flash and 16 MB PSRAM. The partition table matched the build. Segmented flashing verified the bootloader, partition table, initial OTA data and application.

Hardware tests covered USB CDC, display, touch, Wi-Fi, pairing, binding checks and automatic detection of the SC101IOT (`0xDA4A`). Video calls verified two-way audio, JPEG publishing, visual memory writes, RTM state changes and session cleanup. OV3640 support has been compiled and linked. Hardware validation for that module is pending.
