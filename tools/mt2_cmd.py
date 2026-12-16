#!/usr/bin/env python3
"""向 ESP32-S3 MT2 模拟固件发送主机命令（HID Feature 0xE1）。

用法:
  tools/.venv-hid/bin/python tools/mt2_cmd.py dl|reboot|gesture N

  dl        -> 固件把 RTC_CNTL_FORCE_DOWNLOAD_BOOT 置位并重启，进入 ROM 下载模式
               （此时 /dev/cu.usbmodem* 出现，可被 esptool 烧录）
  reboot    -> 固件普通重启（esp_restart）
  gesture N -> 主机直接触发第 N 个手势(1..6)，无需按 BOOT：
               1 双指张开/放大  2 双指捏合/缩小  3 三指横滑半途折返
               4 四指上滑半途折返(调度中心预览)  5 三指横滑满程  6 四指上滑满程(打开调度中心)

原理：接口0被 AppleMultitouch 驱动独占无法打开，命令走接口1（Actuator），
固件在接口1的 set_report 回调里透传处理（与日志通道 0xEE/0xEF 同一路子）。
"""
import sys
import hid

VID, PID = 0x05AC, 0x0265
CMD = {"dl": 1, "reboot": 2}
USAGE = "用法: mt2_cmd.py dl|reboot|gesture N"

if len(sys.argv) < 2:
    print(USAGE)
    sys.exit(2)

arg = sys.argv[1]
if arg == "gesture":
    if len(sys.argv) < 3 or not sys.argv[2].isdigit() or not (1 <= int(sys.argv[2]) <= 6):
        print("用法: mt2_cmd.py gesture N   (N=1..6)")
        sys.exit(2)
    num = int(sys.argv[2])
    payload = [0xE1, 0x03, num]
    desc = f"gesture {num}"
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
    print(f"已发送 {desc} (if={opened.get('interface_number')}) -> {n} 字节")
finally:
    dev.close()
