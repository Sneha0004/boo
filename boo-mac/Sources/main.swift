import SwiftUI

/// Goes exactly where it is put. macOS would otherwise check it against the menu bar on every move.
final class FreePanel: NSPanel {
    override func constrainFrameRect(_ frame: NSRect, to screen: NSScreen?) -> NSRect { frame }
}

final class AppDelegate: NSObject, NSApplicationDelegate, NSMenuDelegate, NSWindowDelegate {
    private let settings = UserDefaults.standard
    private var ghost: Ghost!
    private var view: GhostView!
    private var panel: NSPanel!             // shows the ghost, ignores the mouse
    private var touchPanel: NSPanel!        // invisible, covers just the body, takes the mouse
    private var statusItem: NSStatusItem!
    private var timer: Timer?
    private var settingsWindow: NSWindow?
    private var lastTick = CACurrentMediaTime()
    private var lastTouchMove = 0.0
    private var isAway = false
    private var isHiding = false            // something is full screen
    private var lastFullScreenCheck = 0.0
    private let menu = NSMenu()

    func applicationDidFinishLaunching(_ notification: Notification) {
        settings.register(defaults: Setting.defaults)

        let screen = NSScreen.main?.visibleFrame ?? CGRect(x: 0, y: 0, width: 1200, height: 800)
        var start = CGPoint(x: screen.maxX - 220, y: screen.minY + 140)
        if let saved = settings.array(forKey: "position") as? [Double], saved.count == 2 {
            start = CGPoint(x: saved[0], y: saved[1])
        }
        ghost = Ghost(position: start)
        ghost.lookAround = Surroundings.look
        applySettings()
        if let home = settings.array(forKey: "home") as? [Double], home.count == 2 {
            ghost.home = CGPoint(x: home[0], y: home[1])
        }
        NotificationCenter.default.addObserver(forName: UserDefaults.didChangeNotification, object: nil,
                                               queue: .main) { [weak self] _ in self?.applySettingsNow() }

        menu.delegate = self
        view = GhostView(ghost: ghost)
        panel = makePanel(showing: view)
        panel.ignoresMouseEvents = true

        let touch = TouchView(ghost: ghost)
        touch.menu = menu
        touch.onTouch = { [weak self] in self?.tick() }
        touch.onDrop = { [weak self] in self?.savePosition() }
        touchPanel = makePanel(showing: touch)
        touchPanel.ignoresMouseEvents = false       // said out loud, or see-through windows let clicks past
        touchPanel.acceptsMouseMovedEvents = true

        statusItem = NSStatusBar.system.statusItem(withLength: NSStatusItem.squareLength)
        statusItem.button?.image = Sprites.menuBarIcon
        statusItem.button?.toolTip = "Boo"
        statusItem.menu = menu

        // Never repeats on its own: each tick decides when the next one is needed.
        // .common keeps the ghost alive while a menu is open.
        let timer = Timer(timeInterval: .greatestFiniteMagnitude, repeats: true) { [weak self] _ in self?.tick() }
        RunLoop.main.add(timer, forMode: .common)
        self.timer = timer
        stopWhenNobodyIsLooking()
        applySettings()                 // again, now that there are panels to apply them to
        panel.orderFrontRegardless()
        touchPanel.orderFrontRegardless()
        tick()
    }

    private func makePanel(showing content: NSView) -> NSPanel {
        let panel = FreePanel(contentRect: .zero, styleMask: [.borderless, .nonactivatingPanel],
                            backing: .buffered, defer: false)
        panel.isOpaque = false
        panel.backgroundColor = .clear
        panel.hasShadow = false
        panel.level = .floating
        panel.hidesOnDeactivate = false
        panel.animationBehavior = .none
        panel.contentView = content
        return panel
    }

