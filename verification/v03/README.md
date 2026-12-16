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
. "$IDF_PATH/export.sh"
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

## 7. V0.3b 分段慢速三指横滑（2026-12-16 00:06–00:18，新增，当前固件）

针对“三指横滑切换全屏页面/桌面时在 50% 附近卡一下”的观察，新增一种**慢速分段拖拽**模式：每按一次 BOOT 只把三指推进到下一个进度百分比并**保持三指接触不抬起**，像真实手指按住慢慢拖动那样逐步走过 10%→100%，到 100% 才松手。原 V0.3 固件（6 手势 + AUTO-V3）在开发中已本地备份。

### 7.1 固件行为

- **BOOT 键**（当前固件）：第 1~13 次依次推进到 `10, 15, 25, 35, 40, 45, 50, 55, 60, 70, 80, 90, 100`（%）；每次推进耗时 ≈ 行程/8 帧 × 8ms（5%≈140ms，10%≈280ms），到位后保持；第 13 次到 100% 保持 120ms 后自动松手结束。下一次从 0 开始，**方向自动交替**（主桌面 → 右侧全屏页面；完成后反向回来）。
- 默认方向 `L`（手指从右向左滑，屏幕内容左移，露出右侧下一个空间 = 主桌面切到右侧全屏页面/下一个桌面）；完成后交替为 `R` 返回；取消/超时不变向。
- 保持期间 `probe_task` 每 ~10ms 补一帧静止保持帧（时间戳按真实经过毫秒推进），所以停多久都不会掉线；**20s 没有任何推进**则原地抬手（idle-timeout）。
- 长保持实测正常（8.5 秒不抬手仍能继续，见 7.2-4）。
- 上电/重新枚举不再自动跑 AUTO-V3，只打一行 `SLOW-SWIPE firmware ready: …`。
- 旧 6 个手势仍可用主机命令触发：`mt2_cmd.py gesture N`（N=1..6；若当前有未结束的慢速手势会先自动抬手）。

主机命令（Feature `0xE1` mode=4，负载 `[0xE1, 0x04, pct, dir]`；`dir`: 0=自动 1=右 2=左）：

```bash
PY=tools/.venv-hid/bin/python
$PY tools/mt2_cmd.py slow 10            # 推进到 10% 并保持（首次调用自动开始一段，默认 L）
$PY tools/mt2_cmd.py slow 15            # 从 10% 继续到 15%，仍保持
$PY tools/mt2_cmd.py slow 50 left       # 进入新一段时强制方向：left=向右侧空间，right=返回
$PY tools/mt2_cmd.py slow release       # 抬手结束（>=50% 时固件认为完成，下一段反向）
$PY tools/mt2_cmd.py slow reset         # 原地抬手取消（pct=0 同义）
$PY tools/mt2_log.py                    # 每次推进打印 SLOW begin/move/hold/end 及 REQ slow pct=..
```

### 7.2 实测数据（主桌面空间 ↔ 右侧全屏空间，截屏 1920×1080）

1. **完整慢扫 16 步**（`sweepL_*`，dir=L，主桌面→右侧全屏空间）：手势事件全程 `f110=23`、phase 1→2…（只发一次 phase 1，之后一直是 phase 2，保持期间无新事件但也不结束）；松手后 phase=4，成功切到右侧全屏空间。逐步截图相对初始画面的水平位移（模板匹配）：

   | 进度% | 10 | 20 | 30 | 35 | 40 | 45 | 48 | 50 | 52 | 55 | 60 | 65 | 70 | 80 | 90 | 100 |
   |---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
   | 屏移 px | 36 | 120 | 204 | 248 | 284 | 324 | 348 | 360 | 372 | 396 | 432 | 476 | 516 | 596 | 680 | 764 |
   | 占屏宽 | 1.9 | 6.2 | 10.6 | 12.9 | 14.8 | 16.9 | 18.1 | 18.8 | 19.4 | 20.6 | 22.5 | 24.8 | 26.9 | 31.0 | 35.4 | 39.8 |

   基本线性：**手指每 1% 行程 ≈ 屏幕内容移动 7.6px（≈0.4% 屏宽）**；100% 行程只让内容移动约 40% 屏宽。48%→60% 的位移增量连续（24/12/12/24/36px），**没有在 50% 处出现位移比例突变或停滞**。

