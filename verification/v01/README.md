# V0.1 基础通信验证记录（2026-12-15）

结论：**通过**。按 BOOT 键或重插 USB，都会让 ESP32-S3 向 Mac 发送「键盘 `a` 按一下 + 鼠标走 60 px 方块（约 2 秒）」。

环境：Mac mini M6（macOS 27.2.1，arm64），无实体键鼠/显示器；macOS 报告存在 1920×1080 主显示器（Online）。板子接在原生 USB/OTG 口（经 USB Hub）。

固件：[`firmware/esp32s3_hid_probe`](../../firmware/esp32s3_hid_probe/)（官方 TinyUSB `tusb_hid` 示例，VID `0x303a` / PID `0x4004`，序列号 `123456`，键盘 + 鼠标复合 HID）。

## 测试方法

- 光标采样：[`tools/cursor_watch.swift`](../../tools/cursor_watch.swift)（Swift + CoreGraphics，每 8 ms 读 `CGEvent(source:nil).location`，只在变化时记一行 `相对秒,x,y`）。
- 按键捕获：[`tools/key_probe.py`](../../tools/key_probe.py)（Tk 窗口，绑定 `<KeyPress>`，只捕获发给本窗口的按键；不是全局键盘监听）。
- 时间基准：各轮日志首行 START 的本地时间。事件时间 = START + 相对秒。

## 第一轮：按 BOOT 键

START 21:27:36，日志 [`test1_press_keys.log`](test1_press_keys.log) / [`test1_press_cursor.csv`](test1_press_cursor.csv)。

3 次按键均被测试窗口收到 `KeyPress keysym=a char='a' keycode=97`：

| 相对秒 | 本地时间 | 备注 |
|---|---|---|
| 232.844 | 21:31:29 | 光标轨迹干净（下表） |
| 257.587 | 21:31:54 | 同时也在移动鼠标，轨迹混叠 |
| 259.302 | 21:31:55 | 同上 |

第一次按键对应的光标轨迹（t=232.798→234.748，99 个移动样本，1.95 s）：

| 腿 | 方向 | 起止相对秒 | 时长 | 位移 | 样本数 |
|---|---|---|---|---|---|
| 1 | 右 | 232.798→233.244 | 0.45 s | +52 px | 22 |
| 2 | 下 | 233.244→233.743 | 0.50 s | +0/+60 px | 25 |
| 3 | 左 | 233.743→234.248 | 0.50 s | −59 px | 25 |
| 4 | 上 | 234.248→234.748 | 0.50 s | −60 px | 25 |

起点 (656,720) → 终点 (649,720)，回到出发高度。符合固件 `mouse_draw_square_next_delta()`：4 段各 25 步、每步 20 ms。屏幕上的边长约 60 px 而非 HID 原值 125：macOS 对鼠标做了加速/缩放（每步约 2.4 px）。

## 第二轮：拔插复现

START 21:33:11，日志 [`test2_replug_keys.log`](test2_replug_keys.log) / [`test2_replug_cursor.csv`](test2_replug_cursor.csv)。

- 21:34:54（相对 103.4 s）拔插 USB。USB 树里 `TinyUSB Device` 的 IORegistry id 从 `0x1000095d1` 变为 `0x10000961e`（重新枚举）。
- 未按任何键，固件上电自动发送：相对 103.408 s 收到 `a`；103.631→105.588 s 光标出现与第一轮同型的方块（99 样本，1.96 s）：

| 腿 | 方向 | 时长 | 位移 | 样本数 | 平均间隔 |
|---|---|---|---|---|---|
| 1 | 右 | 0.45 s | +55 px | 23 | 20.0 ms |
| 2 | 下 | 0.51 s | +59 px | 25 | 20.0 ms |
| 3 | 左 | 0.49 s | −60 px | 25 | 19.7 ms |
| 4 | 上 | 0.51 s | −59 px | 25 | 19.9 ms |

起点 (1194,589) → 终点 (1189,589)。

## 对照 V0.1 通过条件

- [x] 插拔前后设备列表有对应变化：烧录前为 `/dev/cu.usbmodem21401`（Espressif USB JTAG/serial），烧录后为 `TinyUSB Device`（`0x303a:0x4004`），`hidutil list` 中由 `AppleUserHIDEventDriver` 接管；重插后重新枚举。
- [x] 指针可控、按键有效：按 BOOT 键后收到 `a` 且出现 4 腿方形轨迹。
- [x] 重插后可复现：重新上电自动复现同一轨迹与按键。

## 备注与遗留

- 测试时出现过两次“觉得没反应”，原因是键盘测试窗口被其它窗口挡住；指针动作仅 60 px / 2 s，幅度很小。把 `key_probe.py` 的窗口全程置顶并缩到 460×150、放到左上角后正常。**不是板子或 macOS 的问题**——板子本身充当了输入设备，系统正常接收。
- 4 条腿合计净位移 −5~−7 px：第一条腿采样起点/加速取整造成，不影响结论。
- 按键字符 `a` 会发给当时的前台窗口；如果前台是别的应用，会真的往那里打一个 `a`。
- 下一步（V0.2）：验证 macOS 对合成多指报告的匹配。原生多指手势驱动只明确匹配 Apple 的 VID/PID（`05AC:0265` 等），预期需要专门设计报告格式与设备标识。
