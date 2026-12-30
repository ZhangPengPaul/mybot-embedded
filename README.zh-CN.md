# mybot-embedded

[English](README.md) · **简体中文**

MyBot 桌面伙伴固件。设备通过 Agent Studio 配对，可以纯语音聊天，也可以在用户确认后开启摄像头，边说边看。

当前支持 **ESP-Mosaico CoreBoard V1.2（ESP32-S31）**。搭配官方 H2 相机时，屏幕同时显示取景画面和伙伴表情。SC101IOT 已经过实板验证，OV3640 已适配，尚待实板验证。针脚、采集格式和故障排查见 [Mosaico 板级说明](boards/mosaico/README.zh-CN.md)。

[先看交互](#先看交互) · [在开发板上运行](#在开发板上运行) · [持续视觉如何工作](#持续视觉如何工作) · [Mosaico 板级说明](boards/mosaico/README.zh-CN.md)

## 先看交互

不接开发板也可以试用首页、视频授权、取景布局和通话控件。安装 Zig 0.13 和 Python 3 后，在项目根目录运行以下命令。若 Zig 不在 PATH 中，可用环境变量 `ZIG` 指定可执行文件。

```sh
./scripts/preview.sh
```

用浏览器打开生成的 `release/mosaico-preview.html`。预览与固件共用 C 状态机和绘制代码，使用模拟的音视频和配对数据，不访问麦克风、摄像头或后端。

## 切换界面语言

设备首次启动默认显示英文。点首页右上角的滑杆图标，在 **Settings → Language** 中选择 **简体中文**。切换后立即生效，重启后仍保留。要切回英文，点「设置 → 语言 → English」。

首次配网和配对时也可以点右上角的「中文」或「English」，二维码和配对码保持不变。离线预览提供相同的操作，浏览器独立保存语言选择。对话语言由 Agent Studio 中的 Bot 设置控制。

## 在开发板上运行

### 1. 准备硬件和服务

- 使用 USB 数据线连接主板。需要视频时，请先关机，再将官方相机接到左侧 H2。
- 准备可用的 MyBot Server 和 Agent Studio。当前设备使用声网 CN 区域，需要 RTC、RTM 和对话式 AI 服务。设备通过后端领取运行时凭据，无需将项目证书或模型密钥写入固件。
- 在 Agent Studio 中创建普通级联 Bot。使用「一起看」还需启用视频模态和持续观察，后端需支持设备视频授权、观察心跳和会话回收。当前固件不支持同传、数字人和陪伴模式。

### 2. 配置 API 地址

**首次构建前**，复制 [配置模板](sdkconfig.local.example)，将 `sdkconfig.local` 中的值改为自己的 HTTPS API 根地址。下方域名仅作示例。请包含部署所用的路径前缀，例如 `/api`。

```sh
cp sdkconfig.local.example sdkconfig.local
```

```ini
CONFIG_MYBOT_STUDIO_BASE_URL="https://studio.example.org/api"
```

- `sdkconfig.local` 已被 Git 忽略。地址会编入固件，请勿在其中放入账号、密钥、查询参数或片段。地址末尾的斜杠会自动去掉。
- **已经编译过**时，ESP-IDF 会沿用 `build/mosaico/sdkconfig`。请运行 `./scripts/idf.sh menuconfig`，在 **MyBot Agent Studio → HTTPS API base URL** 中修改，保存后重新编译。只编辑默认值不会覆盖已有配置。
- 未配置地址时也能编译。设备会提示设置平台 URL 并重新编译，不发起配对或通话。切换服务地址后，需要在新服务上配对。

### 3. 编译与检查

使用带 `esp32s31` 预览支持的 ESP-IDF v6.1.0、RISC-V 工具链、Python 3.10+、CMake、Ninja 和主机 C 编译器。先加载 ESP-IDF 环境，例如 `. "$IDF_PATH/export.sh"`。首次构建会按 [dependencies.lock](dependencies.lock) 获取托管组件。

```sh
./scripts/idf.sh build
./tests/run.sh
./scripts/package.sh
python3 tests/check_firmware.py
```

默认板型为 `mosaico`。脚本在本机已有配套的 `.local/` 工具链时会优先使用它，设置 `USE_SYSTEM_IDF=1` 可使用当前激活的 ESP-IDF。打包脚本生成以下文件和相应的 SHA-256 校验文件。

| 文件 | 用途 |
| --- | --- |
| `release/mosaico-app.bin` | 应用镜像。已确认使用当前分区表和 `ota_0` 启动时，写入地址为 `0x20000` |
| `release/mosaico.bin` | 从 `0x0` 开始的合并镜像，用于空板初始化 |

**已配网或绑定的设备请勿直接写入合并镜像**，它会覆盖 NVS 数据区。固件检查会报告是否已配置 API，但不会发出网络请求。

### 4. 烧录与配对

关机后按住 BOOT 重新开机，约两秒后松开。使用 `python -m serial.tools.list_ports -v` 确认下载端口。以下命令使用 ESP-IDF 的分段烧录，保留当前分区布局中的 NVS，并更新 OTA 初始选择。将端口替换为实际设备的端口。

```sh
./scripts/idf.sh -p /dev/ttyACM0 flash
./scripts/idf.sh -p /dev/ttyACM0 monitor
```

重启后 USB 端口可能变化。应用的 USB CDC 仅用于日志，烧录前要重新进入下载模式。更多说明见 [板级烧录提示](boards/mosaico/README.zh-CN.md#烧录提示)。

1. 首次开机时，用手机扫描配网码，或加入屏幕显示的 `MyBot-xxxxxx` 热点。热点为开放网络，请在受控环境中操作。配网页未自动打开时，访问 `http://192.168.4.1`。
2. 在 Agent Studio 添加设备，输入屏幕上的六位配对码。绑定成功后设备会进入首页。
3. 点「聊一聊」（Let's chat）或短按 AI 键开始纯语音对话。点「一起看」（Let's look）再点「同意并开启」（Allow & start）后，设备才会开启相机。每次视频对话都需要重新确认。
4. 通话时可调节音量或静音。静音只关闭上行音频，摄像头继续工作。点红色挂断键或按 AI 键结束会话。

## 持续视觉如何工作

设备只加入一次 RTC 频道。Agent A 负责对话，Agent B 订阅画面。设备发布首张 JPEG 后开始发送心跳，服务端按约 1 秒的间隔触发观察。Toybox 将本次会话的视觉记忆提供给 A。伙伴的听、想、说状态只跟随 A 的 RTM 消息。

| 屏幕状态 | 含义 |
| --- | --- |
| 画面已开启 | 本地取景可用，正在等待云端观察结果 |
| 正在看 | 取景仍在更新，服务端最近一次心跳确认观察正常 |
| 观察暂缓 | 保留取景和音频，暂时无法确认新的观察结果 |

**试试视觉回忆。** 让伙伴讲个故事，期间依次在镜头前展示两件物品，每件停留几秒。把它们移出画面后，问伙伴刚才先看到了哪一件。

板端不把相机原图写入 Flash。连续 4 秒未成功发送画面，或 12 秒未收到心跳确认，设备会结束视频通话。断网后会重试清理未结束的会话。设备令牌和待清理的会话 ID 保存在按服务地址区分的 NVS 命名空间中。当前配置未开启 Flash 或 NVS 加密。

## 工程结构

| 路径 | 内容 |
| --- | --- |
| [main/](main/) | 配网、配对、设备 API、对话生命周期、RTSA 和 RTM |
| [components/board_api/](components/board_api/) | 各板型共用的音频、相机、屏幕和交互接口 |
| [boards/mosaico/](boards/mosaico/README.zh-CN.md) | 板级驱动、分区、SDK、显示资源与音频配置 |
| [scripts/](scripts/) | 编译、打包、预览及可选的美术资源生成 |
| [tests/](tests/) | 协议、界面、视频帧、配置和固件检查 |

新增板型时，添加 `boards/<name>/board.cmake`、`sdkconfig.defaults`、`components/board` 和匹配目标芯片的 SDK，实现 [board.h](components/board_api/include/board.h)，并提供 `board_audio_config.h`。使用 `MYBOT_BOARD=<name> ./scripts/idf.sh build` 独立构建。

运行 `./tests/check_preview.sh` 可对比原生和 WebAssembly 渲染并测试交互，需要 Node.js 和已生成的预览。固件已附带 `companion.bin`，只有修改界面文字或美术时才需要用 `python3 scripts/bake_companion.py /path/to/NotoSansSC-Regular.ttf` 重新生成。

## 第三方组件

SDK、驱动、字体和其他组件的来源见 [源码与依赖](DEPENDENCIES.zh-CN.md)。Agora RTSA 有单独的分发条款，AOSL 有附加使用条件。对外分发源码或固件前，请核对 [第三方声明](licenses/THIRD_PARTY_NOTICES.md) 和 [AOSL 许可](boards/mosaico/components/aosl/LICENSE)。