2. **系统内部进度 `f135`**（gesture 事件里的 float32 字段，带方向正负）：|f135| ≈ 0.0081 × 进度%。65%→0.5254，68%→0.5499，70%→0.5707，72%→0.5873，75%→0.6117，85%→0.7000，90%→0.7472（V0.3 快速满程手势 g5 到 0.8438）。**松手判定阈值 ≈ 0.5，对应本固件的 ~62% 行程**：60% 松手 → phase 8（取消回弹）；65% 松手 → phase 4（完成切换）。所以系统“过半判定”的 50% 进度并不等于手指行程的 50%。

3. **松手阈值与偶发异常**（`th*`、`t2_*`、`rt_*`）：
   - 60% 松手：phase 8，取消，留在原空间。
   - ≥65% 松手：手势事件均为 phase 4；但**少数几次 phase=4 后画面并未真正切换**（`th70`、`th85`、`t2_72`、`t2_85`、`t2_90`、`rt_2`；有效测试 18 次中 12 次真正切换、6 次未切换），与百分比、方向、保持时长均无明显规律，原因未定位（怀疑与全屏空间过渡/Dock 判定有关，待后续观察）。
4. **长保持**（`longhold_*`）：40% 保持 8.5 秒（保持帧 ~100Hz），画面停在半程不动；继续推进到 65% 松手 → phase 4，成功切回主桌面。说明保持帧足以维持手势不超时。
5. **取消/回弹**：reset 取消后画面回到原空间（phase 8；数据见 `final_sanity_gesture.csv`，仅留在本地）。
6. **默认方向**：烧录/重启后首段为 `dir=L`（数据见 `dirdefault_gesture.csv`，仅留在本地）；主桌面在空间列最左侧，所以首段方向应为 L（更早一版默认 R，从主桌面按会先朝空方向滑，已改）。

### 7.3 复现

```bash
# 1) 编译 + 免按键烧录（设备回到 Magic Trackpad，等约 4s 出现 SLOW-SWIPE ready）
. "$IDF_PATH/export.sh" && (cd firmware/esp32s3_touch_probe && idf.py build) && tools/mt2_update.sh

# 2) 看 BOOT 演示：直接按板子 BOOT 键（每按一次等动作走完再按，日志可核对）
tools/.venv-hid/bin/python tools/mt2_log.py

# 3) 主机细调（任意百分比，不依赖 BOOT），例如扫 10..100 再松手
for p in 10 15 25 35 40 45 48 50 52 55 60 65 70 80 90 100; do
  tools/.venv-hid/bin/python tools/mt2_cmd.py slow $p; sleep 1
done
tools/.venv-hid/bin/python tools/mt2_cmd.py slow release
```

### 7.4 文件索引（`verification/v03/slow/`）

- 公开数据（2 个）：`sweepL_gesture.csv`（16 步慢扫完整手势事件，位移表来源）、`user_boot_test_fwlog.txt`（用户 BOOT 实测固件日志，见 7.5）。
- 截图：`sweepL_pct000/050/100.png`（0%/50%/100% 关键帧）因含桌面与其它应用内容未随仓库公开；位移数值以 `sweepL_gesture.csv` 与 7.2 的位移表为准。
- 其余阈值细扫、长保持等原始数据（`th*`、`t2_*`、`rt_*`、`longhold_*` 等）仅留在本地。
- 固件：`firmware/esp32s3_touch_probe/main/touch_probe_main.c`（`slow_*` 系列函数、`handle_host_cmd`、`SLOW_BOOT_STEPS`）；命令工具 `tools/mt2_cmd.py`（`slow` 子命令）。
- 说明：日志缓冲 `s_log` 是 8192 字节线性缓冲，写满后不再记录（`dbg` 里 `s_log_len + n + 1 < LOG_CAP`），长时间反复测试后需 `mt2_cmd.py reboot` 清空；新的 `dbg` 行在写满后不会出现。

### 7.5 用户实测确认（2026-12-16 00:19）

用户亲自按 BOOT 完成两整轮慢速三指横滑（日志存档 `slow/user_boot_test_fwlog.txt`）：

