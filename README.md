# DIY 妙控板 · 用 ESP32-S3 复刻 Apple Magic Trackpad 2

> 用一块 ESP32-S3 通过原生 USB 模拟 Magic Trackpad 2（`05AC:0265`），让 macOS 内置驱动直接接管，输出真实的指针移动、滚动、点击与多指手势——电脑端无需安装任何驱动。

**当前进度：V0.1 基础 USB HID + V0.2 原生驱动接管 + V0.3 多指手势（含慢速三指）已通过** ✅（详见 [verification/v01](verification/v01/README.md)、[verification/v02](verification/v02/README.md)、[verification/v03](verification/v03/README.md)）

## 这个项目在做什么

Apple 的妙控板插到 Mac 上之所以"免驱"就能用多指手势，是因为 macOS 自带 `AppleMultitouchTrackpadHIDEventDriver`，它会按 USB VID/PID 与 HID 报告描述符匹配设备。项目的思路是：

1. 用 ESP32-S3-N16R8 的原生 USB（OTG）口，模拟成 `VID 0x05AC / PID 0x0265` 的 Magic Trackpad 2；
2. 按 macOS 原生驱动的协议发送触摸帧、鼠标位移、滚动与点击报告；
3. 最终接入真实触控传感器（拆机 A1466 触控板）作为输入源，做成一块有线 USB-C、免驱、支持原生手势的 DIY 妙控板。

## 进度

| 阶段 | 内容 | 状态 |
|---|---|---|
| V0.1 基础通信 | ESP32-S3 原生 USB HID：按键 + 光标移动 | ✅ 已完成 |
| V0.2 触控识别 | 伪装 Magic Trackpad 2（`05AC:0265`），`AppleMultitouchTrackpadHIDEventDriver` 接管；光标 / 滚动 / 左键生效 | ✅ 已完成 |
| V0.3 多指手势 | V0.3a 双指捏合缩放、三指横滑、四指上滑调度中心；V0.3b/c 慢速三指分段（横向切空间 / 纵向拉出调度中心）；V0.3d BOOT 长按连续慢滑、松手即抬手 | ✅ 已完成 |
| V0.4 手机输入（可选） | 手机网页在本地网络提供实时多指坐标，S3 继续做 USB Device | ⏳ 计划中 |
| V1.0 真实硬件 | 接入 A1466 触控板传感器、压感与 Actuator 反馈 | ⏳ 后续 |

> 每个阶段通过后，验证记录都会归档到 [`verification/`](verification/) 下，并附上可复现的命令与原始数据。

## 仓库结构

```
├── docs/                 # 项目规划、开发环境、开发板接线
├── firmware/
│   ├── esp32s3_hid_probe/    # V0.1：ESP-IDF TinyUSB HID 探测固件（键盘 + 鼠标）
│   └── esp32s3_touch_probe/  # V0.2 + V0.3d：Magic Trackpad 2 模拟固件（原生驱动接管 + 多指手势 + 慢速三指）
├── tools/                # macOS 主机侧辅助工具（事件采样、HID 命令、烧录、手势/窗口观测）
└── verification/
    ├── v01/                  # V0.1 验证记录与原始数据
    ├── v02/                  # V0.2 验证记录（原生驱动接管、光标 / 滚动 / 点击）
    └── v03/                  # V0.3 验证记录（`host/` 6 个合成手势、`slow/` 横向慢滑、`slowup/` 纵向慢滑、`cont/` 长按连续慢滑）
```

> 说明：V0.2 与 V0.3a 在同一个固件版本里合并交付——`esp32s3_touch_probe` 先实现 V0.2 的 `05AC:0265` 身份、Feature `0x01` 握手和三类输出报告，再直接叠加 V0.3a 的 6 个手势；V0.3b → V0.3c → V0.3d 在其上逐步加入慢速三指（本仓库历史中可见每个阶段独立提交）。V0.2 的验证证据归档在 `verification/v02/`。

## 硬件

- ESP32-S3-N16R8 开发板（16 MB Flash + 8 MB Octal PSRAM）
- 可传数据的 USB 线（接开发板的原生 USB / OTG 口）
- 主机：Mac mini（Apple M6，macOS 27.2.1，arm64）验证环境
- 后续：A1466（2013–2017 MacBook Air）拆机触控板 + 自绘 USB-C 转接板（Rev A）

