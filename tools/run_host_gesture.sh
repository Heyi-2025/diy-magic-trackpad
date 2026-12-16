#!/bin/bash
# V0.3 受控单手势采集：主机命令触发第 N 个手势(1..6)，同时记录
#   手势事件(tools/gesture_watch) + 窗口几何变化(tools/window_watch) + 高频截图(screencapture)
# 用法: tools/run_host_gesture.sh N
# 输出: verification/v03/host/gN_gesture.csv / gN_window.csv / gN_cmd.txt / gN_trigger_t.txt / gN_01..12.png
# 注意: 双指缩放作用于"光标所在窗口"，测放大/缩小前先用光标工具把光标移进支持捏合的窗口（如 Safari）。
N="$1"
if ! [[ "$N" =~ ^[1-6]$ ]]; then
  echo "用法: $0 N   (N=1..6)"
  exit 2
fi
WS="$(cd "$(dirname "$0")/.." && pwd)"
V="$WS/verification/v03/host"
mkdir -p "$V"
TAG="g$N"
rm -f "$V/${TAG}_"*.png "$V/${TAG}_gesture.csv" "$V/${TAG}_window.csv"
"$WS/tools/gesture_watch" "$V/${TAG}_gesture.csv" 4 >/dev/null 2>&1 &
P1=$!
"$WS/tools/window_watch" "$V/${TAG}_window.csv" 4 >/dev/null 2>&1 &
P2=$!
( for i in $(seq 1 12); do screencapture -x "$V/${TAG}_$(printf %02d "$i").png" 2>/dev/null; sleep 0.28; done ) &
P3=$!
sleep 0.7
date +%s.%N > "$V/${TAG}_trigger_t.txt"
"$WS/tools/.venv-hid/bin/python" "$WS/tools/mt2_cmd.py" gesture "$N" > "$V/${TAG}_cmd.txt" 2>&1
date +%s.%N >> "$V/${TAG}_trigger_t.txt"
wait $P1 $P2 $P3
echo "gesture $N capture done"
