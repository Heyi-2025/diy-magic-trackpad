# 验证数据总索引（`verification/`）

各阶段的验证记录、复现命令、原始数据快照都放在这里。每份子目录的 `README.md` 是主文档，数据文件与它放在一起。

| 目录 | 阶段 | 结论 | 主文档 | 内容 |
|---|---|---|---|---|
| [`v01/`](v01/README.md) | V0.1 基础 USB HID 探测 | ✅ 通过 | [v01/README.md](v01/README.md) | 键盘 `a` + 鼠标方形轨迹；按 BOOT / 重插两轮；`cursor_watch`、`key_probe` 采集的原始 log / csv |
| [`v02/`](v02/README.md) | V0.2 Magic Trackpad 2 伪装与原生驱动接管 | ✅ 通过 | [v02/README.md](v02/README.md) | `05AC:0265` 枚举、Feature `0x01` 握手修复、光标 / 滚动 / 左键三类事件实测；`fw10`–`fw12` 数据与 `poll_log6/7/8` |
| [`v03/`](v03/README.md) | V0.3 多指手势（a 合成手势 / b 横向慢滑 / c 纵向慢滑 / d 长按连续慢滑） | ✅ 通过 | [v03/README.md](v03/README.md) | 11 节完整记录：固件行为、受控实测、复现命令、文件索引；`host/`、`slow/`、`slowup/`、`cont/` 四组数据 |
| `v03/host/` | V0.3a 6 个合成手势（主机 `gesture N`） | ✅ | [v03/README.md 第 1–6 节](v03/README.md) | `g1`–`g6` 的 `gesture.csv` / `window.csv` / `cmd.txt` / `trigger_t.txt`（24 个）+ 3 张 Safari 缩放截图 |
| `v03/slow/` | V0.3b 分段慢速三指横滑 | ✅ | [v03/README.md 第 7 节](v03/README.md) | `sweepL_gesture.csv`（16 步慢扫）、`user_boot_test_fwlog.txt`（用户 BOOT 实测日志） |
| `v03/slowup/` | V0.3c 纵向慢速三指上滑（调度中心） | ✅ | [v03/README.md 第 8 节](v03/README.md) | `r2_gesture.csv`（8 步慢扫）、`probe_gesture.csv`（旧行程）、`fwlog_all.txt`、`user_boot_test_fwlog.txt` |
| `v03/cont/` | V0.3d BOOT 长按连续慢滑 | ✅ | [v03/README.md 第 9–11 节](v03/README.md) | c1 / c2 / c3 / c4a / c4b / c4c 六组测试的 `c*_cmd.txt` + `c*_gesture.csv`（12 个） |

## 数据约定

- **只公开精选、可复核的原始数据**：手势事件（CGEvent 字段转 CSV）、固件日志、命令输出、少量文字记录。构建产物（`*.bin` / `*.elf` / `build/`）、虚拟环境、完整 USB 描述符转储不在此仓库。
- **截图**：默认不公开整屏截图（含桌面、其它应用窗口与个人信息）。`v03/host/` 的 3 张 Safari 缩放截图已裁到浏览器窗口区域；其余阶段的关键帧（慢滑位移 / 调度中心 / 切空间）留在本地，相关结论以 CSV、日志与各 README 中的数值表为准。
- **脱敏**：窗口名中的个人应用统一记为 `WorkApp`；本机绝对路径改为仓库相对路径。
- **时间基准**：CSV 首行 `START t0=<epoch 秒>` 或相对秒；固件日志里的 `[毫秒]` 为固件启动后的毫秒数。

## 字段速查（`v03/` 手势事件 CSV）

| 字段 | 含义 |
|---|---|
| `t` | CGEvent type：`29` / `30` 为 gesture 类事件 |
| `f110` | 手势类型：`8` = 缩放（magnify），`23` = 多指轻扫（swipe，含调度中心手势） |
| `f132` | phase：`1` 开始，`2` 进行中，`4` 完成，`8` 取消 |
| `f135` | float32，系统内部手势进度（带方向正负；横向 / 向上为负或正见各节记录） |
| `f115` | float32，缩放增量（仅缩放手势） |

关键数值与阶段结论汇总见 [`docs/04-验证总结.md`](../docs/04-验证总结.md)。
