#!/bin/bash
# 免按键更新 ESP32-S3 固件：Mac 端一条命令完成 重启进下载模式 -> 烧录 -> 回到应用。
#   1) 通过 HID Feature 0xE1 让正在跑的固件重启进 ROM 下载模式（/dev/cu.usbmodem* 出现）
#   2) esptool 烧录 build/ 下最新固件，结束后 --after watchdog-reset 让芯片复位回应用
#   3) 等 "Magic Trackpad" 重新出现在 USB 上
# 前提：固件是 2026-12-15 22:57 之后带 0xE1 命令的版本（只需手动进一次下载模式刷上它）。
# 用法: tools/mt2_update.sh   （先 idf.py build，再跑本脚本）
set -u
WS="$(cd "$(dirname "$0")/.." && pwd)"
PY_HID="$WS/tools/.venv-hid/bin/python"
PY_IDF="$HOME/.espressif/python_env/idf6.1_py3.13_env/bin/python"
FW="$WS/firmware/esp32s3_touch_probe"
BUILD="$FW/build"
LOG="$WS/verification/v02/update.log"
: > "$LOG"

say() { echo "[$(date +%T)] $*" | tee -a "$LOG"; }

port_now() { ls /dev/cu.usbmodem* 2>/dev/null | head -1; }
is_trackpad() {
  ioreg -p IOUSB -l -w 0 2>/dev/null | grep -q '"USB Product Name" = "Magic Trackpad"'
}

# 1) 如果已经在下载模式就直接烧；否则发命令让固件重启进下载模式
PORT="$(port_now)"
if [ -z "$PORT" ]; then
  say "发送 HID 命令: 重启进下载模式"
  "$PY_HID" "$WS/tools/mt2_cmd.py" dl >> "$LOG" 2>&1 || { say "mt2_cmd 失败，设备不在线？"; exit 1; }
  for i in $(seq 1 60); do
    PORT="$(port_now)"
    [ -n "$PORT" ] && break
    sleep 0.25
  done
fi
if [ -z "$PORT" ]; then say "超时: 没等到下载模式串口"; exit 2; fi
say "下载模式串口: $PORT"

# 等端口稳定 1 秒
sleep 1
PORT="$(port_now)"; [ -z "$PORT" ] && { say "串口消失"; exit 2; }

# 2) 烧录（结束后 watchdog-reset 复位回应用）
cd "$BUILD" || exit 3
say "开始烧录 esp32s3_touch_probe.bin ($(stat -f %z esp32s3_touch_probe.bin) 字节)"
"$PY_IDF" -m esptool --chip esp32s3 -b 460800 --before default-reset --after watchdog-reset \
  write-flash --flash-mode dio --flash-size 16MB --flash-freq 80m \
  0x0 bootloader/bootloader.bin 0x8000 partition_table/partition-table.bin 0x10000 esp32s3_touch_probe.bin >> "$LOG" 2>&1
RC=$?
if [ $RC -ne 0 ]; then say "烧录失败 rc=$RC（详见 $LOG）"; exit 3; fi
say "烧录完成，等待设备重新枚举为 Magic Trackpad…"

# 3) 等应用重新出现
OK=0
for i in $(seq 1 80); do
  if is_trackpad; then OK=1; break; fi
  sleep 0.25
done
if [ $OK -eq 1 ]; then
  say "设备已回到应用模式（Magic Trackpad）"
else
  say "警告: 20 秒内没看到 Magic Trackpad（可能还停在下载模式: $(port_now)）"
  exit 4
fi
