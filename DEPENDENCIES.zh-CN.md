# 源码与依赖

[English](DEPENDENCIES.md) · **简体中文** · [项目说明](README.zh-CN.md) · [Mosaico 板级说明](boards/mosaico/README.zh-CN.md)

MyBot 设备端实现了会话管理、RTSA 接入、触屏交互与相机采集。第三方组件保留各自的版权和许可。[第三方声明](licenses/THIRD_PARTY_NOTICES.md) 和 [上游版本清单](licenses/VENDORED_SOURCES.md) 来自参考工程，原文中的组件路径和功能说明对应其原始版本。

## 板级支持与媒体

- [mybot-esp32s31](https://github.com/junlon2006/mybot-esp32s31/tree/81b34709d3a3fe2e1e9cbb0aef0e1c799326e1bb) 提供 Mosaico V1.2 的电源、音频、面板、触摸、Wi-Fi、LVGL、AOSL 和 RISC-V RTSA 包，使用其分区布局。音量默认为 65。本工程保留 [RTSA](boards/mosaico/components/agora_rtc/README.md) 和 [AOSL](boards/mosaico/components/aosl/LICENSE)，不包含同传运行时、AOSL 的独立 ESP32-S3 示例工程以及两张旧版配网截图。
- [mybot-esp32](https://github.com/junlon2006/mybot-esp32/tree/a5f5393b664125579a202e0d567a240fc0288dfd) 用于参考 Agent Studio 设备协议、RTC 连接参数和完整 JPEG 上行。API 根地址由 `CONFIG_MYBOT_STUDIO_BASE_URL` 指定。目标芯片使用 ESP32-S31 的 RISC-V 静态库。
- [ESP-Mosaico BSP](https://github.com/esp-mosaico/esp-mosaico-bsp/tree/1179a0714eabce50a22ce8a396036ce1cf4ce4ea/components/mosaico_module_camera) 提供相机针脚、上电顺序、SC101IOT 时钟及 DVP 帧尾稳定性处理的依据。板内 [esp_driver_cam](boards/mosaico/components/esp_driver_cam/) 基于乐鑫 [ESP-IDF v6.1](https://github.com/espressif/esp-idf/tree/v6.1/components/esp_driver_cam) 做了对应的 FIFO 清理、短帧过滤和 DMA 帧尾适配，不修改系统 ESP-IDF。

## 显示资源

固件自带 [companion.bin](boards/mosaico/components/board/display/companion.bin)。修改界面文字或美术后，安装 Python 3、NumPy、Pillow 和 fontTools，运行以下命令重新生成。

```sh
python3 scripts/bake_companion.py /path/to/NotoSansSC-Regular.ttf
```

- 桌面伙伴的角色和背景由 [bake_companion.py](scripts/bake_companion.py) 用几何函数生成。文字取自 LVGL 测试字体 `tests/src/test_files/fonts/noto/NotoSansSC-Regular.ttf`，许可条款见 [SIL Open Font License](licenses/LVGL_VIEW_FONT_LICENSE.txt)。原 20 像素字库与 [font_subset.py](scripts/font_subset.py) 保留作为旧版参考，不再链接到应用。
- [配网二维码编码器](boards/mosaico/components/board/display/qr/)来自 LVGL 的 `src/libs/qrcode/qrcodegen.c` 和对应头文件，原作者 Project Nayuki。保留 [MIT 声明](boards/mosaico/components/lvgl/src/libs/qrcode/LICENSE.txt)，去掉对 LVGL 开关和断言的依赖，让实板和模拟器共用同一编码器。

## 版本与分发

依赖管理器锁文件为 [dependencies.lock](dependencies.lock)。ESP-SR、ESP-DL、视频和传感器驱动等库按自身许可使用。AOSL 和 Agora RTSA 有单独条款，分发前请核对相应许可。
