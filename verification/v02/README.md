# V0.2 验证记录：复刻 Apple Magic Trackpad 2（05AC:0265）并被 macOS 原生驱动接管

日期：2026-12-15 22:00–23:30（Mac mini / macOS 27.2.1 / ESP32-S3-N16R8 原生 USB 口）
固件：`firmware/esp32s3_touch_probe`（`build/esp32s3_touch_probe.bin`，204,448 字节）
结论：**通过**。macOS `AppleMultitouchTrackpadHIDEventDriver` + `AppleMultitouchDevice` 完整初始化，
系统已产生真实的 光标移动、连续滚动、左键单击 三类事件；触摸帧也被系统私有框架正确解析。

---

## 1. 最终状态一览

| 能力 | 报告通道 | 实测结果 | 证据文件 |
|---|---|---|---|
| 设备身份/驱动匹配 | - | VID/PID `05ac:0265`，`AppleMultitouchDevice` 出现，30 列 × 22 行 | `poll_log6.txt`、`fw12_fwlog.txt` |
| 触摸帧（单指/双指）被解析 | 接口0 IN，报告 ID 0x31，`12+9N` 字节 | MultitouchSupport 收到单指 n=1（st 2→4→6，nx 0.286→0.680）、双指 n=2 帧 | `mt_probe3/4/5/11.log` |
| 光标移动 | 接口0 IN，**报告 ID 0x02，8 字节**（Mouse collection） | 光标真实移动，y 恒定、x 随 dx 步进 | `fw10_cursor.csv`、`fw12_cursor.csv`、`fw12_mouse.csv` |
| 双指滚动 | 接口0 IN，报告 ID 0x31，30 字节双指模板 | 连续滚动事件 phase 1→2→4，方向随 dy 翻转 | `fw12_scroll.csv` |
| 左键单击 | 接口0 IN，报告 ID 0x02，8 字节 `byte[1]=0x01` | `leftMouseDown` / `leftMouseUp` | `fw12_mouse.csv` |
| 单指触摸单独驱动光标 | 0x31 21 字节触摸帧 | **否**（系统解析触摸但不移光标） | `fw11_cursor.csv`、`mt_probe_11.log` |

## 2. 关键根因与修复

### 2.1 TinyUSB 剥离 SET_REPORT 首字节 → Feature 0x01 选择器被写坏（决定性）
- 现象：设备能被识别、`AppleMultitouchDevice` 也会创建，但 `Sensor Surface Width/Height`、`Region Descriptor` 为空；
  驱动只发了 `SET F02 → MT 1`，随后 **没有** `SET F99`、`ACT SET F21/F22/F23`；所有合成手势 macOS 毫无反应。
- 原因：TinyUSB `hid_device.c` 在 `report_id == report_buf[0]` 时会把 buffer 前移一字节再回调。
  macOS 发 `SET Feature(0x01, [0x01, sub])` 到回调时只剩 1 字节 `[sub]`；旧代码要求 `bufsize>=2 && buffer[0]==0x01`，
  永远不成立 → 落入 raw 分支把 `s_feature_01` 写成 `{DB,00,02,00}` → 后续 GET F01/FDB/FD1/FD3/FD0/FA1/FD9/F7F 全部长度 2 或 STALL。
- 修复（`touch_probe_main.c` `tud_hid_set_report_cb` 接口0 `case 0x01`）：同时识别 1 字节 `[sub]` 和 2 字节 `[0x01, sub]`，按选择器填长度并选数据源。
- 修后完整握手（`fw12_fwlog.txt`）：
  ```
  [621] SET F01 sel sub=DB len=75
  [621] GET F01 -> DB 00 4B 00
  [622] GET FDB n=75
  [626] SET F02 -> MT 1
  [633] ACT SET F21 n=1
  [647] SET F99 n=2 98 3A
  [648] ACT SET F22 n=13
  [649] ACT SET F23 n=13
  ```
  设备属性齐全（Sensor Surface 15600×11040、30 列 × 22 行、Region Descriptor），私有框架日志：
  `*** Recognized (0x81) family*** (30 cols X 22 rows)`。

### 2.2 FreeRTOS tick 100 Hz → 4 ms 节奏变成 10 ms
- `CONFIG_FREERTOS_HZ=100` 时 `vTaskDelay(pdMS_TO_TICKS(4))` 实际 10 ms；改为 `CONFIG_FREERTOS_HZ=1000`（`sdkconfig` + `sdkconfig.defaults`）。
- 实测 100 步序列用时 ~452 ms（≈4 ms/步）。

### 2.3 光标位移只认 Mouse collection 的 8 字节报告
- macOS 光标位移取 8 字节报告 `[0x02, buttons, relX, relY, 0,0,0,0]`（与 bt2usb 的 `mt2.rs`/`mt2_translate.rs` 一致）。
- 单指 21 字节触摸帧（`12+9×1`）被 `AppleMultitouchDevice` 完整解析，但不移动光标；在触摸帧 `rep[2]` 写 dx（C2）、
  在触摸帧 `rep[1]=1`（D2）均无效。触摸帧与 8 字节鼠标帧交替发送（D3）时两者各自生效 → 后续正式固件按“触摸帧 + 鼠标帧”双通道发。

## 3. E 轮实测数据（AUTO-E，免按键烧录后自动执行）

固件自动序列（`AUTO-E sequence start`，时间戳为固件 ms）：

