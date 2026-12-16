// V0.3 验证用：监听系统手势类事件（捏合/旋转/轻扫等，listenOnly 不拦截）
// 双层监听：CGEvent tap 抓事件类型 18/19/20/29/30/31/32/34；NSEvent 全局监视抓 magnify/rotate/swipe 数值
// 编译: swiftc -O gesture_watch.swift -o gesture_watch
// 用法: ./gesture_watch <输出csv> [秒数，默认600]
// 输出: 首行 "START t0=<epoch秒>"；之后每行 "相对秒,<记录>"，TAP 记录含 CGEvent 类型与探测到的非公开字段
import AppKit
import CoreGraphics
import Foundation

let args = CommandLine.arguments
let outPath = args.count > 1 ? args[1] : "/tmp/gesture.csv"
let seconds = args.count > 2 ? (Double(args[2]) ?? 600) : 600

FileManager.default.createFile(atPath: outPath, contents: nil)
guard let fh = FileHandle(forWritingAtPath: outPath) else { exit(2) }

let t0 = Date()
fh.write(String(format: "START t0=%.3f\n", t0.timeIntervalSince1970).data(using: .utf8)!)

// 全局变量供 C 回调闭包使用（回调不能捕获上下文）
var gT0 = t0.timeIntervalSince1970
var gFh = fh

func emit(_ s: String) {
    let line = String(format: "%.3f,%@\n", Date().timeIntervalSince1970 - gT0, s)
    gFh.write(line.data(using: .utf8)!)
}

let gestureTypes: [UInt32] = [18, 19, 20, 29, 30, 31, 32, 34]
var maskBits: UInt64 = 0
for t in gestureTypes { maskBits |= (UInt64(1) << UInt64(t)) }

let tap = CGEvent.tapCreate(tap: .cgSessionEventTap, place: .headInsertEventTap,
                            options: .listenOnly, eventsOfInterest: CGEventMask(maskBits),
                            callback: { _, type, event, _ in
    let raw = type.rawValue
    let loc = event.location
    var extra = ""
    // 探测手势事件里可能携带数值的非公开字段（110..150 范围内非零值）
    for f in 110...150 {
        if let field = CGEventField(rawValue: UInt32(f)) {
            let v = event.getIntegerValueField(field)
            if v != 0 { extra += " f\(f)=\(v)" }
        }
    }
    emit(String(format: "TAP,t=%u,x=%.1f,y=%.1f", raw, loc.x, loc.y) + extra)
    return Unmanaged.passUnretained(event)
}, userInfo: nil)

if let tap = tap {
    let src = CFMachPortCreateRunLoopSource(kCFAllocatorDefault, tap, 0)
    CFRunLoopAddSource(CFRunLoopGetCurrent(), src, .commonModes)
    CGEvent.tapEnable(tap: tap, enable: true)
} else {
    emit("TAP_CREATE_FAILED")
}

let nmask: NSEvent.EventTypeMask = [.magnify, .swipe, .rotate, .gesture, .smartMagnify, .beginGesture, .endGesture, .pressure]
let mon = NSEvent.addGlobalMonitorForEvents(matching: nmask) { ev in
    var s = "NS,type=\(ev.type.rawValue)"
    switch ev.type {
    case .magnify:
        s += String(format: ",mag=%.5f", Double(ev.magnification))
    case .rotate:
        s += String(format: ",rot=%.3f", Double(ev.rotation))
    case .swipe:
        s += ",dx=\(ev.deltaX),dy=\(ev.deltaY)"
    default:
        break
    }
    s += ",phase=\(ev.phase.rawValue)"
    emit(s)
}
if mon == nil { emit("NS_MONITOR_FAILED") }

let deadline = Date().addingTimeInterval(seconds)
while Date() < deadline {
    CFRunLoopRunInMode(.defaultMode, 0.25, false)
    try? fh.synchronize()
}
try? fh.synchronize()
try? fh.close()
print(String(format: "gesture_watch done t0=%.3f", t0.timeIntervalSince1970))
