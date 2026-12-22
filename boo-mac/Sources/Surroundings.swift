import AppKit
import ApplicationServices

/// Something on screen the ghost can put its hand on.
struct NudgeTarget {
    var contact: CGPoint            // the spot it touches, in screen points
    var direction: CGFloat          // +1 pushes right, -1 pushes left
    var stillThere: () -> Bool = { true }
}

/// Finds dialogs, buttons, text and windows. Only ever looks at where things are
/// and what kind of thing they are, never at what they say.
///
/// Window edges need no permission. Buttons and text need Accessibility access.
enum Surroundings {
    static var canSeeInsideWindows: Bool { AXIsProcessTrusted() }

    static func askToSeeInsideWindows() {
        let prompt = kAXTrustedCheckOptionPrompt.takeUnretainedValue() as String
        _ = AXIsProcessTrustedWithOptions([prompt: true] as CFDictionary)
    }

    /// Best targets first. Looks in the background, answers on the main thread.
    static func look(_ done: @escaping ([NudgeTarget]) -> Void) {
        let frontApp = NSWorkspace.shared.frontmostApplication?.processIdentifier
        let mainHeight = NSScreen.screens.first?.frame.height ?? 0
        DispatchQueue.global(qos: .userInitiated).async {
            let windows = visibleWindows()
            // Floating overlays may be see-through, so they can hide things but aren't things to touch.
            let solid = windows.filter { $0.layer == 0 || $0.layer == 8 }
            let dialogs = solid.filter(\.looksLikeDialog)
            var spots = dialogs.flatMap { edges(of: $0, among: windows) }
            if canSeeInsideWindows, let frontApp { spots += things(inside: frontApp, among: windows) }
            spots += solid.filter { !$0.looksLikeDialog }.flatMap { edges(of: $0, among: windows) }.shuffled()

            let targets = spots.map { spot in
                NudgeTarget(contact: CGPoint(x: spot.point.x, y: mainHeight - spot.point.y),
                            direction: spot.direction,
                            stillThere: { frame(ofWindow: spot.window.id) == spot.window.frame })
            }
            DispatchQueue.main.async { done(targets) }
        }
    }

    // Everything below uses the window server's coordinates: y grows downwards.

    struct Window {
        let id: CGWindowID, pid: pid_t, frame: CGRect, layer: Int
        var looksLikeDialog: Bool { layer == 8 || (frame.width < 640 && frame.height < 420) }
    }

    struct Spot { let point: CGPoint, direction: CGFloat, window: Window }

    // MARK: Windows

    /// Ordinary windows and dialogs, frontmost first.
    static func visibleWindows() -> [Window] {
        let list = CGWindowListCopyWindowInfo([.optionOnScreenOnly, .excludeDesktopElements], kCGNullWindowID)
        return (list as? [[String: Any]] ?? []).compactMap { info in
            guard let window = parse(info), (0...8).contains(window.layer), window.pid != getpid(),
                  info[kCGWindowAlpha as String] as? Double ?? 1 > 0.1,
                  window.frame.width > 60, window.frame.height > 40 else { return nil }
            return window
        }
    }

    /// Is something full screen on the display at this point? A maximised window leaves the menu
    /// bar showing and doesn't count.
    static func isFullScreen(at point: CGPoint) -> Bool {
        guard let main = NSScreen.screens.first,
              let screen = NSScreen.screens.first(where: { $0.frame.contains(point) }) else { return false }
        let frame = CGRect(x: screen.frame.minX, y: main.frame.height - screen.frame.maxY,
                           width: screen.frame.width, height: screen.frame.height)
        return isFullScreen(windows: visibleWindows().map(\.frame), screen: frame, notch: screen.safeAreaInsets.top)
    }

    /// Goes by the frontmost big window. Full screen may stop just below the camera notch.
    static func isFullScreen(windows: [CGRect], screen: CGRect, notch: CGFloat) -> Bool {
        let big = windows.first {
            let shown = $0.intersection(screen)
            return !shown.isNull && shown.width * shown.height > screen.width * screen.height * 0.5
        }
        guard let big else { return false }
        return big.minX <= screen.minX + 1 && big.maxX >= screen.maxX - 1
            && big.minY <= screen.minY + notch + 1 && big.maxY >= screen.maxY - 1
    }

    private static func frame(ofWindow id: CGWindowID) -> CGRect? {
        let list = CGWindowListCopyWindowInfo([.optionIncludingWindow], id) as? [[String: Any]]
        guard let info = list?.first, info[kCGWindowIsOnscreen as String] as? Bool == true else { return nil }
        return parse(info)?.frame
    }

    private static func parse(_ info: [String: Any]) -> Window? {
        guard let id = info[kCGWindowNumber as String] as? CGWindowID,
              let pid = info[kCGWindowOwnerPID as String] as? pid_t,
              let layer = info[kCGWindowLayer as String] as? Int,
              let bounds = info[kCGWindowBounds as String] as? NSDictionary,
              let frame = CGRect(dictionaryRepresentation: bounds) else { return nil }
        return Window(id: id, pid: pid, frame: frame, layer: layer)
    }

    /// True when nothing else covers this point of the window.
    private static func shows(_ window: Window, at point: CGPoint, among windows: [Window]) -> Bool {
        windows.first { $0.frame.contains(point) }?.id == window.id
    }

