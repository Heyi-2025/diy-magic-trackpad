# V0.3 多指手势验证记录（2026-12-15 23:45–23:59）

目标：验证固件合成的多指触摸（捏合/张开、三指横滑、四指上滑）能否被 macOS 识别为系统手势并让桌面/应用产生响应。
结论：**手势链路全部打通**。macOS 侧发出了对应的手势事件（CGEvent type 29/30，field 110 区分类型，field 132 为 phase），
并且 Safari 缩放、调度中心（Mission Control）预览/打开均实测生效。

## 1. 当前固件行为（`firmware/esp32s3_touch_probe`）

- 每次上电/USB 重新枚举、MT 启用 2.5 秒后自动跑一次 `AUTO-V3`（会实际触发缩放/调度中心预览，约 13 秒跑完）：
  `P1-pinch-out` → `P2-pinch-in` → `S3-horiz-half`(三指横滑半程) → `S4v-vert-half`(四指上滑半程)。
- **BOOT 键**每按一次循环 6 个手势（`boot_count` 从 1 开始，按 `(n-1)%6` 选择）：

| 按第几次(循环) | 动作 | 手势参数 | 预期现象（光标在支持手势的窗口上） |
|---|---|---|---|
| 1 | 双指张开 / 放大 | 间距 1200→4000，80 步×8ms | 光标所在窗口内容放大 |
| 2 | 双指捏合 / 缩小 | 间距 4000→1200，80 步×8ms | 光标所在窗口内容缩小 |
| 3 | 三指横滑半程 | n=3 横向 -400→600 再折返，40 步×8ms | 被系统取消（phase 8），无切换 |
| 4 | 四指上滑半程 | n=4 纵向 -1200→300 再折返，50 步×8ms | 调度中心预览出现后自动退回（“一瞬间”） |
| 5 | 三指横滑满程 | n=3 横向 -1200→1600，70 步×8ms | 完成滑动（phase 4）；单桌面时无可见切换 |
| 6 | 四指上滑满程 | n=4 纵向 -1200→900，60 步×8ms | 调度中心打开并停留（需手动关闭） |

- **主机直接触发（本轮新增，不用按 BOOT）**：`tools/.venv-hid/bin/python tools/mt2_cmd.py gesture N`（N=1..6）。
  原理：Feature `0xE1` 负载 `[0xE1, 0x03, N]`，TinyUSB 剥掉首字节后回调拿到 `[0x03, N]`；
  固件 `probe_task` 检测 `s_req_action` 后调用 `run_gesture_action("req", N-1)`（与 BOOT 共用同一套动作）。
  日志会打印 `REQ gesture #N start` → `GESTURE req-xxx ...` → `REQ gesture #N done`。

## 2. 受控实测结果（主机触发，逐动作采集）

采集方式：`tools/run_host_gesture.sh N` 同步记录 `gesture_watch`（手势事件）、`window_watch`（窗口几何）、每 ~0.4s 截图；
数据在 `verification/v03/host/gN_*`。

| # | 动作 | macOS 手势事件（gesture_watch） | 窗口几何（window_watch） | 可见效果 / 证据 |
|---|---|---|---|---|
| 1 | 双指张开 | `t=29 f110=8` phase 1→2→4（完成），数值累计约 +1.64 | 无变化 | **Safari 测试页明显放大**：`pinch_safari_2_after_out.png`（对比 `pinch_safari_1_before.png`）；`g1_gesture.csv` |
| 2 | 双指捏合 | `t=29 f110=8` phase 1→2→4，数值累计约 −1.64 | 无变化 | **Safari 缩回原大小**：`pinch_safari_3_after_in.png`；`g2_gesture.csv` |
| 3 | 三指横滑半程 | `t=30 f110=23` phase 1→2→**8（取消）** | 无变化 | 单桌面，无可切换目标 → 无可见变化；`g3_*` |
| 4 | 四指上滑半程 | `t=30 f110=23` phase 1→2→**8（取消）** | 1441×901→1245×779→恢复 1441×901（访达 920×436→795×378→920×436） | 调度中心预览闪现后自动退回；`g4_window.csv`、`g4_04.png`（预览帧） |
| 5 | 三指横滑满程 | `t=30 f110=23` phase 1→2→**4（完成）** | 无变化 | 系统接受了滑动，但本机只有 1 个桌面 → 无可见切换；`g5_*` |
| 6 | 四指上滑满程 | `t=30 f110=23` phase 1→2→**4（完成）** | 1441×901→957×599（访达 920×436→611×290），停留 | **调度中心打开并停留**；`g6_12.png`、`g6_window.csv` |

