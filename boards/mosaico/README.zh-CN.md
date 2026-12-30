# ESP-Mosaico CoreBoard V1.2

[English](README.md) · **简体中文** · [项目说明](../../README.zh-CN.md)

## 选型

| 部件 | 本板实现 |
| --- | --- |
| SoC | ESP32-S31，16 MB NOR，16 MB Octal PSRAM |
| 触控 | CO5300 480 × 480 QSPI，CST9220，板上 I²C0 SDA56、SCL3，AI 键 GPIO7 |
| 音频 | ES8311，I²S0 TX52、RX40、BCLK37、WS49、MCLK54、PA45。同步采集麦克风和 DAC 参考，开启云端 3A 与 AI QoS，关闭本地 ESP-SR AEC |
| 视频 | 左 H2，EEPROM 0x50 识别相机板，I²C1 SDA0、SCL1，SCCB 探测 OV3640 或 SC101IOT |
| 连接 | Wi-Fi STA、首次配网热点、原生 HS USB CDC 日志，UART0 保留 |
| RTSA | S31 RISC-V 1.10.1 build 1366494，带字符串账号、RTM、G722 与 JPEG 接口 |

启动时检查主板 eFuse。固件拒绝 V1.0。V1.1 使用 V1.2 映射，未烧录版本时按参考工程的 V1.2 布局处理。只在已确认匹配的 CoreBoard 上使用。摄像头需要官方、已写入识别信息的模组。拔插模组请先关机。

DVP 采集采用 640×480 UYVY，两块驱动缓冲区。先丢弃启动帧，持续出队和归还未使用的帧，按约 1 秒间隔选择当前帧。默认逆时针旋转 90°，保持 UYVY 字节序送入硬件 JPEG 编码器，保留 4:2:2 采样，输出 480×640，质量 65，单帧上限 128 KiB。不把原图写入 Flash。GPIO33 和 34 与 USB Serial/JTAG 复用，所以应用日志走原生 USB OTG CDC。

### 伙伴和取景同屏

- `display/companion.c` 处理触摸、实体键、授权、静音和休眠。滑出按钮取消操作，断触取消手势，续租或观察状态更新不重置通话计时。
- `display/scene.c` 将角色、字体、声波和取景绘制为 RGB565。LVGL 单线程负责屏幕区域刷新及传输。音频线程仅发布短时音量值，通话中不保存音频样本到界面层。状态文字与表情由 A 的 RTM 事件驱动。嘴型和声波跟随实际电平。点按取景时，视线会短暂跟随触点。这个手势只影响动画。
- 本地预览直接取自 DVP，按 5:8 缩小、BT.601 转 RGB565，采用与 JPEG 相同的方向。默认 300×400，关闭旋转时 400×300。采集线程在网络握手期间先启动取景，RTC 就绪后在帧边界交接，始终只有一个 DVP 读者。板端每 120 ms 最多处理一次取景，实际速率取决于传感器时钟与负载。两块 240,000 字节的 PSRAM 缓冲和一块 460,800 字节的合成层长期复用。读取时不等待显示 DMA。超过 850 ms 没有新帧就移除旧画面。
- B 继续使用独立的约 1 FPS JPEG 上行，取景框、按钮和表情不进入上传画面。结束时暂停媒体、撤掉本地画面并清空取景缓冲。静音时保持采集节奏，上行两路都置零。停止会话后不再沿用上一场的静音设置。
- 固件自带 `display/companion.bin`，构建时不依赖美术工具。改动文字后运行 `python3 scripts/bake_companion.py /path/to/NotoSansSC-Regular.ttf` 后再打包。字体和二维码代码来源见 [源码与依赖](../../DEPENDENCIES.zh-CN.md)。

### 界面语言

界面默认为英文。在设置中选择语言后，设备立即刷新画面，并将选择保存到 NVS 的 `screen` 命名空间、`language` 键。切换网络或 Bot 不会改变界面语言。设置缺失或无效时回退为英文。手机通过配网热点跳转到设置页时，使用设备当前的界面语言。

[双语文案表](../../components/board_api/include/ui_strings.def) 将英文和简体中文按条目集中管理。新增字符后需要重新生成字体资源。

### 对话音频

纯语音和视频对话共用 `board_audio_config.h`。请求 MyBot 时开启 `features.cloud_aec` 和 `features.ai_qos`，快发倍率采用服务端默认值 2。Agent A 开启回声消除、降噪和自动增益。Agent B 保留手动轮次。

ES8311 的 RX 槽 0、1 分别是麦克风和同步 DAC 参考。每 60 ms 上行 960 对交错的 16 位样本，共 3840 字节。RTSA 启用 `enable_audio_downlink_aec` 和 `enable_audio_ai_qos`。SDK 的 `pcm_channel_num` 保持 1，下行 G722 解码成 1920 字节的单声道 PCM。串口首包日志应出现 `bytes=3840 cloud_aec=1 ai_qos=1`。检查连续播放、插话和静音，确认没有回授、漏音或语音截断。

### 对话状态和局部刷新

`main/rtc.c` 订阅本次 RTM 频道，`main/agent_state.c` 在 JSON 解析前先核对频道和 A 的发送者账号。只向显示线程送出 `state.listening`、`state.thinking`、`state.speaking` 的开关及时间。B 仍在同频道发布，设备丢弃其消息，RTM 网络层仍有流量。固件没有改变云端发布方式。

