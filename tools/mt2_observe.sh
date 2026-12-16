#!/bin/zsh
# 采集 macOS 侧 USB/HID/触控服务快照，用于 V0.2 前后对照。
# 用法: tools/mt2_observe.sh <输出目录> [标签]
set -u
OUT="${1:?用法: mt2_observe.sh <输出目录> [标签]}"
TAG="${2:-snap}"
mkdir -p "$OUT"
P="$OUT/${TAG}"

{
  echo "== date =="; date "+%Y-%m-%d %H:%M:%S %Z"
  echo; echo "== sw_vers =="; sw_vers
  echo; echo "== hw.model =="; sysctl -n hw.model
} > "${P}_env.txt" 2>&1

# 1) USB 树（完整，后续可 grep）
ioreg -p IOUSB -l -w 0 > "${P}_usb_tree.txt" 2>&1

# 2) 只看我们关心的设备条目
{
  echo "== IOUSB 设备列表 =="
  ioreg -p IOUSB -l -w 0 | grep -E '^\+-o |^  \+-o |"USB Product Name"|"USB Vendor Name"|"idVendor"|"idProduct"|"USB Serial Number"|"bcdDevice"' | head -120
} > "${P}_usb_summary.txt" 2>&1

# 3) hidutil 列表
hidutil list > "${P}_hidutil.txt" 2>&1

# 4) 触控/执行器相关服务
{
  echo "== AppleMultitouchTrackpadHIDEventDriver =="
  ioreg -r -c AppleMultitouchTrackpadHIDEventDriver -w 0 2>&1 | head -80
  echo; echo "== IOHIDEventDriver =="
  ioreg -r -c IOHIDEventDriver -w 0 2>&1 | grep -E '^\+-o |"Product"|"Transport"|"VendorID"|"ProductID"|"PrimaryUsagePage"|"PrimaryUsage"' | head -60
  echo; echo "== 含 Multitouch/Actuator/Trackpad 的类实例计数 =="
  for c in AppleMultitouchTrackpadHIDEventDriver AppleMultitouchDevice AppleActuatorHIDEventDriver AppleUSBMultitouchDriver IOHIDDevice AppleUserHIDEventDriver; do
    n=$(ioreg -r -c "$c" -w 0 2>/dev/null | grep -c '^\+-o ')
    echo "$c: $n"
  done
  echo; echo "== AppleMultitouch* 名称出现处（去重前 40 行）=="
  ioreg -l -w 0 2>/dev/null | grep -iE 'AppleMultitouch|AppleActuator|Magic Trackpad|ESP32S3MT2' | sort -u | head -40
} > "${P}_multitouch.txt" 2>&1

# 5) 系统报告里的 USB
system_profiler SPUSBDataType > "${P}_spusb.txt" 2>&1

# 6) 当前系统设置里的触控板偏好（对照用）
{
  echo "== defaults com.apple.AppleMultitouchTrackpad =="
  defaults read com.apple.AppleMultitouchTrackpad 2>&1 | head -40
  echo; echo "== defaults com.apple.driver.AppleBluetoothMultitouch.trackpad =="
  defaults read com.apple.driver.AppleBluetoothMultitouch.trackpad 2>&1 | head -30
} > "${P}_prefs.txt" 2>&1

echo "已写入快照: ${P}_*.txt"
