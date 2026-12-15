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

后续阶段会加入更多工具（触控板 HID 命令、手势观测、窗口几何采样等）。
