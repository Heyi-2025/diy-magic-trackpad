#!/usr/bin/python3
"""V0.1 验证用：一个小窗口接收板子发来的按键（默认监听 'a'）。
用法: /usr/bin/python3 key_probe.py <事件日志> [秒数，默认600]
窗口在前台时，ESP32-S3 的 tusb_hid 示例会发送一次 'a' 键；本程序把它记进日志。
关闭窗口或超时后退出。
"""
import sys
import time
import tkinter as tk

log_path = sys.argv[1] if len(sys.argv) > 1 else "/tmp/key_events.log"
seconds = float(sys.argv[2]) if len(sys.argv) > 2 else 600.0

t0 = time.time()
log = open(log_path, "a", buffering=1)

root = tk.Tk()
root.title("V0.1 验证：请按板子上的 BOOT 键")
root.geometry("460x150+40+40")
root.configure(bg="#101418")

label = tk.Label(
    root, text="保持这个窗口在最前面\n现在按一下 ESP32-S3 板子上的 BOOT 键（GPIO0）",
    font=("PingFang SC", 18), fg="#e8eef7", bg="#101418", justify="center", wraplength=520,
)
label.pack(expand=True)

state = tk.Label(root, text="已收到按键: 0", font=("PingFang SC", 14), fg="#7fd68a", bg="#101418")
state.pack(side="bottom", pady=14)

count = {"n": 0}
seen = []


def on_key(event):
    now = time.time() - t0
    count["n"] += 1
    line = f"{now:.3f}\tKeyPress\tkeysym={event.keysym}\tchar={event.char!r}\tkeycode={event.keycode}\n"
    log.write(line)
    seen.append(event.keysym)
    state.config(text=f"已收到按键: {count['n']}  最近: {event.keysym} / {event.char!r} ({now:.1f}s)")


root.bind("<KeyPress>", on_key)
# 始终置顶（窗口需保持在前台，否则会被其它窗口遮挡）
root.attributes("-topmost", True)
root.lift()
root.update_idletasks()
root.after(100, root.lift)
root.focus_force()

start = time.time()


def tick():
    if time.time() - start > seconds:
        log.write(f"TIMEOUT after {seconds:.0f}s keys={count['n']}\n")
        root.destroy()
        return
    root.after(200, tick)


tick()
log.write(f"START {time.ctime()} window=key_probe listening={seconds:.0f}s\n")
root.mainloop()
log.write(f"END keys={count['n']}\n")
log.close()