    /// Full stop while the display is off or another user is logged in.
    private func stopWhenNobodyIsLooking() {
        let center = NSWorkspace.shared.notificationCenter
        for (name, away) in [(NSWorkspace.screensDidSleepNotification, true), (NSWorkspace.screensDidWakeNotification, false),
                             (NSWorkspace.sessionDidResignActiveNotification, true),
                             (NSWorkspace.sessionDidBecomeActiveNotification, false)] {
            center.addObserver(forName: name, object: nil, queue: .main) { [weak self] _ in
                self?.isAway = away
                self?.tick()
            }
        }
        // Going in or out of full screen changes the space, or at least the app in front.
        for name in [NSWorkspace.activeSpaceDidChangeNotification, NSWorkspace.didActivateApplicationNotification] {
            center.addObserver(forName: name, object: nil, queue: .main) { [weak self] _ in
                self?.hideIfFullScreen()
                self?.tick()
            }
        }
    }

    func applicationWillTerminate(_ notification: Notification) { savePosition() }

    private func applySettings() {
        let scale = CGFloat(min(max(settings.integer(forKey: Setting.scale), 2), 4))
        let follows = settings.bool(forKey: Setting.follows), wanders = settings.bool(forKey: Setting.wanders)
        // These interrupt what the ghost is doing, so only touch them when they changed.
        if ghost.scale != scale { ghost.scale = scale }
        if ghost.follows != follows { ghost.follows = follows }
        if ghost.wanders != wanders { ghost.wanders = wanders }

        ghost.sideShare = min(max(settings.double(forKey: Setting.sideArea), 0.05), 0.5)

        // Without .fullScreenAuxiliary, macOS itself keeps the ghost out of full-screen spaces.
        var behavior: NSWindow.CollectionBehavior = [.canJoinAllSpaces, .stationary, .ignoresCycle]
        behavior.insert(settings.bool(forKey: Setting.hidesInFullScreen) ? .fullScreenNone : .fullScreenAuxiliary)
        for panel in [panel, touchPanel] where panel?.collectionBehavior != behavior { panel?.collectionBehavior = behavior }
        lastFullScreenCheck = 0

        ghost.weight = min(max(settings.double(forKey: Setting.weight), 0.5), 3)

        let sleepAfter = settings.double(forKey: Setting.sleepAfter), nap = settings.double(forKey: Setting.nap)
        ghost.sleepAfter = sleepAfter > 0 ? sleepAfter * 60 : .infinity
        ghost.napLengths = nap > 0 ? nap * 60 ... nap * 120 : nil
        ghost.sleepingOpacity = 1 - min(max(settings.double(forKey: Setting.seeThrough), 0), 0.8)
        ghost.gathersCobwebs = settings.bool(forKey: Setting.cobwebs)
        ghost.nudgesAfterWaking = settings.bool(forKey: Setting.nudges)
    }

    private func applySettingsNow() {
        applySettings()
        if timer != nil { tick() }
    }

    private func savePosition() {
        settings.set([Double(ghost.position.x), Double(ghost.position.y)], forKey: "position")
        settings.set(ghost.home.map { [Double($0.x), Double($0.y)] }, forKey: "home")
    }

    private func tick() {
        guard !isAway else { timer?.fireDate = .distantFuture; return }
        let now = CACurrentMediaTime()
        if now - lastFullScreenCheck > 4 { hideIfFullScreen() }
        guard !isHiding else {
            // Leaving full screen usually announces itself. Not every video player does, so look now and then.
            lastTick = now
            timer?.tolerance = 1
            timer?.fireDate = Date(timeIntervalSinceNow: 5)
            return
        }
        let dt = min(max(now - lastTick, 0.001), 2)
        lastTick = now

        ghost.tick(dt, mouse: NSEvent.mouseLocation, buttonDown: NSEvent.pressedMouseButtons != 0)
        placePanels()
        if panel.alphaValue != ghost.opacity { panel.alphaValue = ghost.opacity }
        view.refresh()

        var wait = ghost.nextUpdate
        if ProcessInfo.processInfo.isLowPowerModeEnabled { wait = max(wait, 1 / 30) }
        timer?.tolerance = wait * 0.15              // lets macOS batch our wakeups with others
        timer?.fireDate = Date(timeIntervalSinceNow: wait)
    }

    private func hideIfFullScreen() {
        lastFullScreenCheck = CACurrentMediaTime()
        let hide = settings.bool(forKey: Setting.hidesInFullScreen) && !ghost.isHeld
            && Surroundings.isFullScreen(at: ghost.position)
        guard hide != isHiding else { return }
        isHiding = hide
        for panel in [panel!, touchPanel!] { hide ? panel.orderOut(nil) : panel.orderFrontRegardless() }
    }