- 第 1 轮 BOOT #1–#13（146.6s→152.4s，dir=L）：10%→100%，`SLOW end (complete) pct=100 dir=L next=R`，主桌面 → 右侧空间。
- 第 2 轮 BOOT #14–#26（153.3s→158.5s，dir=R）：10%→100%，`SLOW end (complete) pct=100 dir=R next=L`，切回主桌面。
- 用户反馈：“我测试了，没问题。” 两轮均按 13 步完成切换，没有出现“走到一半卡住 / 不切换”。V0.3b 横向慢速三指分段实测通过。

---

## 8. V0.3c 慢速三指上滑（调度中心，2026-12-16 00:19–00:31，当前固件）

用户澄清其最初说的“三指上滑”是指**在触控板上往上推、调出调度中心（Mission Control）**的纵向三指手势；同时确认 V0.3b 的横向慢速三指分段实测没问题。V0.3 时期的纵向手势是四指的（旧 gesture 4/6），这里按三指重做并接入同一套慢速分段机制：三指从下往上分段推进、每步保持不抬起，逐步把调度中心“拉出来”，100% 松手后停留。

### 8.1 固件与命令改动

- `slow_swipe_t` 增加 `axis`（0=横向切空间，1=纵向）；纵向行程 `Y0=-1600 → Y1=+1300`（三指 x=-1200/0/+1200 固定）；`dir=+1` 为从下往上（日志 `axis=V dir=U`）。先试过 `-1200→+900`（100% 时 |f135| 仅 0.64），加宽到 `-1600→+1300` 后 100% 时 |f135|≈0.89–0.92，进度映射与横向接近。
- BOOT 轴模式 `s_slow_mode`：0=side（横向，默认），1=up（纵向三指上滑）；主机命令 Feature `0xE1` mode=5 `[0xE1,0x05,mode]` 切换，日志 `REQ slowmode=…`；**up 模式完成一轮后自动回到 side**（`SLOW end … mode=side next=L`）。
- `mt2_cmd.py slow <pct> up|down`（dir=3/4，直接指定纵向，无需切模式）；`mt2_cmd.py slowmode up|side`；其余命令不变（`slow <pct>` 省略方向时沿 BOOT 模式）。`slow reset` 任意进度可原地抬手取消；20s 无推进自动取消；保持帧、0.12s 自动松手逻辑与横向相同。

用法：

```bash
PY=tools/.venv-hid/bin/python
# 方式 A：BOOT 键（与横向同样的 13 步：10/15/25/35/40/45/50/55/60/70/80/90/100%）
$PY tools/mt2_cmd.py slowmode up      # 切到纵向三指上滑模式（一轮后自动回 side）
# 然后每按一次 BOOT 走一格，第 13 次到 100% 自动松手 -> 调度中心打开并停留；按实体键盘 Esc 关闭
# 方式 B：主机直接分段（任意百分比）
$PY tools/mt2_cmd.py slow 10 up; $PY tools/mt2_cmd.py slow 25 up; $PY tools/mt2_cmd.py slow 50 up; \
$PY tools/mt2_cmd.py slow 100 up; $PY tools/mt2_cmd.py slow release
$PY tools/mt2_cmd.py slow reset       # 中途取消
$PY tools/mt2_cmd.py slowmode side    # 手动切回横向
```

### 8.2 实测（`verification/v03/slowup/`，屏幕 1920×1080）

1. **8 步慢速上滑（r2）**：`slow 10→15→25→35→50→65→80→100`（当时每步截图并测亮度；数据 `r2_gesture.csv`）。屏幕亮度（0–255，水平均值；窗口越缩、深色桌面占比越大，亮度越低）随进度单调下降：

   | 进度% | 0 | 10 | 15 | 25 | 35 | 50 | 65 | 80 | 100 |
   |---|---|---|---|---|---|---|---|---|---|
   | 亮度 | 172.2 | 167.1 | 162.5 | 153.1 | 144.5 | 131.7 | 119.8 | 109.9 | 98.7 |

   截图可见：10–25% 窗口开始缩小、35–65% 窗口向四周散开露出桌面、80–100% 调度中心布局完成（顶部出现空间缩略图）。手势事件 `f110=23`（与横向三指同一类 swipe），phase 1→2→4；系统进度 `f135` 为负值（向上为负），|f135| 随进度增长：10%≈0.05、25%≈0.19、50%≈0.42、65%≈0.56、80%≈0.70、100%≈0.89（即 |f135| ≈ 0.0089×pct）。