| 步骤 | 固件日志 | 内容 | 系统侧观测 |
|---|---|---|---|
| E1 | 3130 → 3370 | 8B mouse dx=+8，30 帧，gap 8 ms | `fw12_mouse.csv` t=0.700–0.931 光标 406.2→485.1；`fw12_cursor.csv` t=1.906–2.142 光标 406→485 |
| E2 | 4870 → 5122 | 双指模板 dy=-600，4 ms | `fw12_scroll.csv` t=3.687–3.880 滚动 phase 1→2→4（向下） |
| E3 | 6622 → 6874 | 双指模板 dy=+600，4 ms | `fw12_scroll.csv` t=5.441–5.632 滚动 phase 1→2→4（向上） |
| E4 | 8374 → 8422 | 8B mouse `byte[1]=0x01` 按下 3 帧 + 释放 3 帧 | `fw12_mouse.csv` t=5.926 `t=1`(leftMouseDown)、t=5.948 `t=2`(leftMouseUp)，位置 (485.1,300) |
| E5 | 9922 → 10162 | 8B mouse dx=-8，30 帧 | `fw12_cursor.csv` t=8.694–8.932 光标 479→399；`fw12_mouse.csv` t=7.492–7.725 光标回到 399.9 |
| - | 11662 | `AUTO-E sequence done` | - |

统计：`fw12_cursor.csv` → `samples=1468 moves=30 manhattan_px=170 bbox=(399,300)-(485,300)`。
（`fw12_mouse.csv` 的 t0 比 cursor 晚 1.2 s，故两份文件相对时间不同，各自内部一致。）

`fw12_fwlog.txt` 为事后 `mt2_cmd.py reboot` 重新抓取的完整日志，内容与上表一致（每次重新枚举都会自动跑一遍 AUTO-E）。

## 4. 复现命令

```bash
cd diy-magic-trackpad                          # 仓库根目录
. "$IDF_PATH/export.sh"                        # 激活 ESP-IDF（已激活可跳过）
(cd firmware/esp32s3_touch_probe && idf.py build)
tools/mt2_update.sh                       # 免按键：0xE1 进下载模式 → esptool → 自动回应用（约 5 s）

# 抓取事件（各自写 CSV，参数为秒）
tools/cursor_watch verification/v02/xx_cursor.csv 14 &
tools/scroll_watch verification/v02/xx_scroll.csv 14 &
tools/mouse_watch  verification/v02/xx_mouse.csv  14 &
wait

# 看固件日志 / 让设备重跑自动序列
tools/.venv-hid/bin/python tools/mt2_log.py
tools/.venv-hid/bin/python tools/mt2_cmd.py reboot
```

- `tools/mt2_update.sh`：通过 HID Feature 0xE1（说明：接口1 Actuator 上透传）让固件置 `RTC_CNTL_FORCE_DOWNLOAD_BOOT` 重启进 ROM 下载模式，
  esptool `--after watchdog-reset` 烧录后自动回应用，等 `Magic Trackpad` 重新出现在 ioreg。
- 日志通道：`SET Feature 0xEF`(偏移) + `GET Feature 0xEE`(60 字节/次)，缓冲区 8192 字节，镜像在接口1（`tools/mt2_log.py` 轮询到 8192）。

## 5. 板上交互（当前固件）

- 重新枚举 / 重启 / 烧录后约 2.5 s，自动执行一次 AUTO-E（右移→下滚→上滚→单击→左移）。
- **BOOT 键**每次按下按下表循环一个动作（`which=(boot_count-1)%4`）：

| 按第几次 | 动作 | 预期现象 |
|---|---|---|
| 1, 5, 9… | `boot-move-right` 8B dx=+8 ×40 帧 | 光标右移约 320 逻辑单位（受系统加速影响，实测 40 帧约 110–170 px） |
| 2, 6, 10… | `boot-scroll` 双指 dy=-600 | 向下滚动 |
| 3, 7, 11… | `boot-move-left` 8B dx=-8 ×40 帧 | 光标左移 |
| 4, 8, 12… | `boot-click` 8 字节左键按下/抬起 | 当前位置左键单击 |

注意：自动序列里的单击会点在当时光标所在位置，测试前把光标放在安全空白处（本次验收时位于 485,300）。

## 6. 未完成 / 下一步

- [ ] 触摸帧 `rep[1]` click 位（D2 未观察到鼠标事件，当时未挂 `mouse_watch`，需复测；决定“点按”用触摸帧还是 mouse 字节）
- [ ] 捏合/旋转/三指滑移/Smart Zoom 等多指手势识别
- [ ] Force click：压感阈值 + Actuator 接口 Feature 0x53 OUT 响应
- [ ] 滚动惯性（系统是否自动补惯性；无则固件补）
- [ ] 真实触摸传感器数据接入（当前全部为固件合成序列，ESP32-S3 本身无触控面板）
- [ ] 清理未使用函数编译警告（`run_mouse_fallback`、`run_hdrmouse`、`put_touch`、`run_swipe1*`、`run_interleave` 等）

## 7. 文件索引（verification/v02）

- 固件日志：`fw12_fwlog.txt`（最终 E 轮完整握手 + AUTO-E）、`poll_log6/7/8.txt`（中间轮）
- 事件采样：`fw12_cursor.csv`、`fw12_scroll.csv`、`fw12_mouse.csv`（最终）；`fw10_cursor.csv`（C 轮）、`fw11_cursor.csv`（D 轮）
- 本仓库只提交精选数据；`mt_probe*.log` 抓帧、`update.log`、`baseline_*`、`v02_run2_*` 等原始大转储留在本地未公开。
