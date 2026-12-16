# DIY 妙控板 · 用 ESP32-S3 复刻 Apple Magic Trackpad 2

> 用一块 ESP32-S3 通过原生 USB 模拟 Magic Trackpad 2（`05AC:0265`），让 macOS 内置驱动直接接管，输出真实的指针移动、滚动、点击与多指手势——电脑端无需安装任何驱动。

**状态：V0.3 输出侧验证全部通过** ✅（[`v0.3` Release](https://github.com/Heyi-2025/diy-magic-trackpad/releases/tag/v0.3)）｜ESP32-S3 枚举为 `05AC:0265` → macOS `AppleMultitouchTrackpadHIDEventDriver` 接管 → 指针 / 滚动 / 点击 / 双指缩放 / 三指切空间 / 三指上滑调度中心全部实测生效。当前输入为固件合成，**真实触控传感器接入留待下一阶段**。

## 这个项目在做什么

Apple 的妙控板插到 Mac 上之所以"免驱"就能用多指手势，是因为 macOS 自带 `AppleMultitouchTrackpadHIDEventDriver`，它会按 USB VID/PID 与 HID 报告描述符匹配设备。项目的思路是：

1. 用 ESP32-S3-N16R8 的原生 USB（OTG）口，模拟成 `VID 0x05AC / PID 0x0265` 的 Magic Trackpad 2；
2. 按 macOS 原生驱动的协议发送触摸帧、鼠标位移、滚动与点击报告；
3. 最终接入真实触控传感器（拆机 A1466 触控板）作为输入源，做成一块有线 USB-C、免驱、支持原生手势的 DIY 妙控板。

## 成果一览

| 阶段 | 能力 | 实测结果 | 证据 |
|---|---|---|---|
| **V0.1** 基础通信 | ESP32-S3 原生 USB HID 探测（键盘 + 鼠标） | BOOT / 重插均让 Mac 收到按键 `a` 与约 2 s 的 60 px 方形光标轨迹 | [verification/v01](verification/v01/README.md) |
| **V0.2** 原生驱动接管 | 伪装 `05AC:0265`；修通 Feature `0x01` 握手；8 字节鼠标报告 + 30 字节双指模板 | 光标移动、双指滚动（phase 1→2→4）、左键 down/up 全部真实生效 | [verification/v02](verification/v02/README.md) |
| **V0.3a** 合成多指手势 | 6 个手势：双指张开 / 捏合、三指横滑半程 / 满程、四指上滑半程 / 满程 | `f110=8` 缩放累计 ±1.64（Safari 实际放大/缩小）；四指半程预览回弹、满程打开调度中心 | [v03 第 1–6 节](verification/v03/README.md) |
| **V0.3b** 分段慢速三指横滑 | BOOT 每按一次推进一档（13 步 10→100%）并保持接触；方向自动交替 | 位移 ≈ 7.6 px / 1% 行程，50% 处无卡顿；≥65% 松手 phase 4 切换；用户 13 步实测通过 | [v03 第 7 节](verification/v03/README.md) |
| **V0.3c** 纵向慢速三指上滑 | 同一机制支持纵向，`slowmode up` 切轴；分段拉出调度中心 | \|f135\| ≈ 0.0089 × 进度%；≥58% 松手打开并停留，≤55% 回弹 | [v03 第 8 节](verification/v03/README.md) |
| **V0.3d** 长按连续慢滑 | 按住 BOOT 连续推进（8 s 0→100%，~100 Hz 帧），松手立即抬手 | 纵向 62% 打开调度中心、横向 87% 切空间 / 87% 返回；32%、37% 回弹；代码清理后 0 警告 | [v03 第 9–11 节](verification/v03/README.md) |

> 每个阶段通过后，验证记录、复现命令与原始数据都归档在 [`verification/`](verification/) 下；关键数字汇总见 [`docs/04-验证总结.md`](docs/04-验证总结.md)，版本变更见 [`CHANGELOG.md`](CHANGELOG.md)。

## 路线图

| 阶段 | 内容 | 状态 |
|---|---|---|
| V0.1 | 基础 USB HID：按键 + 光标移动 | ✅ 已完成 |
| V0.2 | 伪装 Magic Trackpad 2（`05AC:0265`），原生驱动接管；光标 / 滚动 / 点击 | ✅ 已完成 |
| V0.3 | 多指手势 + 慢速三指（a 6 个合成手势 / b 横向分段 / c 纵向分段 / d 长按连续） | ✅ 已完成 |
| V0.4（可选） | 手机网页通过本地 Wi-Fi 实时发送多指坐标，在真实触控板到货前验证输入管线 | ⏳ 计划中 |
| V1.0 | 真实触控传感器接入、Force click（压感 + Actuator 0x53）、双指旋转、三指拖移、滚动惯性 | ⏳ 后续 |

## 仓库结构

```
├── README.md
├── CHANGELOG.md               # 各阶段变更记录
├── docs/
│   ├── 01-项目规划.md
│   ├── 02-开发环境.md
│   ├── 03-开发板与接线.md
│   └── 04-验证总结.md          # 关键数字、阈值、已知异常与证据索引
├── firmware/
│   ├── README.md
│   ├── esp32s3_hid_probe/     # V0.1：ESP-IDF TinyUSB HID 探测固件（键盘 + 鼠标）
│   └── esp32s3_touch_probe/   # V0.2 + V0.3d：Magic Trackpad 2 模拟固件（当前）
├── tools/                     # macOS 主机侧工具：命令、烧录、日志、事件观测
└── verification/              # 各阶段验证记录与数据（总索引 verification/README.md）
    ├── v01/                   # V0.1 键盘 / 光标采样
    ├── v02/                   # V0.2 原生驱动接管、光标 / 滚动 / 点击
    └── v03/                   # V0.3：host/ 合成手势、slow/ 横向、slowup/ 纵向、cont/ 连续慢滑
```

> 说明：V0.2 与 V0.3a 在同一个固件版本里合并交付——`esp32s3_touch_probe` 先实现 V0.2 的 `05AC:0265` 身份、Feature `0x01` 握手和三类输出报告，再直接叠加 V0.3a 的 6 个手势；V0.3b → V0.3c → V0.3d 在其上逐步加入慢速三指（本仓库历史中可见每个阶段独立提交）。V0.2 的验证证据归档在 `verification/v02/`。

## 硬件

- ESP32-S3-N16R8 开发板（16 MB Flash + 8 MB Octal PSRAM）
- 可传数据的 USB 线（接开发板的原生 USB / OTG 口）
- 主机：Mac mini（Apple M6，macOS 27.2.1，arm64）验证环境
- 后续：A1466（2013–2017 MacBook Air）拆机触控板 + 自绘 USB-C 转接板

> 本仓库只包含固件、工具与验证数据，**不包含任何电路板设计资料（原理图 / PCB / Gerber / BOM）**。

## 快速开始

环境：ESP-IDF v6.1.1（安装见 [`docs/02-开发环境.md`](docs/02-开发环境.md)）。首次构建会自动下载 `espressif/esp_tinyusb` 组件。

```bash
. "$IDF_PATH/export.sh"
```

### V0.1 探测固件（`esp32s3_hid_probe`）

```bash
cd firmware/esp32s3_hid_probe
idf.py set-target esp32s3
idf.py build
idf.py -p /dev/cu.usbmodem* flash monitor
```

烧录后设备枚举为普通 HID 键盘 + 鼠标（`0x303a:0x4004`）：上电自动发一次 `a` 键并让光标走一个约 2 秒的方形轨迹；按板上的 BOOT 键会再发一轮。

### 妙控板模拟固件（`esp32s3_touch_probe`，V0.3d）

```bash
cd firmware/esp32s3_touch_probe
idf.py build                      # 干净构建通过，0 警告 0 错误（bin 208,000 字节）
# 首次需手动进下载模式烧录一次；之后可用 tools/mt2_update.sh 免按键更新
tools/mt2_update.sh
```

烧录后设备枚举为 `05AC:0265`（Magic Trackpad 2），由 macOS 原生驱动接管，启动日志打印 `SLOW-CONT firmware ready`。

- **BOOT 键（V0.3d 默认行为）**：按住 = 虚拟三指从 0% 连续线性推进（8 秒到 100%，约 100 Hz 平滑帧），松开 = 立即抬手。
  - 横向（默认）：≥62% 松手切换空间，方向自动交替（默认先向右）；<62% 回弹。
  - 纵向：先用 `tools/mt2_cmd.py slowmode up` 切到纵向模式，按住 ≥58% 松手拉出调度中心并停留，<58% 回弹；完成一轮后自动回到横向。
- **主机命令**（Feature `0xE1`，主机侧不需要按 BOOT）：

```bash
PY=tools/.venv-hid/bin/python          # 需 python 包 hid
$PY tools/mt2_cmd.py hold 7000         # 模拟长按 7 s（≈87%）后松开
$PY tools/mt2_cmd.py slowmode up       # 切换轴：side（横向，默认）/ up（纵向三指上滑）
$PY tools/mt2_cmd.py slow 50 left      # 分段停在 50% 并保持；slow release 抬手 / slow reset 取消
$PY tools/mt2_cmd.py gesture 4         # 触发 V0.3a 的 6 个合成手势之一（N=1..6）
$PY tools/mt2_log.py                   # 读固件日志（8192 字节线性缓冲，满了先 reboot 清空）
```

工具一览与用法见 [`tools/README.md`](tools/README.md)；各命令对应的现象、阈值与数据见 [`verification/v03/README.md`](verification/v03/README.md)。

> ⚠️ 该固件会真的向当前焦点窗口/所在空间输入事件，测试前请把光标和焦点放到安全位置。

## 已知限制

- 当前所有输入均为固件合成（BOOT 或主机命令触发），**尚未接真实触控传感器**；压感 / Force click / Actuator 未实现。
- 慢滑 ≥ 阈值松手时，偶发 phase=4（系统报告完成）但画面未真正切换：横向 18 次有效测试中 12 次切换、6 次未切换；原因未定位（怀疑与全屏空间过渡有关）。
- 调度中心打开后停留，需要再触发关闭或按 Esc / 点选窗口；固件暂无"关闭调度中心"的慢滑方向。
- 双指缩放只作用于光标所在窗口，且目标应用需响应 magnify 手势。
- 只在 macOS 27.2.1（Mac mini M6）实测；三指 / 四指取决于系统设置（`系统设置 → 触控板 → 更多手势`）。
- 为保护隐私，整屏截图未随仓库公开（仅 `verification/v03/host/` 的 3 张 Safari 缩放截图裁剪到浏览器窗口区域）；证据以 CSV / 日志与文档中的数值表为准。

## 文档索引

| 文档 | 内容 |
|---|---|
| [`docs/01-项目规划.md`](docs/01-项目规划.md) | 目标、分阶段计划、通过标准、路线与风险 |
| [`docs/02-开发环境.md`](docs/02-开发环境.md) | macOS 下 ESP-IDF 安装、构建、烧录与只读检查命令 |
| [`docs/03-开发板与接线.md`](docs/03-开发板与接线.md) | ESP32-S3-N16R8 两个 Type-C 口区别、烧录方式与接线安全 |
| [`docs/04-验证总结.md`](docs/04-验证总结.md) | 事件字段 `f110/f132/f135`、阈值、位移线性度、各阶段数字与已知异常 |
| [`verification/README.md`](verification/README.md) | 各阶段验证目录总索引与数据约定 |
| [`tools/README.md`](tools/README.md) | 主机侧工具表（命令、烧录、日志、事件观测、手势录制） |
| [`firmware/README.md`](firmware/README.md) | 固件工程说明与构建步骤 |
| [`CHANGELOG.md`](CHANGELOG.md) | v0.1 → v0.3 变更记录 |

## 声明

- 本项目仅用于个人学习、硬件 DIY 与协议研究。
- Apple、Mac、Magic Trackpad、macOS 是 Apple Inc. 的商标。固件中使用的 `05AC:0265` 仅为在本机实验免驱协议，**不得用于商业销售、冒充官方产品或其它侵权用途**。
- 仓库不包含 Apple 专有资料、拆机图纸、电路板设计资料或第三方受限制源码。代码引用官方 ESP-IDF TinyUSB 示例的部分保留其原始许可（Unlicense OR CC0-1.0，见文件头 SPDX 标识）。
- 本仓库暂未选择开源许可证；如无许可证，默认保留所有权利。如需复用，请先联系作者。