    private func placePanels() {
        let s = ghost.scale
        place(panel, CGRect(x: (ghost.position.x - Canvas.anchor.x * s).rounded(),
                            y: (ghost.position.y - Canvas.anchor.y * s).rounded(),
                            width: CGFloat(Canvas.width) * s, height: CGFloat(Canvas.height) * s))

        // While held it already has the mouse, and while moving a slightly late one is fine.
        let now = CACurrentMediaTime()
        guard !ghost.isHeld, ghost.nextUpdate > 0.034 || now - lastTouchMove > 0.1 else { return }
        lastTouchMove = now
        let body = ghost.bodyRect
        place(touchPanel, CGRect(x: body.minX.rounded(), y: body.minY.rounded(), width: body.width, height: body.height))
    }

    private func place(_ panel: NSPanel, _ frame: CGRect) {
        if panel.frame.size != frame.size {
            panel.setFrame(frame, display: true)
        } else if panel.frame.origin != frame.origin {
            panel.setFrameOrigin(frame.origin)
        }
    }

    // MARK: Menu (shared by right-click and the menu bar)

    func menuNeedsUpdate(_ menu: NSMenu) {
        menu.removeAllItems()
        func add(_ title: String, _ action: Selector, on: Bool = false, to target: NSMenu? = nil, tag: Int = 0) {
            let item = NSMenuItem(title: title, action: action, keyEquivalent: "")
            item.target = self
            item.state = on ? .on : .off
            item.tag = tag
            (target ?? menu).addItem(item)
        }
        add("Nudge Something", #selector(nudge))
        add("Twirl", #selector(twirl))
        add(ghost.isAsleep ? "Wake Up" : "Go to Sleep", #selector(toggleSleep))
        add("Come Here", #selector(comeHere))
        menu.addItem(.separator())
        add("Follow My Cursor", #selector(toggleFollow), on: ghost.follows)
        add("Wander Around", #selector(toggleWander), on: ghost.wanders)
        let sizes = NSMenu()
        for (name, scale) in [("Small", 2), ("Medium", 3), ("Large", 4)] {
            add(name, #selector(setSize), on: Int(ghost.scale) == scale, to: sizes, tag: scale)
        }
        let sizeItem = NSMenuItem(title: "Size", action: nil, keyEquivalent: "")
        sizeItem.submenu = sizes
        menu.addItem(sizeItem)
        menu.addItem(.separator())
        add("Settings…", #selector(showSettings))
        menu.items.last?.keyEquivalent = ","
        let quit = NSMenuItem(title: "Quit Boo", action: #selector(NSApplication.terminate), keyEquivalent: "q")
        menu.addItem(quit)
    }

    @objc private func nudge() { ghost.nudgeSomething(); tick() }
    @objc private func twirl() { ghost.wake(); ghost.twirl(); tick() }
    @objc private func toggleSleep() { ghost.isAsleep ? ghost.wake() : ghost.sleep(); tick() }
    @objc private func comeHere() { ghost.come(to: NSEvent.mouseLocation); tick() }

    @objc private func toggleFollow() {
        settings.set(!ghost.follows, forKey: Setting.follows)
    }

    @objc private func toggleWander() {
        settings.set(!ghost.wanders, forKey: Setting.wanders)
    }

    @objc private func setSize(_ item: NSMenuItem) {
        settings.set(item.tag, forKey: Setting.scale)
    }

    // Built on demand and thrown away on close, so it costs nothing the rest of the time.
    @objc private func showSettings() {
        if settingsWindow == nil {
            let window = NSWindow(contentViewController: NSHostingController(rootView: SettingsView()))
            window.title = "Boo Settings"
            window.styleMask = [.titled, .closable]
            window.isReleasedWhenClosed = false
            window.delegate = self
            window.center()
            settingsWindow = window
        }
        NSApp.activate(ignoringOtherApps: true)
        settingsWindow?.makeKeyAndOrderFront(nil)
    }

    func windowWillClose(_ notification: Notification) { settingsWindow = nil }
}

let app = NSApplication.shared
let delegate = AppDelegate()
app.delegate = delegate
app.setActivationPolicy(.accessory)
app.run()
