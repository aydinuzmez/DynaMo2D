import CoreGraphics
import Foundation

// Run with an isolated workspace smoke on an interactive macOS desktop.
guard CommandLine.arguments.count == 2 && CGPreflightPostEventAccess() else {
    FileHandle.standardError.write(Data("Expected a coordinate file path and Quartz event posting access.\n".utf8))
    exit(1)
}
let coordinates = URL(fileURLWithPath: CommandLine.arguments[1])
let deadline = Date().addingTimeInterval(25)
var values: [Double] = []
while Date() < deadline {
    if let contents = try? String(contentsOf: coordinates, encoding: .utf8) {
        values = contents.split(whereSeparator: \.isWhitespace).compactMap { Double($0) }
        if values.count == 4 { break }
    }
    Thread.sleep(forTimeInterval: 0.05)
}
guard values.count == 4 else {
    FileHandle.standardError.write(Data("The editor did not publish drag coordinates.\n".utf8))
    exit(1)
}
let source = CGPoint(x: values[0], y: values[1])
let target = CGPoint(x: values[2], y: values[3])
func send(_ type: CGEventType, at point: CGPoint) {
    CGEvent(mouseEventSource: nil, mouseType: type, mouseCursorPosition: point, mouseButton: .left)?
        .post(tap: .cghidEventTap)
}
send(.mouseMoved, at: source)
Thread.sleep(forTimeInterval: 0.25)
send(.leftMouseDown, at: source)
Thread.sleep(forTimeInterval: 0.22)
for step in 1...20 {
    let t = Double(step) / 20
    send(.leftMouseDragged, at: CGPoint(x: source.x + (target.x - source.x) * t,
                                       y: source.y + (target.y - source.y) * t))
    Thread.sleep(forTimeInterval: 0.03)
}
send(.leftMouseUp, at: target)
