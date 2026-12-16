// V0.2 验证用：监听系统鼠标事件（左/右/其他键按下抬起、移动、拖拽），listenOnly 不拦截
// 编译: swiftc -O mouse_watch.swift -o mouse_watch
// 用法: ./mouse_watch <输出csv> [秒数，默认600]
// 输出: 首行 "START t0=<epoch秒>"，之后每行 "相对秒,type=<CGEventType原始值>,x,y,btn=<按键号>,click=<点击计数>"
import CoreGraphics
import Foundation

let args = CommandLine.arguments
let outPath = args.count > 1 ? args[1] : "/tmp/mouse.csv"
let seconds = args.count > 2 ? (Double(args[2]) ?? 600) : 600

FileManager.default.createFile(atPath: outPath, contents: nil)
guard let fh = FileHandle(forWritingAtPath: outPath) else { exit(2) }

let t0 = Date()
fh.write(String(format: "START t0=%.3f\n", t0.timeIntervalSince1970).data(using: .utf8)!)
var gT0 = t0.timeIntervalSince1970
var gFh = fh

let types: [CGEventType] = [.leftMouseDown, .leftMouseUp, .rightMouseDown, .rightMouseUp,
                            .otherMouseDown, .otherMouseUp, .mouseMoved, .leftMouseDragged]
var mask: CGEventMask = 0
for t in types { mask |= (CGEventMask(1) << CGEventMask(t.rawValue)) }

let tap = CGEvent.tapCreate(tap: .cgSessionEventTap, place: .headInsertEventTap,
                            options: .listenOnly, eventsOfInterest: mask,
                            callback: { _, type, event, _ in
    let rel = Date().timeIntervalSince1970 - gT0
    let loc = event.location
    let btn = event.getIntegerValueField(.mouseEventButtonNumber)
    let cs = event.getIntegerValueField(.mouseEventClickState)
    let line = String(format: "%.3f,t=%d,%.1f,%.1f,btn=%d,click=%d\n", rel, type.rawValue, loc.x, loc.y, btn, cs)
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
print(String(format: "mouse_watch done t0=%.3f", t0.timeIntervalSince1970))
