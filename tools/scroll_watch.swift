// V0.2 验证用：监听系统滚动事件（listenOnly，不拦截不修改事件）
// 编译: swiftc -O scroll_watch.swift -o scroll_watch
// 用法: ./scroll_watch <输出csv> [秒数，默认600]
// 输出: 首行 "START t0=<epoch秒>"，之后每行 "相对秒,dy,dx,continuous,phase,momentumPhase"
import CoreGraphics
import Foundation

let args = CommandLine.arguments
let outPath = args.count > 1 ? args[1] : "/tmp/scroll.csv"
let seconds = args.count > 2 ? (Double(args[2]) ?? 600) : 600

FileManager.default.createFile(atPath: outPath, contents: nil)
guard let fh = FileHandle(forWritingAtPath: outPath) else { exit(2) }

let t0 = Date()
fh.write(String(format: "START t0=%.3f\n", t0.timeIntervalSince1970).data(using: .utf8)!)

// 全局变量供 C 回调闭包使用（不能捕获上下文）
var gT0 = t0.timeIntervalSince1970
var gFh = fh

let mask = CGEventMask(1 << CGEventType.scrollWheel.rawValue)
let tap = CGEvent.tapCreate(tap: .cgSessionEventTap, place: .headInsertEventTap,
                            options: .listenOnly, eventsOfInterest: mask,
                            callback: { _, _, event, _ in
    let dy = event.getIntegerValueField(.scrollWheelEventPointDeltaAxis1)
    let dx = event.getIntegerValueField(.scrollWheelEventPointDeltaAxis2)
    let cont = event.getIntegerValueField(.scrollWheelEventIsContinuous)
    let phase = event.getIntegerValueField(.scrollWheelEventScrollPhase)
    let mom = event.getIntegerValueField(.scrollWheelEventMomentumPhase)
    let rel = Date().timeIntervalSince1970 - gT0
    let line = String(format: "%.3f,%d,%d,%d,%d,%d\n", rel, dy, dx, cont, phase, mom)
    gFh.write(line.data(using: .utf8)!)
    return Unmanaged.passUnretained(event)
}, userInfo: nil)

if let tap = tap {
    let src = CFMachPortCreateRunLoopSource(kCFAllocatorDefault, tap, 0)
    CFRunLoopAddSource(CFRunLoopGetCurrent(), src, .commonModes)
    CGEvent.tapEnable(tap: tap, enable: true)
    let deadline = Date().addingTimeInterval(seconds)
    while Date() < deadline {
        CFRunLoopRunInMode(.defaultMode, 0.5, false)
        try? fh.synchronize()
    }
} else {
    fh.write("TAP_CREATE_FAILED\n".data(using: .utf8)!)
}
try? fh.synchronize()
try? fh.close()
print(String(format: "scroll_watch done t0=%.3f", t0.timeIntervalSince1970))
