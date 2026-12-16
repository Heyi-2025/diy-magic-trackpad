#!/usr/bin/env python3
"""读取 ESP32-S3 MT2 模拟固件的调试日志（HID Feature 0xEE / 0xEF）。

用法: tools/.venv-hid/bin/python tools/mt2_log.py [vid_hex] [pid_hex]
默认搜索 VID=0x05ac PID=0x0265（Apple Magic Trackpad 2 身份）。
固件端协议：
  SET Feature 0xEF: 2 字节小端偏移
  GET Feature 0xEE: 从该偏移返回最多 60 字节日志（不足补 0）
"""
import sys
import hid

VID = int(sys.argv[1], 16) if len(sys.argv) > 1 else 0x05AC
PID = int(sys.argv[2], 16) if len(sys.argv) > 2 else 0x0265

cands = [d for d in hid.enumerate() if d["vendor_id"] == VID and d["product_id"] == PID]
paths = []
for d in cands:
    # 2026-12-15: 接口0被 AppleMultitouch 驱动独占、hidapi 无法打开，
    # 固件已把日志通道 0xEE/0xEF 镜像到接口1（Actuator，未声明 Feature ID 亦可透传）。
    if d.get("interface_number") == 1 and d["path"] not in paths:
        paths.append(d["path"])
if not paths:
    print(f"未找到 VID={VID:04x} PID={PID:04x} 的设备；当前 HID 列表:")
    for d in hid.enumerate():
        print(
            f"  {d['vendor_id']:04x}:{d['product_id']:04x} usage_page={d.get('usage_page')} "
            f"usage={d.get('usage')} if={d.get('interface_number')} path={d['path']}"
        )
    sys.exit(1)

print(f"候选接口路径: {len(paths)} 个，尝试读取日志…")
dev = hid.device()
opened = None
for p in paths:
    try:
        dev.open_path(p)
        opened = p
        break
    except Exception as e:  # noqa
        print("  open 失败:", p, e)
if opened is None:
    print("无法打开设备（权限？）")
    sys.exit(1)

out = bytearray()
for off in range(0, 8192, 60):
    try:
        setup = [0xEF, off & 0xFF, (off >> 8) & 0xFF]
        if dev.send_feature_report(setup) < 0:
            print(f"send_feature_report 0xEF 失败 @ {off}")
            break
        chunk = dev.get_feature_report(0xEE, 61)
    except Exception as e:  # noqa
        print(f"feature 读取失败 @ {off}: {e}")
        break
    if not chunk:
        break
    if chunk[0] == 0xEE:
        chunk = chunk[1:]
    # 固件返回 60 字节（不足补 0）
    if len(chunk) > 60:
        chunk = chunk[:60]
    stripped = bytes(chunk).rstrip(b"\x00")
    if not stripped:
        break
    out.extend(stripped)

text = out.decode("ascii", errors="replace")
if len(out) == 0:
    print("日志为空（设备可能还没收到 Feature 0xEE 能力或固件未运行）")
else:
    print(f"--- 固件日志 {len(out)} 字节 ---")
    sys.stdout.write(text)
    if not text.endswith("\n"):
        print()