2. **BOOT 同等 13 步流程（r4，主机模拟）**：`slowmode up` 后按表 10/15/25/35/40/45/50/55/60/70/80/90/100% 推进（每步停 0.45s），到 100% 停 0.16s 后释放，全程 8.5s；手势 phase 1→2→4；释放后 2.4s 截图显示调度中心停留（亮度 91.9；数据 `r4_gesture.csv`，仅留在本地），固件日志 `SLOW end (release) pct=100 axis=V dir=U mode=side next=L`（自动回 side）。
3. **松手阈值**（单步从 0 推到 pct 后保持 1.5s 释放，`th_*`）：

   | 进度% | 50 | 55 | 58 | 60 | 65 | 80 | 100(t3) |
   |---|---|---|---|---|---|---|---|
   | 最大 \|f135\| | 0.4368 | 0.4896 | 0.5160 | 0.5345 | 0.5774 | 0.7318 | 0.9233 |
   | phase | 8 取消 | 8 取消 | 4 完成 | 4（但未打开，见下） | 4 完成 | 4 完成 | 4 完成 |

   阈值仍为 |f135|≈0.5，对应本固件约 56–58% 行程：≤55% 松手调度中心回弹消失，≥58% 松手打开并停留。**60% 那次 phase=4 但画面未打开**——横向第 7 节记录的“偶发 phase 4 未切换”在纵向同样出现，进一步说明与轴无关。
4. **停留与保持**：100% 停 1.5s 再释放（`t3_*`）→ 调度中心停留（事件见 `t3_gesture.csv`，仅留在本地）。另：一次 100% 停约 12s 再释放（`r2`）时最终画面已回到桌面，无法区分是保持期间系统自动退出还是释放时取消；BOOT 流程在 100% 后仅 0.12s 即自动松手、无此问题，主机测试建议到 100% 后尽快 `release`。
5. **关闭**：合成 Esc 与实体键盘 Esc 均可退出调度中心，退出后回到原空间/桌面。
6. **“三指上滑 = 窗口总览”与 macOS 版本、BOOT 复测注意**（2026-12-16 00:38）：
   - 用户记忆里“2017 MacBook 三指上滑出现窗口总览、可选窗口”的画面就是**调度中心（Mission Control）**（所有窗口铺开 + 顶部空间缩略图，可点选窗口；区别于只铺开当前 App 窗口的 App Exposé，后者是向下轻扫）。
   - 手势手指数随版本/设置不同：OS X Lion（10.7）默认三指上滑打开调度中心，之后 Apple 在新版 macOS 把默认示例改为四指（当前 Apple 支持页写“四指向上轻扫”，脚注注明部分 macOS 版本为三指）；可在 `系统设置 → 触控板 → 更多手势 → 调度中心` 选三指/四指/关闭；开启“三指拖移”（辅助功能 → 指针控制 → 触控板选项）时系统也会把它让给四指。**本机 macOS 27.2.1 实测三指上滑仍可调出调度中心**（`slowmode up` 的 100% 流程），固件无需改手势。
   - 复测注意：`reboot` 会把固件 `s_slow_mode` 复位为 `side`（横向）；复测纵向三指上滑前先执行 `mt2_cmd.py slowmode up`。日志缓冲写满后（8192 字节）新日志不再落盘，需 `reboot` 清空。

### 8.3 文件索引（`verification/v03/slowup/`）

- `user_boot_test_fwlog.txt`：用户亲自按 BOOT 两轮横向慢滑的完整固件日志（第 7.5 节）；`fwlog_all.txt`：纵向测试阶段完整固件日志。
- 公开数据（2 个）：`r2_gesture.csv`（最终行程 8 步慢扫的手势事件，亮度与 |f135| 表来源）、`probe_gesture.csv`（旧行程，已弃用）。
- 截图：`r2_p000/050/100.png` 因含桌面与其它应用内容未随仓库公开。
- 其余测试数据（`r4_*`、`t3_*`、`th_*` 等）仅留在本地。
- 固件沿革：V0.3b 横向 → V0.3c 加入纵向；当前源码见 `firmware/esp32s3_touch_probe/main/touch_probe_main.c`，命令工具 `tools/mt2_cmd.py`（`slowmode` 与 `slow ... up|down`）。

---

## 9. V0.3d BOOT 长按连续慢滑（2026-12-16 00:44–00:57，当前固件）