    private static func edges(of window: Window, among windows: [Window]) -> [Spot] {
        let f = window.frame
        let y = f.minY + f.height * .random(in: 0.25...0.75)
        return [Spot(point: CGPoint(x: f.minX, y: y), direction: 1, window: window),
                Spot(point: CGPoint(x: f.maxX, y: y), direction: -1, window: window)]
            .shuffled()
            .filter { shows(window, at: CGPoint(x: $0.point.x + 3 * $0.direction, y: y), among: windows) }
    }

    // MARK: Buttons and text

    private static let sheets: Set<String> = ["AXSheet"]
    private static let boxes: Set<String> = ["AXButton", "AXTextField", "AXPopUpButton", "AXCheckBox",
                                             "AXComboBox", "AXImage", "AXRadioButton", "AXMenuButton"]
    private static let words: Set<String> = ["AXStaticText", "AXHeading", "AXLink", "AXTextArea"]

    static func things(inside pid: pid_t, among windows: [Window]) -> [Spot] {
        // An app that has hung must not hang the ghost.
        AXUIElementSetMessagingTimeout(AXUIElementCreateSystemWide(), 0.25)
        let app = AXUIElementCreateApplication(pid)
        guard let root = element(app, kAXFocusedWindowAttribute) ?? element(app, kAXMainWindowAttribute)
                ?? describe(app)?.children.first(where: { describe($0)?.role == kAXWindowRole }),
              let rootFrame = describe(root)?.frame,
              let window = windows.first(where: { $0.pid == pid && isClose($0.frame, rootFrame) })
        else { return [] }

        var sheetsFound: [(CGRect, Bool)] = [], found: [(CGRect, Bool)] = []
        var queue = [root], next = 0
        let deadline = Date().addingTimeInterval(1.2)
        while next < queue.count, next < 4000, Date() < deadline {
            let node = queue[next]
            next += 1
            guard let (role, frame, children) = describe(node) else { continue }
            if let frame, !frame.isEmpty, !frame.intersects(window.frame) { continue }
            queue += children
            guard let frame, window.frame.contains(frame) else { continue }
            if sheets.contains(role) {
                sheetsFound.append((frame, true))
            } else if frame.width >= 20, frame.width <= 700, frame.height >= 10, frame.height <= 260 {
                // Text often has empty space after it, so only its left side is safe to touch.
                if boxes.contains(role) { found.append((frame, true)) }
                if words.contains(role) { found.append((frame, false)) }
            }
        }

        var spots: [Spot] = []
        for (frame, bothSides) in (sheetsFound + found.shuffled()).prefix(60) where spots.count < 6 {
            let direction: CGFloat = bothSides && Bool.random() ? -1 : 1
            let point = CGPoint(x: direction > 0 ? frame.minX : frame.maxX, y: frame.midY)
            let inside = CGPoint(x: point.x + 4 * direction, y: point.y)
            // Scrolled-away things still report a position, so ask what is really there.
            guard shows(window, at: inside, among: windows), isOnTop(frame, at: inside, in: app) else { continue }
            spots.append(Spot(point: point, direction: direction, window: window))
        }
        return spots
    }

    private static func isOnTop(_ frame: CGRect, at point: CGPoint, in app: AXUIElement) -> Bool {
        var hit: AXUIElement?
        guard AXUIElementCopyElementAtPosition(app, Float(point.x), Float(point.y), &hit) == .success,
              let hit, let top = describe(hit)?.frame else { return false }
        return frame.insetBy(dx: -3, dy: -3).contains(top)
    }

    private static func isClose(_ a: CGRect, _ b: CGRect) -> Bool {
        abs(a.minX - b.minX) < 3 && abs(a.minY - b.minY) < 3 && abs(a.width - b.width) < 3 && abs(a.height - b.height) < 3
    }

    private static func element(_ parent: AXUIElement, _ attribute: String) -> AXUIElement? {
        var value: CFTypeRef?
        guard AXUIElementCopyAttributeValue(parent, attribute as CFString, &value) == .success,
              let value, CFGetTypeID(value) == AXUIElementGetTypeID() else { return nil }
        return (value as! AXUIElement)
    }

    private static func describe(_ node: AXUIElement) -> (role: String, frame: CGRect?, children: [AXUIElement])? {
        let wanted = [kAXRoleAttribute, kAXPositionAttribute, kAXSizeAttribute, kAXChildrenAttribute] as CFArray
        var result: CFArray?
        guard AXUIElementCopyMultipleAttributeValues(node, wanted, [], &result) == .success,
              let values = result as? [AnyObject], values.count == 4 else { return nil }

        var origin = CGPoint.zero, size = CGSize.zero, frame: CGRect?
        if CFGetTypeID(values[1]) == AXValueGetTypeID(), CFGetTypeID(values[2]) == AXValueGetTypeID(),
           AXValueGetValue(values[1] as! AXValue, .cgPoint, &origin),
           AXValueGetValue(values[2] as! AXValue, .cgSize, &size) {
            frame = CGRect(origin: origin, size: size)
        }
        return (values[0] as? String ?? "", frame, values[3] as? [AXUIElement] ?? [])
    }
}
