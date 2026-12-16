// V0.3 验证用：监听屏幕窗口列表变化（Mission Control/切换空间/应用切换都会改变可见窗口集合）
// 编译: swiftc -O window_watch.swift -o window_watch
// 用法: ./window_watch <输出csv> [秒数，默认600]
// 输出: 首行 "START t0=<epoch秒>"；每 0.2s 采样一次，窗口集合发生变化时写一行 "相对秒,SIG,n=<窗口数>,<各窗口 owner|name|layer 的摘要>"
//      另每 1s 写一行 "TICK,相对秒,front=<前台进程名>" 以便对齐时间
import AppKit
import CoreGraphics
import Foundation

let args = CommandLine.arguments
let outPath = args.count > 1 ? args[1] : "/tmp/window.csv"
let seconds = args.count > 2 ? (Double(args[2]) ?? 600) : 600

FileManager.default.createFile(atPath: outPath, contents: nil)
guard let fh = FileHandle(forWritingAtPath: outPath) else { exit(2) }

let t0 = Date()
fh.write(String(format: "START t0=%.3f\n", t0.timeIntervalSince1970).data(using: .utf8)!)

func sig() -> (Int, String) {
    let opts: CGWindowListOption = [.optionOnScreenOnly, .excludeDesktopElements]
    guard let list = CGWindowListCopyWindowInfo(opts, kCGNullWindowID) as? [[String: Any]] else {
        return (0, "")
    }
    var parts: [String] = []
    var normal = 0
    for w in list {
        let layer = (w[kCGWindowLayer as String] as? Int) ?? 0
        let owner = (w[kCGWindowOwnerName as String] as? String) ?? "?"
        let name = (w[kCGWindowName as String] as? String) ?? ""
        let bounds = w[kCGWindowBounds as String] as? [String: Any]
        let ww = (bounds?["Width"] as? Double) ?? 0
        let hh = (bounds?["Height"] as? Double) ?? 0
        if layer == 0 { normal += 1 }
        // 只记录正常窗口层和 Dock/WindowServer 的非零层窗口（Mission Control 等由 Dock 绘制）
        if layer == 0 || owner == "Dock" || owner == "Window Server" || owner == "WindowServer" {
            parts.append("\(owner)|\(name)|L\(layer)|\(Int(ww))x\(Int(hh))")
        }
    }
    return (normal, parts.joined(separator: ";"))
}

var lastSig = ""
var lastTick = Date.distantPast
let deadline = Date().addingTimeInterval(seconds)
var lastWrite = Date.distantPast
while Date() < deadline {
    let rel = Date().timeIntervalSince1970 - t0.timeIntervalSince1970
    let (n, s) = sig()
    if s != lastSig {
        lastSig = s
        let line = String(format: "%.3f,SIG,n=%d,%@\n", rel, n, s)
        fh.write(line.data(using: .utf8)!)
        lastWrite = Date()
    }
    if Date().timeIntervalSince(lastTick) >= 1.0 {
        lastTick = Date()
        let front = NSWorkspace.shared.frontmostApplication?.localizedName ?? "?"
        fh.write(String(format: "%.3f,TICK,front=%@\n", rel, front).data(using: .utf8)!)
        try? fh.synchronize()
    }
    Thread.sleep(forTimeInterval: 0.2)
}
try? fh.synchronize()
try? fh.close()
print(String(format: "window_watch done t0=%.3f", t0.timeIntervalSince1970))