用户反馈 V0.3c 的 13 步分段“感觉没啥问题”，要求做一个更连贯的：**长按 BOOT 持续增加，松手直接抬手离开触摸板**（用户明确选择“松手=直接抬手结束”，速度选“中速 ~8 秒到 100%”）。BOOT 行为由 13 步分段改为**长按连续慢滑**；主机 `slow <pct>` 分段保持接口保留（精确停在任意百分比用）。

### 9.1 固件与命令改动

- BOOT 按下沿调用 `slow_cont_start()`：落指 2 帧 START → ACTIVE，从 0% 开始；按住期间 `probe_task` 每轮（~10ms）调 `slow_cont_tick()`，按经过时间线性计算 `pos = from + (to-from)*elapsed/8000`、`pct = elapsed*100/8000`，每帧带真实 dt 时间戳（纵向约 3–4 单位/10ms，~100Hz 平滑推进），25/50/75% 打里程碑日志 `SLOW cont N% pos=…`。
- 到 100%（elapsed ≥ 8000ms）：终点再发 12 帧（~120ms）→ `slow_end("complete", true)` 自动抬手；纵向完成后 `s_slow_mode` 自动回 side（横向 `next_dir` 不变）。
- 中途松开 BOOT（下降沿）：`slow_cont_end()` 立即抬手（虚拟三指离开触摸板），系统按阈值判定；`pct >= SLOW_COMMIT_PCT_V(58)`（纵向）/ `SLOW_COMMIT_PCT_H(62)`（横向）视为完成 → 纵向切回 side、横向翻转 `next_dir`；否则 flip=false：纵向留在 up 模式可立即再长按重试，横向方向不变。日志 `SLOW cont lift pct=… need=…%`、`SLOW end (lift) …`。
- 删除旧 13 步 `slow_boot_step` / `SLOW_BOOT_STEPS` / `s_slow_boot_idx`。
- 新增主机模拟长按 Feature `0xE1` mode=6：`[0xE1,0x06,1]` 按下 / `[0xE1,0x06,0]` 松开，与实体 BOOT 走同一 `slow_cont_start/tick/end` 路径；`mt2_cmd.py hold <ms|press|release>`（`hold 6000` = 按住 6s 后松开，≈75%）。上电提示改为 `SLOW-CONT firmware ready: hold BOOT=continuous slow swipe 0-100% in 8000ms, release=lift; host 'mt2_cmd.py hold <ms>'`。

### 9.2 实测（`verification/v03/cont/`，主机 `hold` 同一路径，屏幕 1920×1080）

| 测试 | 模式/方向 | 按住 | 松手 pct | 手势事件 | 结果 |
|---|---|---|---|---|---|
| c1 | V/U（up） | 2600ms | 32% | f110=23，phase 1→2→8，\|f135\|max=0.2541 | 回弹取消，留在主桌面；日志 `mode=up next=U`（留在 up 可重试） |
| c2 | V/U（up） | 5000ms | 62% | phase 1→2→4，\|f135\|max=0.5415 | 打开调度中心并停留；日志 `mode=side next=L` |
| c3 | V/U（up） | 8600ms | 100% 自动完成 | phase 1→2→4，\|f135\|max=0.9102 | 25/50/75/100% 出现在按住后 2.0/4.0/6.0/8.1s；100% 后 120ms 自动抬手，调度中心停留 |
| c4a | H/L（side） | 3000ms | 37% | phase 1→2→8，\|f135\|max=0.2672 | 空间预览回弹，方向仍 L |
| c4b | H/L（side） | 7000ms | 87% | phase 1→2→4，\|f135\|max=0.7072 | 切到右侧全屏空间，next=R |
| c4c | H/R（side） | 7000ms | 87% | phase 1→2→4，\|f135\|max=-0.7054 | 切回主桌面，next=L |

- 进度与时间线性：c2 5000ms→62%；c3 里程碑 2.0/4.0/6.0/8.1s 对应 25/50/75/100%；c4b/c4c 7000ms→87%。
- 阈值沿用第 7/8 节（|f135|≈0.5）：纵向 ≥58% 打开、<58% 回弹（c1 32% / c2 62%）；横向 ≥62% 切换、<62% 回弹（c4a 37% / c4b、c4c 87%）。
- 手势连续：按住期间持续 phase 1→2（~100Hz 中间帧），松手一次 phase 8（取消）或 phase 4（完成），无中途掉手势；当时截帧可见 33% 左右窗口缩小、四周露出桌面，62% 为完整调度中心（窗口铺开 + 顶部空间缩略图）。
- 存档：每组测试的命令输出 `c*_cmd.txt` 与手势事件 `c*_gesture.csv` 均已公开（共 12 个文件，见 9.3）。