## 快速开始

环境：ESP-IDF v6.1.1。首次构建会自动下载 `espressif/esp_tinyusb` 组件。

### V0.1 探测固件（`esp32s3_hid_probe`）

```bash
cd firmware/esp32s3_hid_probe
idf.py set-target esp32s3
idf.py build
idf.py -p /dev/cu.usbmodem* flash monitor
```

烧录后设备会枚举为普通 HID 键盘 + 鼠标（`0x303a:0x4004`）：上电自动发一次 `a` 键并让光标走一个约 2 秒的方形轨迹；按板上的 BOOT 键会再发一轮。

### 妙控板模拟固件（`esp32s3_touch_probe`，当前 V0.3d）

```bash
cd firmware/esp32s3_touch_probe
idf.py build
# 首次需手动进下载模式烧录一次；之后可用 tools/mt2_update.sh 免按键更新
tools/mt2_update.sh
```

烧录后设备枚举为 `05AC:0265`（Magic Trackpad 2），由 macOS 原生驱动接管，启动日志打印 `SLOW-CONT firmware ready`。

- **V0.3d 默认行为（慢速三指）**：按住板载 BOOT 键 = 虚拟三指从 0% 连续线性推进（约 8 秒到 100%，~100Hz 平滑帧），松开 = 立即抬手。系统按阈值判定：横向 ≥62% 切换空间（方向自动交替，默认先向右）；纵向 ≥58% 拉出调度中心并停留，<58% 回弹可再试。纵向模式用 `tools/mt2_cmd.py slowmode up` 切换（完成一轮后自动回到横向）。
- **主机命令**（Feature `0xE1`）：`tools/.venv-hid/bin/python tools/mt2_cmd.py slow 50 left` 可停在任意比例并保持（`slow release` 抬手 / `slow reset` 取消）；`hold 6000` 模拟长按 6 秒后松开；`gesture N`（N=1..6）仍可触发 V0.3a 的 6 个合成手势。
- 完整命令、阈值与实测数据见 [verification/v03/README.md](verification/v03/README.md) 第 7–11 节。

采集与观测工具见 [tools/README.md](tools/README.md)，完整验证方法、数据和结论见 [verification/v01](verification/v01/README.md)、[verification/v02](verification/v02/README.md)、[verification/v03](verification/v03/README.md)（v03 目录内：`host/` V0.3a 合成手势、`slow/` 横向慢滑、`slowup/` 纵向慢滑、`cont/` 长按连续慢滑）。

> ⚠️ 该固件会真的向当前焦点窗口输入字符并移动指针，测试前请把光标和焦点放到安全位置。

## 路线图

- ~~**V0.2**：切换到 Magic Trackpad 2（`05AC:0265`）身份，跑通多指触摸报告 → 在 macOS 上得到真实的指针、滚动与点击。~~ ✅
- ~~**V0.3**：多指手势——双指捏合缩放、三指横滑切换空间、四指上滑调出调度中心（V0.3a）；以及可分段 / 连续长按的慢速三指手势（V0.3b–d）。~~ ✅ 输出侧全部跑通
- **V0.4（可选）**：手机网页通过本地 Wi-Fi 实时发送多指坐标，用于在真实触控板到货前验证输入管线。
- **V1.0**：真实触控传感器接入、Force click（压感 + Actuator 0x53）、三指拖移、滚动惯性等。

## 声明

- 本项目仅用于个人学习、硬件 DIY 与协议研究。
- Apple、Mac、Magic Trackpad、macOS 是 Apple Inc. 的商标。固件中使用的 `05AC:0265` 仅为在本机实验免驱协议，**不得用于商业销售、冒充官方产品或其它侵权用途**。
- 仓库不包含 Apple 专有资料、拆机图纸或第三方受限制源码；仓库内未包含 `参考资料/` 目录。代码引用官方 ESP-IDF TinyUSB 示例的部分保留其原始许可（Unlicense OR CC0-1.0，见文件头 SPDX 标识）。
- 本仓库暂未选择开源许可证；如无许可证，默认保留所有权利。如需复用，请先联系作者。
