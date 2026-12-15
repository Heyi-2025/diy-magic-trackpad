// V0.1 验证用：高频采样鼠标指针位置，检测板子发来的鼠标移动
// 编译: swiftc -O cursor_watch.swift -o cursor_watch
// 用法: ./cursor_watch <输出csv> [秒数，默认600]
// 输出: 每行 "相对秒, x, y"，只在位置变化时写入并立即 flush
import CoreGraphics
import Foundation

let args = CommandLine.arguments
let outPath = args.count > 1 ? args[1] : "/tmp/cursor.csv"
let seconds = args.count > 2 ? (Double(args[2]) ?? 600) : 600

FileManager.default.createFile(atPath: outPath, contents: nil)
guard let fh = FileHandle(forWritingAtPath: outPath) else { exit(2) }

let t0 = Date()
fh.write(String(format: "START t0=%.3f\n", t0.timeIntervalSince1970).data(using: .utf8)!)
var last = CGEvent(source: nil)?.location ?? .zero
var lastWrite = Date()
var samples = 0
var moves = 0
var dist = 0.0
var minX = last.x, maxX = last.x, minY = last.y, maxY = last.y

while Date().timeIntervalSince(t0) < seconds {
    let p = CGEvent(source: nil)?.location ?? last
    samples += 1
    if p != last {
        moves += 1
        dist += abs(p.x - last.x) + abs(p.y - last.y)
        minX = min(minX, p.x); maxX = max(maxX, p.x)
        minY = min(minY, p.y); maxY = max(maxY, p.y)
        let line = String(format: "%.3f,%d,%d\n", Date().timeIntervalSince(t0), Int(p.x), Int(p.y))
        fh.write(line.data(using: .utf8)!)
        last = p
    }
    if Date().timeIntervalSince(lastWrite) > 0.25 {
        try? fh.synchronize()
        lastWrite = Date()
    }
    usleep(8000) // 8ms
}
try? fh.synchronize()
let summary = String(format: "samples=%d moves=%d manhattan_px=%.0f bbox=(%d,%d)-(%d,%d) duration=%.1fs\n",
                     samples, moves, dist, Int(minX), Int(minY), Int(maxX), Int(maxY),
                     Date().timeIntervalSince(t0))
fh.write(summary.data(using: .utf8)!)
try? fh.close()
print(summary, terminator: "")
