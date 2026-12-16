# 更新日志（CHANGELOG）

本项目按"验证阶段"推进；每个阶段都有可复现的数据归档在 [`verification/`](verification/)。日期为实测/完成日期（公开仓库的提交时间稍晚，按周计划分批上传）。

## v0.3（2026-12-17）

- 第 1 周公开快照：V0.1 → V0.3d 全部验证通过，**ESP32 输出侧跑通**（ESP32-S3 原生 USB 枚举为 `05AC:0265`，macOS 原生驱动接管并产生真实指针 / 滚动 / 点击 / 手势事件）。
- 文档定稿：根 `README.md`、[`docs/04-验证总结.md`](docs/04-验证总结.md)、[`verification/README.md`](verification/README.md)、本 `CHANGELOG.md`。
- 本阶段不包含：真实触控传感器接入、Force click 压感与 Actuator 反馈、手机网页输入（列入后续阶段）。

## v0.3d（2026-12-16 00:44–01:16）

- BOOT 改为**长按连续慢滑**：按下沿虚拟三指从 0% 线性推进（`SLOW_CONT_TOTAL_MS=8000`，约 100 Hz 帧，25/50/75% 里程碑日志），到 100% 停 120 ms 自动抬手；中途松开立即抬手离开触摸板，系统按进度阈值判定。
- 松手阈值：纵向 ≥58%（`SLOW_COMMIT_PCT_V=58`）拉出调度中心并停留、<58% 回弹留在纵向模式可重试；横向 ≥62%（`SLOW_COMMIT_PCT_H=62`）切换空间并翻转方向、<62% 回弹方向不变。纵向完成一轮后自动回到横向。
- 新增主机模拟长按：Feature `0xE1` mode=6（`[0xE1,0x06,1]` 按下 / `[0xE1,0x06,0]` 松开），`tools/mt2_cmd.py hold <ms|press|release>`，与实体 BOOT 走同一条 `slow_cont_start/tick/end` 路径。
- 删除未使用的旧 V0.2 实验代码：`touch_probe_main.c` 1279 → 1000 行，`idf.py build` **0 警告 0 错误**（bin 208,000 字节）；设备重启仍枚举为 `05AC:0265`。
- 验证：`verification/v03/cont/` 6 组（c1/c2/c3/c4a/c4b/c4c）命令输出 + 手势事件；用户长按 BOOT 实测确认“没问题”（纵向 100% 打开调度中心、横向 86% 切空间 / 100% 切回）。

## v0.3c（2026-12-16 00:19–00:31）

- 慢速三指增加**纵向轴**：`slow_swipe_t.axis`（0=横向，1=纵向），纵向行程 `Y0=-1600 → Y1=+1300`，三指上滑分段拉出调度中心；完成或取消后调度中心停留 / 回弹。
- BOOT 轴模式 `slowmode side|up`（Feature `0xE1` mode=5），纵向完成一轮后自动回 `side`；`tools/mt2_cmd.py slow <pct> up|down`、`slowmode up|side`。
- 实测（`verification/v03/slowup/`）：|f135| ≈ 0.0089 × 进度%；阈值仍为 |f135| ≈ 0.5，对应约 56–58% 行程（≤55% 取消，≥58% 打开）；快速上滑与横向同为 `f110=23`、phase 1→2→4。用户确认分段慢滑“感觉没啥问题”。
- 记录“三指上滑 = 调度中心（Mission Control）”与 macOS 版本 / 设置的关系：本机 macOS 27.2.1 三指上滑可用，手指数可在 系统设置 → 触控板 → 更多手势 里选三指/四指。

## v0.3b（2026-12-16 00:06–00:18）

- 新增**分段慢速三指横滑**：BOOT 每按一次推进一档（10/15/25/35/40/45/50/55/60/70/80/90/100%，13 步）并保持三指接触不抬起（~10 ms 保持帧，20 s 无推进自动取消）；100% 停 120 ms 自动松手；方向自动交替（默认 `L`）。
- 主机分段控制：Feature `0xE1` mode=4，`tools/mt2_cmd.py slow <pct|release|reset> [right|left]`。
- 实测（`verification/v03/slow/`）：横向位移基本线性 ≈ 7.6 px / 1% 行程；|f135| ≈ 0.0081 × 进度%，松手判定阈值 |f135| ≈ 0.5 ≈ 62% 行程；≥65% 松手 phase=4 但偶发未真正切换（18 次有效测试中 12 次切换，原因未定位）。用户按 BOOT 两轮 13 步实测通过。

## v0.3a（2026-12-15 23:45–23:59）

- 在 V0.2 固件上叠加 6 个合成多指手势：双指张开 / 捏合（缩放）、三指横滑半程 / 满程、四指上滑半程 / 满程（调度中心预览 / 打开）；上电 `AUTO-V3` 演示，BOOT 循环触发。
- 主机直接触发：Feature `0xE1` mode=3，`tools/mt2_cmd.py gesture N`（N=1..6）；`tools/mt2_log.py` 读固件日志；`tools/mt2_update.sh` 免按键烧录（~5 s）；`tools/mt2_observe.sh`、`run_host_gesture.sh`、`gesture_watch` / `window_watch` / `mouse_watch` / `scroll_watch` 观测工具。
- 验证（`verification/v03/host/` + README 第 1–6 节）：手势事件 `type 29/30`、`f110=8`（缩放）phase 1→2→4、`f110=23`（轻扫）半程 phase 8 取消 / 满程 phase 4 完成；Safari 实际放大缩小、调度中心预览与打开均复现。

## v0.2（2026-12-15 22:00–23:30）

- 伪装 **Magic Trackpad 2（`05AC:0265`）**，两个 HID 接口（Trackpad + Actuator）；`AppleMultitouchTrackpadHIDEventDriver` 完整初始化。
- 关键修复：TinyUSB 会剥掉 `SET_REPORT` 首字节，导致 Feature `0x01` 选择器被写坏 → 同时识别 1 字节 `[sub]` 与 2 字节 `[0x01, sub]`；`CONFIG_FREERTOS_HZ` 100 → 1000 恢复 4 ms 节奏；光标位移使用 8 字节 Mouse collection 报告 `[0x02, buttons, relX, relY, …]`。
- 验证（`verification/v02/`）：光标移动、双指滚动 phase 1→2→4、左键 down/up、触摸帧被系统私有框架解析（单指 / 双指）。

## v0.1（2026-12-15）

- 仓库开张：ESP-IDF 官方 `tusb_hid` 示例改造的 USB HID 探测固件（`firmware/esp32s3_hid_probe`，键盘 + 鼠标）。
- 验证（`verification/v01/`）：BOOT 键 / 重插 USB 均让 Mac 收到键盘 `a` 与约 2 秒的 60 px 方形光标轨迹，拔插可复现；主机采样工具 `cursor_watch.swift`、`key_probe.py`。
