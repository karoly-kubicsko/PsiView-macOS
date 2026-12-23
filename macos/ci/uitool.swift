// uitool: what the smoke test (smoke.sh) needs to look at ΨView and to use it, with the accessibility interface of macOS.
//
//   uitool mode WIDTH HEIGHT     the screen mode nearest to this size
//   uitool text                  every text in ΨView's windows: values, titles, descriptions; one per line
//   uitool press NAME            presses the first control with this title or description
//   uitool switch NAME           turns the switch in the row with this text
//   uitool click NAME X Y        a click into the control with this name, or into the "window": 0 0 is its upper left corner, 1 1 the lower right one
//   uitool inside NAME           whether that control lies inside its window
//   uitool windows               the number of windows
//   uitool shortcut KEY          the menu item with ⌘KEY
//   uitool look FILE             of a picture: its size, and how opaque its corner and its middle are (0 to 255)
//   uitool compare A B           how far two pictures differ on white paper: the mean of all pixels, from 0 to 255; made equally
//                                wide, and only as far down as the lower one goes (Quick Look cuts high pictures off)
//
// Exit status: 0 done, 1 not found, 2 usage, 3 ΨView does not run, 4 not allowed to use the accessibility interface.

import AppKit
import ApplicationServices
import ImageIO

func die(_ message: String, _ status: Int32) -> Never {
    FileHandle.standardError.write(Data(("uitool: " + message + "\n").utf8))
    exit(status)
}

let arguments = CommandLine.arguments
guard arguments.count > 1 else { die("mode, text, press, click, inside, shortcut, windows, look or compare", 2) }

if arguments[1] == "mode", arguments.count == 4, let width = Int(arguments[2]), let height = Int(arguments[3]) {
    let display = CGMainDisplayID()
    // with two pixels per point where the screen can do that
    let modes = (CGDisplayCopyAllDisplayModes(display, [kCGDisplayShowDuplicateLowResolutionModes: true] as CFDictionary) as? [CGDisplayMode]) ?? []
    print("modes:", Set(modes.map { "\($0.width)x\($0.height)" + ($0.pixelWidth > $0.width ? "@2x" : "") }).sorted().joined(separator: " "))
    func distance(_ m: CGDisplayMode) -> Int { abs(m.width - width) + abs(m.height - height) + (m.pixelWidth > m.width ? 0 : 100) }
    guard let best = modes.min(by: { distance($0) < distance($1) }) else { die("no modes", 1) }
    var configuration: CGDisplayConfigRef?
    CGBeginDisplayConfiguration(&configuration)
    CGConfigureDisplayWithDisplayMode(configuration, display, best, nil)
    let result = CGCompleteDisplayConfiguration(configuration, .permanently)
    print("chosen: \(best.width)x\(best.height) points, \(best.pixelWidth)x\(best.pixelHeight) pixels, \(result == .success ? "set" : "refused")")
    exit(0)
}

/// A picture on white paper, or on none, `width` pixels wide
func pixels(_ path: String, width: Int?, paper: Bool) -> (width: Int, height: Int, bytes: [UInt8]) {
    guard let source = CGImageSourceCreateWithURL(URL(fileURLWithPath: path) as CFURL, nil), let image = CGImageSourceCreateImageAtIndex(source, 0, nil) else { die("\(path) is no picture", 1) }
    let w: Int = width ?? image.width
    let ratio = Double(image.height) / Double(image.width)
    let h: Int = max(1, Int((Double(w) * ratio).rounded()))
    guard let context = CGContext(data: nil, width: w, height: h, bitsPerComponent: 8, bytesPerRow: 4 * w, space: CGColorSpace(name: CGColorSpace.sRGB)!, bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue) else { die("no memory", 1) }
    let page = CGRect(x: 0, y: 0, width: w, height: h)
    if paper {
        context.setFillColor(CGColor(srgbRed: 1, green: 1, blue: 1, alpha: 1))
        context.fill(page)
    }
    context.interpolationQuality = .high
    context.draw(image, in: page)
    return (w, h, Array(UnsafeRawBufferPointer(start: context.data!, count: 4 * w * h)))
}
if arguments[1] == "look", arguments.count == 3 {
    let p = pixels(arguments[2], width: nil, paper: false)
    let middle: Int = p.height / 2 * p.width + p.width / 2
    print("\(p.width)x\(p.height) corner \(p.bytes[3]) middle \(p.bytes[4 * middle + 3])")
    exit(0)
}
if arguments[1] == "compare", arguments.count == 4 {
    let a = pixels(arguments[2], width: 600, paper: true), b = pixels(arguments[3], width: 600, paper: true)
    // (in small steps: the compiler of Xcode 16 gives up on long expressions)
    var sum = 0
    let n = 600 * min(a.height, b.height)
    for k in 0..<n {
        var most = 0
        for c in 0..<3 {
            let i: Int = 4 * k + c
            let p = Int(a.bytes[i]), q = Int(b.bytes[i])
            most = max(most, abs(p - q))
        }
        sum += most
    }
    print(String(format: "%.2f", Double(sum) / Double(n)))
    exit(0)
}

guard AXIsProcessTrusted() else { die("not allowed to use the accessibility interface", 4) }
guard let app = NSRunningApplication.runningApplications(withBundleIdentifier: "org.psilab.PsiView").first else { die("ΨView does not run", 3) }
let root = AXUIElementCreateApplication(app.processIdentifier)

