# tools — macOS 主机侧辅助工具

所有工具都是只读采样或本地辅助脚本，不修改系统设置。Swift 工具用系统自带编译器构建（需要 Xcode Command Line Tools）；Python 脚本需要 Python 3。

## V0.1 已加入

| 文件 | 用途 | 用法 |
|---|---|---|
| [`cursor_watch.swift`](cursor_watch.swift) | 每 8 ms 采样光标位置（CoreGraphics），只在位置变化时写一行 `相对秒,x,y`，结束附统计 | `swiftc -O cursor_watch.swift -o cursor_watch && ./cursor_watch out.csv 30` |
| [`key_probe.py`](key_probe.py) | 一个置顶的小窗口，捕获发给自己的按键事件（Tk `<KeyPress>`），写入 `相对秒  KeyPress  keysym=... char=... keycode=...` | `python3 key_probe.py out.log 120` |

`cursor_watch` 输出末尾的汇总行形如：

```
samples=… moves=… manhattan_px=… bbox=(x0,y0)-(x1,y1) duration=…s
```

## 说明

- `key_probe.py` 只监听自己的窗口（不是全局键盘监听），所以测试时窗口需要在前台。程序已设置全程置顶，并缩到 460×150 放在左上角，避免被其它窗口遮挡。
- 编译产物（如 `cursor_watch` 可执行文件）不提交到仓库，请按需本地编译。

## V0.2 / V0.3a 已加入

| 文件 | 用途 | 用法 |
|---|---|---|
| [`mt2_cmd.py`](mt2_cmd.py) | 通过 HID Feature `0xE1` 向模拟固件发命令：`dl`（重启进 ROM 下载模式）、`reboot`（普通重启）、`gesture N`（直接触发第 N 个手势，N=1..6） | `tools/.venv-hid/bin/python tools/mt2_cmd.py gesture 6` |
| [`mt2_log.py`](mt2_log.py) | 读取固件环形日志镜像（Feature `0xEE/0xEF`，8192 字节） | `tools/.venv-hid/bin/python tools/mt2_log.py` |
| [`mt2_update.sh`](mt2_update.sh) | 免按键更新：`0xE1 dl` → esptool 烧录 `esp32s3_touch_probe/build/` → 自动回应用并等 `Magic Trackpad` 重新出现 | `tools/mt2_update.sh` |
| [`mt2_observe.sh`](mt2_observe.sh) | 同时采集光标 / 滚动 / 鼠标按键三类事件到 CSV | `tools/mt2_observe.sh <输出目录> <秒>` |
| [`gesture_watch.swift`](gesture_watch.swift) | 监听 CGEvent 手势事件（type 29/30，输出 `f110`/`f132`/`f135` 等字段） | `swiftc -O gesture_watch.swift -o gesture_watch && ./gesture_watch out.csv 10` |
| [`window_watch.swift`](window_watch.swift) | 定期记录窗口几何变化（`SIG` 行），用于观察调度中心预览/打开时窗口缩放 | `swiftc -O window_watch.swift -o window_watch && ./window_watch out.csv 10` |
| [`mouse_watch.swift`](mouse_watch.swift) | 采样左键 down/up 事件（与 `cursor_watch` 配合验证点击） | `swiftc -O mouse_watch.swift -o mouse_watch && ./mouse_watch out.csv 10` |
| [`scroll_watch.swift`](scroll_watch.swift) | 采样滚动事件相位与方向 | `swiftc -O scroll_watch.swift -o scroll_watch && ./scroll_watch out.csv 10` |
| [`run_host_gesture.sh`](run_host_gesture.sh) | 触发第 N 个手势并同时采集手势事件 / 窗口几何 / 截图到 `verification/v03/host/` | `tools/run_host_gesture.sh 4` |

说明：`mt2_*` 脚本里的 Python 依赖 `hid`（示例使用仓库外的虚拟环境 `tools/.venv-hid/`，不提交）；`mt2_update.sh` 通过脚本所在位置自动定位仓库根目录。

## V0.3b–d 已加入（慢速三指）

| 文件 | 用途 | 用法 |
|---|---|---|
| [`mt2_cmd.py`](mt2_cmd.py) | 新增 `slow <pct\|release\|reset> [auto\|right\|left\|up\|down]`（分段慢滑：推进到 pct% 并保持接触，`release` 抬手、`reset` 取消）、`slowmode side\|up`（切换 BOOT 慢滑轴：横向切空间 / 纵向三指上滑打开调度中心）、`hold <ms\|press\|release>`（模拟长按 BOOT 连续慢滑：8 s 从 0 到 100%，松开立即抬手） | `tools/.venv-hid/bin/python tools/mt2_cmd.py slow 50 left`<br>`tools/.venv-hid/bin/python tools/mt2_cmd.py slowmode up`<br>`tools/.venv-hid/bin/python tools/mt2_cmd.py hold 6000` |

说明：`slow` / `slowmode` / `hold` 需要固件支持 Feature `0xE1` mode=4/5/6（V0.3b/c/d）。横向新一段默认 `L`（主桌面 → 右侧空间），完成或自动完成后交替；纵向一轮后自动回到 `side`。