字段含义（实测归纳）：`t=29/30` 为 gesture 类 CGEvent；`f110=8` 为缩放（magnify），`f110=23` 为多指轻扫（swipe，含调度中心手势）；
`f132` phase：1=开始，2=进行中，4=完成，8=取消。`f115` 为 float32 的增量（缩放量），累计和即总缩放幅度。

## 3. 关键发现（解释“有反应但分辨不出”）

1. **双指缩放作用于“光标所在窗口”**。之前光标停在某个 Electron 聊天窗口上（该应用不响应捏合缩放），
   所以 BOOT 的 1/2/7/8/13/14 次（双指张开/捏合）即使 macOS 已正确识别，画面上也看不到变化；
   把光标移进 Safari 窗口后，同样的动作立刻出现整页放大/缩小（`pinch_safari_*.png`）。
2. **第 6/12 次（四指上滑满程）会把调度中心打开并留在屏幕上**，之后继续按 BOOT 时手势是在调度中心里执行的，
   效果看起来就“乱”了——这是分辨不出的主要原因。测试中每次打开调度中心后应先关闭再测下一项。
3. **四指上滑半程（第 4/10 次）** 就是之前看到的那“一瞬间”效果：调度中心预览（窗口整体缩小）然后自动弹回。
4. 本机只有 1 个桌面空间，所以 3/5（三指横滑）没有可见的切换；但事件相位显示半程被取消(8)、满程被接受(4)。
5. 关闭调度中心：本机进程没有辅助功能权限，合成 Esc（CGEvent）无效；用 `open -a "/System/Applications/Mission Control.app"` 可切换关闭。
   光标可用 `CGWarpMouseCursorPosition`（无需辅助功能权限）移动。

## 4. 复现命令

```bash
source esp-env.sh
# 编译+免按键烧录（约 5s）；烧录后等 14s 让 AUTO-V3 跑完
tools/mt2_update.sh

# 受控单手势：触发第 N 个手势 + 同时抓手势事件/窗口/截图（数据进 verification/v03/host/）
tools/run_host_gesture.sh 4      # 例：四指上滑半程

# 只看固件日志
tools/.venv-hid/bin/python tools/mt2_log.py

# 关掉被第 6 个手势打开的调度中心
open -a "/System/Applications/Mission Control.app"
```

测试双指缩放时先把光标移进 Safari/预览等支持捏合的窗口（本记录用 Safari 打开本地测试页 `/tmp/zoomtest.html` 验证，测试后已关闭 Safari）。

## 5. 文件索引（`verification/v03/host/`）

- `gN_gesture.csv`：第 N 个手势期间的 CGEvent 手势事件（`g1`/`g2` 为 Safari 前台的缩放测试）。
- `gN_window.csv`：同期间窗口几何变化（SIG 行；窗口/进程名已把聊天应用名统一脱敏为 `WorkApp`）。
- `gN_cmd.txt`、`gN_trigger_t.txt`：触发命令输出与触发时刻（epoch 秒）。
- 截图 3 张（裁到 Safari 窗口区域）：`pinch_safari_1_before.png` / `_2_after_out.png` / `_3_after_in.png`（缩放前 / 张开放大后 / 捏合缩小后）。
- 四指上滑半程（调度中心预览）与满程（调度中心打开）的证据以 `g4_window.csv`、`g6_window.csv` 的窗口几何收缩/恢复数据为准；当时两张整屏截图含桌面侧栏与聊天窗口内容，因隐私原因未公开上传，仅留在本地。
- 源码：`firmware/esp32s3_touch_probe/main/touch_probe_main.c`（`run_gesture_action`、`s_req_action`、Feature 0xE1 mode=3）；
  工具：`tools/gesture_watch`、`tools/window_watch`、`tools/run_host_gesture.sh`、`tools/mt2_cmd.py`。

## 6. 未完成 / 下一步

- Force click（压感阈值 + Actuator OUT 0x53 响应）、双指旋转（rotation 手势）、三指拖移/轻扫。
- 多桌面/全屏应用下验证三指横滑切换（当前 1 个桌面看不到效果）。
- 4 指满程打开调度中心后，用固件手势（四指下滑）关闭调度中心的自动化清理；或加 host 命令统一复位。
- 清理未用函数编译警告（旧单指滑动/模板滚动/鼠标兼容实验代码）。
- 真实触控传感器接入（目前所有输入仍是固件合成）。

---