func attribute(_ e: AXUIElement, _ name: String) -> AnyObject? {
    var value: AnyObject?
    return AXUIElementCopyAttributeValue(e, name as CFString, &value) == .success ? value : nil
}
func string(_ e: AXUIElement, _ name: String) -> String { (attribute(e, name) as? String) ?? "" }
func frame(_ e: AXUIElement) -> CGRect {
    var origin = CGPoint.zero, size = CGSize.zero
    if let p = attribute(e, kAXPositionAttribute) { AXValueGetValue(p as! AXValue, .cgPoint, &origin) }
    if let s = attribute(e, kAXSizeAttribute) { AXValueGetValue(s as! AXValue, .cgSize, &size) }
    return CGRect(origin: origin, size: size)
}
func isNamed(_ e: AXUIElement, _ name: String) -> Bool {
    [string(e, kAXTitleAttribute), string(e, kAXDescriptionAttribute), string(e, kAXIdentifierAttribute)].contains(name)
}
func children(_ e: AXUIElement) -> [AXUIElement] { (attribute(e, kAXChildrenAttribute) as? [AXUIElement]) ?? [] }

/// Depth first; false stops
@discardableResult
func walk(_ e: AXUIElement, _ depth: Int = 0, _ visit: (AXUIElement) -> Bool) -> Bool {
    guard depth < 60, visit(e) else { return false }
    for child in children(e) where !walk(child, depth + 1, visit) { return false }
    return true
}

let windows = (attribute(root, kAXWindowsAttribute) as? [AXUIElement]) ?? []
switch arguments[1] {
case "windows":
    print(windows.count)
case "shortcut" where arguments.count == 3:
    var item: String?
    if let bar = attribute(root, kAXMenuBarAttribute) {
        walk(bar as! AXUIElement) { e in
            // modifiers 0: ⌘ alone
            if string(e, kAXMenuItemCmdCharAttribute) == arguments[2], (attribute(e, kAXMenuItemCmdModifiersAttribute) as? Int) == 0 { item = string(e, kAXTitleAttribute) }
            return item == nil
        }
    }
    guard let item else { die("no menu item has the shortcut ⌘\(arguments[2])", 1) }
    print(item)
case "text":
    var seen = Set<String>()
    for window in windows {
        walk(window) { e in
            for name in [kAXTitleAttribute, kAXValueAttribute, kAXDescriptionAttribute] {
                let s = string(e, name)
                if !s.isEmpty, seen.insert(s).inserted { print(s) }
            }
            return true
        }
    }
    exit(seen.isEmpty ? 1 : 0)
case "press" where arguments.count == 3:
    var found = false
    for window in windows where !found {
        walk(window) { e in
            guard isNamed(e, arguments[2]) else { return true }
            // "cannot complete": the control was pressed and does not return, because it runs a panel of the system
            guard [.success, .cannotComplete].contains(AXUIElementPerformAction(e, kAXPressAction as CFString)) else { return true }
            found = true
            return false
        }
    }
    if !found { die("no control named \(arguments[2]) can be pressed", 1) }
case "switch" where arguments.count == 3:
    // the text and the switch are neighbours in a form, and only the text has the name
    var row: CGRect?, best: AXUIElement?, nearest = CGFloat(14)
    for window in windows { walk(window) { e in
        if row == nil, isNamed(e, arguments[2]) || string(e, kAXValueAttribute) == arguments[2] { row = frame(e) }
        return row == nil
    } }
    guard let row else { die("no text \(arguments[2])", 1) }
    for window in windows { walk(window) { e in
        let off = abs(frame(e).midY - row.midY)
        if string(e, kAXRoleAttribute) == kAXCheckBoxRole, off < nearest {
            best = e
            nearest = off
        }
        return true
    } }
    guard let best, AXUIElementPerformAction(best, kAXPressAction as CFString) == .success else { die("no switch beside \(arguments[2]) can be pressed", 1) }
case "click" where arguments.count == 5:
    guard let x = Double(arguments[3]), let y = Double(arguments[4]) else { die("click NAME X Y", 2) }
    for window in windows {
        var place: CGRect?
        walk(window) { e in
            if arguments[2] == "window" || isNamed(e, arguments[2]) { place = frame(e) }
            return place == nil
        }
        guard let place, !place.isEmpty else { continue }
        let p = CGPoint(x: place.minX + x * place.width, y: place.minY + y * place.height)
        for type in [CGEventType.mouseMoved, .leftMouseDown, .leftMouseUp] {
            CGEvent(mouseEventSource: nil, mouseType: type, mouseCursorPosition: p, mouseButton: .left)?.post(tap: .cghidEventTap)
            usleep(100_000)
        }
        exit(0)
    }
    die("no control named \(arguments[2])", 1)
case "inside" where arguments.count == 3:
    for window in windows {
        var place: CGRect?
        walk(window) { e in
            if isNamed(e, arguments[2]) { place = frame(e) }
            return place == nil
        }
        guard let place else { continue }
        if place.isEmpty || !frame(window).contains(place) { die("\(arguments[2]) at \(place) is not inside the window at \(frame(window))", 1) }
        exit(0)
    }
    die("no control named \(arguments[2])", 1)
default:
    die("mode, text, press, click, inside, shortcut or windows", 2)
}