同一轮中会出现开始回答后才收到思考结束的情况。新开始的活动优先，旧活动结束不清除新活动，过期和重复事件按各自时间丢弃。思考保持约 170 ms 后才显示「思考中」。听觉空闲和正在听统一为「我在听」，避免跟着环境底噪跳字。没有可用的 RTM 状态时，持续播放约 160 ms 才显示「说话中」，短于 650 ms 的停顿保持原状态。静音立即提示，停止时清除本次状态。变化记录只包含状态名，不打印 RTM 消息正文。

CO5300 局部刷新按 4×4 对齐起点和范围，取景刷新宽度为 320 像素。38,400 字节的 RGB565 传输缓冲每次可装 60 整行。此前 312 像素宽时 LVGL 自动拆成 61 行，实板出现相隔约 122 行的三条细线。不能只修正坐标而忽略缓冲区可容纳的行数。修改时运行 `./tests/run.sh` 的分块覆盖测试，再在实机检查纯色背景。更换摄像头方向或驱动时也要核对完整画幅。

### JPEG 自检和采样设置

ESP-IDF 6.1 的 `esp_driver_jpeg/jpeg_param.c` 中，YUV422 输入配合 YUV420 输出时，`enc_hb_tbl[1][2]` 为 0。驱动参数检查仍会放行，随后将 0 写入 DMA2D 描述符的水平块宽字段。YUV422 输入和输出均为 4:2:2 时，`enc_hb_tbl[1][1]` 为 64。保持 350 ms 超时。升级 IDF 时，重新检查该表和 `tests/check_firmware.py` 中比对的编码配置布局。

S31 的 `JPEG_ENCODE_IN_FORMAT_YUV422` 枚举值对应 FourCC `YVYU`。实际 DMA 输入遵循 Mosaico BSP 的 `wifi_http_cam` 示例，在 `pixel_reverse=false` 时沿用 H2 相机输出的 `U Y0 V Y1`。若把字节重排成 `Y0 V Y1 U`，图像可能出现绿色竖纹，JPEG 仍然可以解码。旋转时将相邻源行的 U、V 分别取平均，Y0、Y1 保持在第 2、4 个字节。不旋转时按行复制有效像素，跳过行尾填充。

点选视频后，启动采集流、请求云端会话之前，设备复用一对 DMA 缓冲区做一次本地彩条自检。红、绿、蓝色块经过与实拍相同的打包和硬编路径，`esp_new_jpeg` 仅在自检时解码合成图并检查三个色带中心的四个分量。最大绝对误差超过 24 时停止启动，彩条不进入 RTC。串口的 `JPEG color test` 记录回读结果，`JPEG camera` 记录真实帧编码耗时。首帧和之后每 15 帧会记录一次成功数，结束时打印 RTSA 接受数与拒绝数。云端仍需核对同一会话的观察提交及召回。

## 故障定位

| 表现 | 核对办法 |
| --- | --- |
| 配对页不出现 | 查 Wi-Fi、网络校时和 TLS。已有有效令牌会直接进入选择页 |
| 能配对但启动 HTTP 400 | 检查服务端是否包含设备视觉协议、Bot 是否已勾选视频与持续观察、是否为普通级联模式 |
| 找不到相机 | 关机后确认插在左侧 H2，检查 EEPROM 和传感器检测日志 |
| JPEG 编码超时 | 若彩条也超时，先检查硬编输入和输出的采样组合、DMA 块宽和内存对齐。若彩条正常，再查实拍帧的长度、步幅、缓存和采集时序 |
| JPEG 可解码但有绿色竖纹 | 查看 `JPEG test bar` 的 UYVY 分量和 `JPEG color test`。检查字节排列与旋转，再核对云端实际图像。仅看 RTSA 发送成功数无法发现此问题 |
| 启动后始终等待 | 先检查 `first JPEG accepted`，再核对服务端 heartbeat、Think、采图回调和 Redis 写入 |
| 只听到环境回声或没有声音 | 检查 ES8311、音频回调、G722 与 60 ms 协商、A 的字符串账号和扬声器输出 |
| 烧录无法连接 | 按住 BOOT 再开机，确认 USB 产品名称从应用名称变成 ESP32-S31 |

## 烧录提示

供电和 USB 数据连接保持稳定。按住 BOOT 开机，约两秒后松开。下载模式会枚举为 ESP32-S31，启动应用后会重新枚举为 MyBot Mosaico。两个串口名称可能不同。

- [分区表](partitions.csv) 中 `nvs` 位于 `0x9000`，`ota_0` 位于 `0x20000`。常规分段烧录见 [项目说明](../../README.zh-CN.md#4-烧录与配对)。
- 已确认使用本分区表并从 `ota_0` 启动时，可以只写应用。先加载 ESP-IDF 环境，再将下面的 `PORT` 替换为实际下载端口。此命令不更新 bootloader 或分区表。
- 从地址 `0x0` 写入合并镜像会覆盖配网和绑定信息。

```sh
python -m esptool --chip esp32s31 -p PORT -b 460800 --before no-reset --after hard-reset --no-stub write-flash 0x20000 release/mosaico-app.bin
```

## 实板记录

2026-12-29 检测到 ESP32-S31NRV16、16 MB Flash、16 MB PSRAM。读取到的实际分区表与 `partitions.csv` 编译结果一致。分段写入的 bootloader、分区表、OTA 初始数据和应用均通过校验。已验证 USB CDC、屏幕、触摸、Wi-Fi、配对和绑定轮询。实板自动识别 SC101IOT（0xDA4A）。视频通话中已验证双向音频、JPEG 发布、视觉记忆写入、RTM 状态和会话回收。OV3640 已编译链接，尚未在对应模组上实测。