### 9.3 文件索引与固件状态

- `verification/v03/cont/`：6 组测试（c1、c2、c3、c4a、c4b、c4c），每组 `c*_cmd.txt`（触发命令输出）+ `c*_gesture.csv`（手势事件）。
- 截图：`c1_late.png`、`c2_after.png`、`c4b_after.png`、`c4c_after.png` 4 张关键帧因含桌面与其它应用内容未随仓库公开。
- 固件：`firmware/esp32s3_touch_probe/main/touch_probe_main.c`（`slow_cont_start/tick/end`、`SLOW_CONT_TOTAL_MS=8000`、`SLOW_COMMIT_PCT_V/H=58/62`）；工具 `tools/mt2_cmd.py hold`。

### 9.4 用户验收（2026-12-16 00:58）

用户亲自长按 BOOT 复测后反馈“我感觉没啥问题了”。设备日志（`tools/mt2_log.py` 00:58 读取）：

- BOOT #1 纵向 U 长按至 100% 自动完成 → 调度中心打开并停留，`mode=side next=L`（自动回横向）；
- BOOT #2/#3/#4 横向 L 短按 2%/19%/19% 松手 → 均回弹，未切空间，方向仍 L；
- BOOT #5 横向 L 86% 松手 → 切到右侧全屏空间，`next=R`；
- BOOT #6 横向 R 23% 松手 → 回弹，方向仍 R；
- BOOT #7 横向 R 100% 自动完成 → 回到主桌面，`next=L`。

## 10. V0.3 阶段验收结论与下一步（2026-12-16 00:58）

- **V0.3 全部通过**：V0.2（光标移动/滚动/左键点击）+ V0.3a（双指捏合放大缩小、三指横滑、四指上滑半程预览/满程调度中心）+ V0.3b/c（分段慢滑，用户亲测通过）+ V0.3d（BOOT 长按连续慢滑，用户亲测通过）。
- **ESP32 输出侧跑通**：ESP32-S3-N16R8 原生 USB 枚举为 05AC:0265，macOS `AppleMultitouchTrackpadHIDEventDriver` 接管，合成触摸帧被解析为真实光标/滚动/点击/多指手势；主机 Feature 0xE1 命令、免按键烧录（~5s）均可用。当前固件所有输入为内部合成，**尚未接真实传感器**。
- **下一步（等配件到货）**：① 真实触控传感器驱动（原始帧读出 → 坐标/压力映射 → 喂给现有 `gfinger`/HID 上报管线，USB 层不改）；② Force click 压感 + Actuator 0x53 反馈；③ 双指旋转、三指拖移、滚动惯性等增强；④ 可选：定位“phase 4 偶发未切换”。

## 11. 代码清理与固件定稿（2026-12-16 01:16）

- **代码**：`firmware/esp32s3_touch_probe/main/touch_probe_main.c` 由 1279 行减到 1000 行，删除未使用的旧 V0.2 实验代码——单指 21 字节报告路径（`put_touch_attr/put_touch/build_report1`、`run_swipe1_ex/run_swipe1/run_swipe1_drag`、`run_interleave`）、鼠标兼容/相对位移实验（`run_click`、`run_hdrmouse8`、`run_hdrmouse`、`run_mouse_fallback`）、30 字节模板滚动路径（`patch_tpl_y`、`run_scroll2_ex/run_scroll2`、`TPL_NONE/APPROACH/TOUCH/RELEASE`、`TPL_TOUCH_BT2`、`ATTR_*`）；仅保留空闲心跳用的 `TPL_GONE`（`send_gone_frame()`）。头注释与启动日志更新为 V0.3d，`auto_done` 改名 `ready_logged`。
- **编译**：干净配置 `idf.py build` **0 警告 0 错误**，bin 208,000 字节（0x32c80）；设备重启后仍枚举为 05AC:0265，启动日志 `SLOW-CONT firmware ready`；主机命令冒烟 `mt2_cmd.py gesture 3` 正常（日志 `REQ gesture #3 start/done`，功能不变）。
