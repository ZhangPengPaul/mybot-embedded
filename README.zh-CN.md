# mybot-embedded

[English](README.md) · **简体中文**

把 **ESP-Mosaico CoreBoard V1.2（ESP32-S31）** 变成能跟你聊天的桌面伙伴。接上 H2 摄像头后，可以依次给它看两件物品，拿走后问它「刚才先看到的是什么？」

[打开声网 Agent Studio](https://agentstudio.shengwang.cn/) · [已有配对码](#在-agent-studio-配对) · [切换语言](#切换界面语言) · [离线预览](#先看交互) · [Mosaico 板级说明](boards/mosaico/README.zh-CN.md)

## 在开发板上运行

使用声网账号和国内项目即可接入 **Agent Studio 国内生产环境（CN）**，无需自行部署 MyBot Server。平台会下发设备凭据，固件里无需填写项目证书或模型密钥。

| 你手上的设备 | 从这里开始 |
| --- | --- |
| 屏幕已显示六位配对码 | [选好 Bot](#1-准备-bot)，直接[在网页输入配对码](#在-agent-studio-配对)。 |
| 已烧录连接国内站的 MyBot 固件 | 从[连接 Wi-Fi](#连接-wi-fi)开始，再配对。 |
| 新板子，或固件原先连接其他服务 | 按下面的第 1～4 步操作。 |

### 1. 准备 Bot

1. 登录 [Agent Studio](https://agentstudio.shengwang.cn/)，在[我的 Bot](https://agentstudio.shengwang.cn/agents) 中选择 **+ 创建 Bot → 对话助手**，也可以编辑已有的对话助手。
2. 在「核心」填写 Bot 名称，选择或创建一个已开通 RTC、RTM 和对话式 AI 的声网项目。选用标准 ASR → LLM → TTS 级联模式。当前固件只支持对话助手。
3. 只用语音可以直接保存。要用摄像头，打开 **能力 → 视频模态**，先勾选 **启用视频模态**，再勾选 **持续观察**，点击 **保存**。保持「陪伴模式」和数字人关闭，屏幕上的伙伴表情在普通对话助手下就能使用。
4. 如果设备已有配对码，新建 Bot 后可以选「是的，配对设备」，直接[完成配对](#在-agent-studio-配对)。也可以稍后从 Bot 卡片打开配对向导。

### 2. 配置 API 地址

下载源码，在**第一次编译前**复制[国内站配置模板](sdkconfig.local.example)。

```sh
git clone https://github.com/ZhangPengPaul/mybot-embedded.git
cd mybot-embedded
cp sdkconfig.local.example sdkconfig.local
```

模板已经填好国内生产地址。浏览器打开 [Agent Studio 首页](https://agentstudio.shengwang.cn/)，固件地址要保留末尾的 **`/api`**。

```ini
CONFIG_MYBOT_STUDIO_BASE_URL="https://agentstudio.shengwang.cn/api"
```

**以前编译过这个项目？** 先更新 `sdkconfig.local`，供以后全新编译使用。ESP-IDF 还会沿用 `build/mosaico/sdkconfig` 里的旧地址。请在 ESP-IDF 环境中运行 `./scripts/idf.sh menuconfig`，进入 **MyBot Agent Studio → HTTPS API base URL**，填入上面的完整地址。保存后重新编译、烧录。设备按 API 地址分别保存绑定信息，切换到新服务后要重新配对。

使用自建的兼容服务时，替换为该服务的 HTTPS API 根地址。修改地址后，RTC 区域仍为中国大陆。Git 忽略 `sdkconfig.local`，但地址会写入固件，请勿包含账号、密钥、查询参数或片段。

### 3. 编译与检查

在 macOS 或 Linux 终端准备 ESP-IDF v6.1.0（支持 `esp32s31` 预览目标）、RISC-V 工具链、Python 3.10+、CMake、Ninja、`shasum` 和主机 C 编译器。先激活 ESP-IDF 环境，如果已设置 `IDF_PATH`，可运行 `. "$IDF_PATH/export.sh"`。首次编译会下载 [dependencies.lock](dependencies.lock) 中锁定的组件。

```sh
./scripts/package.sh
grep '^CONFIG_MYBOT_STUDIO_BASE_URL=' build/mosaico/sdkconfig
python3 tests/check_firmware.py
```

核对输出的地址与第 2 步相同，并确认检查结果包含 `Agent Studio API: configured`。这项离线检查也会核对两个镜像的 SHA-256 校验值。默认板型为 `mosaico`。脚本优先使用 `.local/` 下已有的配套工具链，设置 `USE_SYSTEM_IDF=1` 可使用当前激活的 ESP-IDF。

### 4. 烧录与配对

需要视频时，先关机，再把官方相机插到**左侧 H2 接口**。SC101IOT 已通过实板验证。OV3640 已适配自动探测，尚待实板验证。

接好 USB 数据线，按住 **BOOT** 开机，约两秒后松开。先列出串口，找到显示为 **ESP32-S31** 的下载端口，再把下面的 `/dev/ttyACM0` 换成实际端口。

```sh
python -m serial.tools.list_ports -v
./scripts/idf.sh -p /dev/ttyACM0 flash
```

在本项目的分区布局下，以上命令会保留配网和绑定数据，并初始化 OTA 启动槽。重启后 USB 设备显示为 **MyBot Mosaico**，此时串口用于日志，端口名可能改变。查看日志时重新列出端口，把 `./scripts/idf.sh -p PORT monitor` 中的 `PORT` 换成应用端口。

| 打包文件 | 用途 |
| --- | --- |
| `release/mosaico-app.bin` | 已确认分区表匹配且从 `ota_0` 启动时，可在 `0x20000` [只更新应用](boards/mosaico/README.zh-CN.md#烧录提示)。 |
| `release/mosaico.bin` | 用于空板初始化，从 `0x0` 写入。**会覆盖配网和绑定数据。** |

#### 连接 Wi-Fi

用手机扫描屏幕上的配网二维码，或连接屏幕显示的 `MyBot-xxxxxx` 热点。热点为开放网络，请在受控环境中操作。配网页未弹出时，保持连接该热点并打开 `http://192.168.4.1`。选择 Wi-Fi 并联网，等待设备显示「绑定我的伙伴」和六位配对码。

#### 在 Agent Studio 配对

1. 在[我的 Bot](https://agentstudio.shengwang.cn/agents) 中找到目标 Bot 卡片，点击 **⋮ → 设备 → + 配对新设备**。如果已在配对向导中，直接继续。
2. 在「烧录固件」页选 **已烧录对话固件，跳过下载**。在 Wi-Fi 步骤勾选「设备已联网，我准备好输入配对码」，点击 **下一步**。
3. 在网页上输入 **Mosaico 屏幕上的六位数字**，点击 **绑定设备**。配对成功后，设备会进入伙伴首页。

#### 第一次通话

- 点 **聊一聊** 或短按 AI 键，问一个问题，确认能听到语音回答。
- 点 **一起看 → 同意并开启**，取景画面和伙伴会同时出现在屏幕上。等左上角显示「正在看」，再试试[视觉回忆](#持续视觉如何工作)。

每次视频通话都要单独授权，确认后设备才会把画面上传到平台进行分析。**麦克风静音后，摄像头仍在工作。** 点红色挂断键或按 AI 键结束通话，摄像头随之关闭。

### 常见问题

| 现象 | 检查方法 |
| --- | --- |
| 设备提示「请先设置平台 URL」 | 当前固件的地址为空。用 `menuconfig` 设置地址，重新编译、烧录。 |
| 网页提示配对码无效 | 检查网页和固件是否连接同一服务，使用设备屏幕上当前显示的配对码。 |
| 找不到「持续观察」或无法勾选 | 选择对话助手和声网项目，使用标准级联模式，关闭陪伴模式与数字人，先勾选「启用视频模态」。 |
| 有预览，但始终不显示「正在看」 | 核对已绑定 Bot 的两个视频开关和项目的 RTM、对话式 AI 服务。详见 [Mosaico 排查指南](boards/mosaico/README.zh-CN.md#故障定位)。 |

## 持续视觉如何工作

设备只加入一次 RTC 频道。Agent A 负责对话，Agent B 订阅画面。设备发布首张 JPEG 后开始发送心跳，服务端按约 1 秒的间隔触发观察。Toybox 将本次会话的视觉记忆提供给 A。伙伴的听、想、说状态只跟随 A 的 RTM 消息。

| 屏幕状态 | 含义 |
| --- | --- |
| 画面已开启 | 本地取景可用，正在等待云端观察结果 |
| 正在看 | 取景仍在更新，服务端最近一次心跳确认观察正常 |
| 观察暂缓 | 保留取景和音频，暂时无法确认新的观察结果 |

**试试视觉回忆。** 让伙伴讲个故事，期间依次在镜头前展示两件物品，每件停留几秒。把它们移出画面后，问伙伴刚才先看到了哪一件。

板端不把相机原图写入 Flash。连续 4 秒未成功发送画面，或 12 秒未收到心跳确认，设备会结束视频通话。断网后会重试清理未结束的会话。设备令牌和待清理的会话 ID 保存在按服务地址区分的 NVS 命名空间中。当前配置未开启 Flash 或 NVS 加密。

## 先看交互

不接开发板也可以试用首页、视频授权、取景布局和通话控件。安装 Zig 0.13 和 Python 3 后，在项目根目录运行以下命令。若 Zig 不在 PATH 中，可用环境变量 `ZIG` 指定可执行文件。

```sh
./scripts/preview.sh
```

用浏览器打开生成的 `release/mosaico-preview.html`。预览与固件共用 C 状态机和绘制代码，使用模拟的音视频和配对数据，不访问麦克风、摄像头或后端。

## 切换界面语言

设备首次启动默认显示英文。点首页右上角的滑杆图标，在 **Settings → Language** 中选择 **简体中文**。切换后立即生效，重启后仍保留。要切回英文，点「设置 → 语言 → English」。

首次配网和配对时也可以点右上角的「中文」或「English」，二维码和配对码保持不变。离线预览提供相同的操作，浏览器独立保存语言选择。对话语言由 Agent Studio 中的 Bot 设置控制。

## 工程结构

| 路径 | 内容 |
| --- | --- |
| [main/](main/) | 配网、配对、设备 API、对话生命周期、RTSA 和 RTM |
| [components/board_api/](components/board_api/) | 各板型共用的音频、相机、屏幕和交互接口 |
| [boards/mosaico/](boards/mosaico/README.zh-CN.md) | 板级驱动、分区、SDK、显示资源与音频配置 |
| [scripts/](scripts/) | 编译、打包、预览及可选的美术资源生成 |
| [tests/](tests/) | 协议、界面、视频帧、配置和固件检查 |

新增板型时，添加 `boards/<name>/board.cmake`、`sdkconfig.defaults`、`components/board` 和匹配目标芯片的 SDK，实现 [board.h](components/board_api/include/board.h)，并提供 `board_audio_config.h`。使用 `MYBOT_BOARD=<name> ./scripts/idf.sh build` 独立构建。

首次编译后运行 `./tests/run.sh`，可检查协议、显示、语言切换和相机帧处理。运行 `./tests/check_preview.sh` 可对比原生和 WebAssembly 渲染并测试交互，需要 Node.js 和已生成的预览。固件已附带 `companion.bin`，只有修改界面文字或美术时才需要用 `python3 scripts/bake_companion.py /path/to/NotoSansSC-Regular.ttf` 重新生成。

## 第三方组件

SDK、驱动、字体和其他组件的来源见 [源码与依赖](DEPENDENCIES.zh-CN.md)。Agora RTSA 有单独的分发条款，AOSL 有附加使用条件。对外分发源码或固件前，请核对 [第三方声明](licenses/THIRD_PARTY_NOTICES.md) 和 [AOSL 许可](boards/mosaico/components/aosl/LICENSE)。
