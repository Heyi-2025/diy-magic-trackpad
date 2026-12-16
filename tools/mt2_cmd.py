#!/usr/bin/env python3
"""向 ESP32-S3 MT2 模拟固件发送主机命令（HID Feature 0xE1）。

用法:
  tools/.venv-hid/bin/python tools/mt2_cmd.py dl|reboot|gesture N
  tools/.venv-hid/bin/python tools/mt2_cmd.py slow <pct|release|reset> [auto|right|left|up|down]
  tools/.venv-hid/bin/python tools/mt2_cmd.py slowmode <side|up>
  tools/.venv-hid/bin/python tools/mt2_cmd.py hold <ms|press|release>

  dl        -> 固件把 RTC_CNTL_FORCE_DOWNLOAD_BOOT 置位并重启，进入 ROM 下载模式
               （此时 /dev/cu.usbmodem* 出现，可被 esptool 烧录）
  reboot    -> 固件普通重启（esp_restart）
  gesture N -> 主机直接触发第 N 个手势(1..6)，无需按 BOOT：
               1 双指张开/放大  2 双指捏合/缩小  3 三指横滑半途折返
               4 四指上滑半途折返(调度中心预览)  5 三指横滑满程  6 四指上滑满程(打开调度中心)
  slow pct  -> 分段慢速三指（主机精确控制，保持不抬起）：三指平滑推进到 pct%（1..100）；
               再次调用会从当前进度继续推进。方向：
                 right/left -> 横向三指（切换空间/全屏页面）
                 up/down    -> 纵向三指（up=调度中心，down=反向）
                 省略       -> 新一段沿固件当前轴模式（默认 side=横向，方向自动交替）
               pct=0 或 reset -> 原地抬手取消；release -> 抬手结束（>=50% 视为完成）。
  slowmode  -> 切换长按 BOOT 连续慢滑的轴模式：side=横向三指切空间（默认），
               up=纵向三指上滑（调度中心）；纵向一轮完成后自动回到 side。
  hold      -> 模拟长按 BOOT 走 V0.3d 连续慢滑（与实体键同一路径，测试用）：
               hold 6000       按住 6000ms 后松开（8s=0→100%，所以 6000ms≈75%）
               hold press      按住（直到 hold release）
               hold release    松开（立即抬手，系统按阈值判定）

  典型慢速拖动序列（每步观察系统跟手位置）：
    slow 10; slow 15; slow 25; slow 35; slow 40; slow 45; slow 50; slow 55; \
    slow 60; slow 70; slow 80; slow 90; slow 100; slow release

  慢速三指上滑（调度中心，任意百分比）：
    slow 10 up; slow 25 up; slow 50 up; slow 100 up; slow release

原理：接口0被 AppleMultitouch 驱动独占无法打开，命令走接口1（Actuator），
固件在接口1的 set_report 回调里透传处理（与日志通道 0xEE/0xEF 同一路子）。
"""
import sys
import time
import hid

VID, PID = 0x05AC, 0x0265
CMD = {"dl": 1, "reboot": 2}
USAGE = "用法: mt2_cmd.py dl|reboot|gesture N|slow <pct|release|reset> [auto|right|left|up|down]|slowmode <side|up>|hold <ms|press|release>"

if len(sys.argv) < 2:
    print(USAGE)
    sys.exit(2)

arg = sys.argv[1]
hold_release_ms = None
dir_map = {"auto": 0, "right": 1, "left": 2, "up": 3, "down": 4, "r": 1, "l": 2, "u": 3, "d": 4}
if arg == "gesture":
    if len(sys.argv) < 3 or not sys.argv[2].isdigit() or not (1 <= int(sys.argv[2]) <= 6):
        print("用法: mt2_cmd.py gesture N   (N=1..6)")
        sys.exit(2)
    num = int(sys.argv[2])
    payload = [0xE1, 0x03, num]
    desc = f"gesture {num}"
elif arg == "slow":
    if len(sys.argv) < 3:
        print("用法: mt2_cmd.py slow <pct|release|reset> [auto|right|left|up|down]")
        sys.exit(2)
    tok = sys.argv[2].lower()
    dir_tok = sys.argv[3].lower() if len(sys.argv) > 3 else "auto"
    if dir_tok not in dir_map:
        print("方向只能是 right|left|up|down（或省略）")
        sys.exit(2)
    dir_v = dir_map[dir_tok]
    if tok == "release":
        pct = 101
    elif tok == "reset" or tok == "abort":
        pct = 0
    elif tok.isdigit() and 0 <= int(tok) <= 100:
        pct = int(tok)
    else:
        print("pct 必须是 0..100 的整数，或 release / reset")
        sys.exit(2)
    payload = [0xE1, 0x04, pct, dir_v]
    desc = f"slow pct={pct} dir={dir_tok}"
elif arg == "slowmode":
    if len(sys.argv) < 3 or sys.argv[2].lower() not in ("side", "up"):
        print("用法: mt2_cmd.py slowmode side|up")
        sys.exit(2)
    mode = 1 if sys.argv[2].lower() == "up" else 0
    payload = [0xE1, 0x05, mode]
    desc = f"slowmode {'up' if mode else 'side'}"
elif arg == "hold":
    if len(sys.argv) < 3:
        print("用法: mt2_cmd.py hold <ms|press|release>")
        sys.exit(2)
    tok = sys.argv[2].lower()
    if tok in ("press", "down"):
        payload = [0xE1, 0x06, 1]
        desc = "hold press"
    elif tok in ("release", "up", "lift"):
        payload = [0xE1, 0x06, 0]
        desc = "hold release"
    elif tok.isdigit() and 50 <= int(tok) <= 15000:
        hold_release_ms = int(tok)
        payload = [0xE1, 0x06, 1]
        desc = f"hold {hold_release_ms}ms"
    else:
        print("hold 参数须为 50..15000 的毫秒数，或 press / release")
        sys.exit(2)
elif arg in CMD:
    payload = [0xE1, CMD[arg]]
    desc = f"{arg} mode={CMD[arg]}"
else:
    print(USAGE)
    sys.exit(2)

cands = [d for d in hid.enumerate() if d["vendor_id"] == VID and d["product_id"] == PID]
if not cands:
    print(f"未找到 {VID:04x}:{PID:04x} 设备（固件没在跑？）")
    sys.exit(1)

# 优先接口1（Actuator），接口0 被系统驱动占用
cands.sort(key=lambda d: 0 if d.get("interface_number") == 1 else 1)
dev = hid.device()
opened = None
for d in cands:
    try:
        dev.open_path(d["path"])
        opened = d
        break
    except Exception as e:  # noqa
        print("  open 失败:", d.get("interface_number"), e)
if opened is None:
    print("无法打开任何接口")
    sys.exit(1)

try:
    n = dev.send_feature_report(payload)
    if hold_release_ms is not None:
        print(f"已发送 {desc} 按下 (if={opened.get('interface_number')})，{hold_release_ms}ms 后松开…")
        time.sleep(hold_release_ms / 1000.0)
        n2 = dev.send_feature_report([0xE1, 0x06, 0])
        print(f"已发送 hold 松开 -> {n2} 字节")
    else:
        print(f"已发送 {desc} (if={opened.get('interface_number')}) -> {n} 字节")
finally:
    dev.close()
