import SwiftUI
let out = CommandLine.arguments[1]
_ = NSApplication.shared
let screen = NSScreen.main!
let vis = screen.visibleFrame
let far = CGPoint(x: -9999, y: -9999)
let mid = CGPoint(x: vis.midX, y: vis.midY)
func save(_ img: CGImage, _ name: String) {
    let rep = NSBitmapImageRep(cgImage: img)
    try! rep.representation(using: .png, properties: [:])!.write(to: URL(fileURLWithPath: out + "/" + name + ".png"))
}
func make() -> (Ghost, GhostView) {
    let g = Ghost(position: mid); g.wanders = false; g.sleepAfter = .infinity
    return (g, GhostView(ghost: g))
}
func run(_ g: Ghost, _ seconds: Double, _ dt: Double = 1/60.0, mouse: CGPoint = far) {
    for _ in 0..<Int((seconds/dt).rounded()) { g.tick(dt, mouse: mouse, buttonDown: false) }
}
func shot(_ v: GhostView, _ n: String) { save(v.render()!, n); print(n, "act", v.ghost.act, "frame", v.ghost.sprite.frame, "lean", v.ghost.lean, "sway", v.ghost.sway, "webs", v.ghost.cobwebs, "drop", v.ghost.spiderDrop, "particles", v.ghost.particles.count) }

do { let (g,v) = make(); run(g,0.05); shot(v,"01-idle") }
for (n,d) in [("02-nudge-right",1.0),("03-nudge-left",-1.0)] {
    let (g,v) = make()
    g.lookAround = { $0([NudgeTarget(contact: CGPoint(x: mid.x + 100*d, y: mid.y), direction: d)]) }
    g.nudgeSomething()
    while g.act != .nudge { run(g,1/60.0) }
    run(g,0.9); shot(v,n)
}
do { let (g,v) = make(); g.twirl(); run(g,0.25); shot(v,"04-twirl") }
do { let (g,v) = make()
    g.grab(at: mid); var m = mid
    for _ in 0..<20 { m.x += 6; g.tick(1/60.0, mouse: m, buttonDown: true) }
    shot(v,"05-held-dragged-right") }
do { let (g,v) = make(); g.gathersCobwebs = false; g.sleep(); run(g,4); shot(v,"06-asleep") }
do { let (g,v) = make(); g.sleep(); run(g,60)
    while !g.particles.isEmpty { run(g,1/60.0) }; shot(v,"07-asleep-one-web") }
do { let (g,v) = make(); g.sleep(); run(g,150)
    while !g.particles.isEmpty { run(g,1/60.0) }; shot(v,"08-asleep-two-webs-spider") }
do { let (g,v) = make(); g.sleep(); run(g,2)
    while g.particles.isEmpty || g.particles[0].age < 0.5 { run(g,1/60.0) }; shot(v,"look-zed") }
do { let (g,v) = make(); g.sleep(); run(g,3); g.wake(); run(g,0.3); shot(v,"look-surprise") }
do { let (g,v) = make()
    for i in 0..<80 { g.tick(1/60.0, mouse: CGPoint(x: mid.x + (i/6%2==0 ? -10 : 10), y: mid.y), buttonDown: false) }
    shot(v,"look-petted-hearts") }
do { let (g,v) = make(); for _ in 0..<5 { g.poke(); run(g,0.1) }; run(g,0.4); shot(v,"look-poked-bats") }

// Movement, with nothing random in it.
func trace(_ name: String, _ steps: Int, _ setup: (Ghost)->Void, _ each: (Ghost,Int)->(CGPoint,Bool)) {
    let (g,_) = make(); setup(g)
    var s = "# area \(vis.minX) \(vis.minY) \(vis.width) \(vis.height) (work area, y up)  frame \(screen.frame.width) \(screen.frame.height)  scale 3  weight 1.25  dt 1/60\nstep,mouseX,mouseY,button,x,y,vx,vy,lean,act\n"
    for i in 0..<steps {
        let (m,b) = each(g,i); g.tick(1/60.0, mouse: m, buttonDown: b)
        s += String(format: "%d,%.3f,%.3f,%d,%.4f,%.4f,%.4f,%.4f,%.4f,", i, m.x, m.y, b ? 1:0, g.position.x, g.position.y, g.velocity.dx, g.velocity.dy, g.lean) + "\(g.act)\n"
    }
    try! s.write(toFile: out + "/" + name + ".csv", atomically: true, encoding: .utf8)
}
trace("trace-come-here", 240, { $0.come(to: CGPoint(x: mid.x-300, y: mid.y+150)) }, { _,_ in (far,false) })
let t0 = CGPoint(x: vis.maxX - 800, y: mid.y)
trace("trace-throw", 300, { $0.position = t0; $0.grab(at: t0) }) { g,i in
    if i == 15 { g.letGo() }
    let k = Double(min(i,15)); return (CGPoint(x: t0.x + 30*k, y: t0.y + 12*k), i < 15) }
trace("trace-follow", 360, { $0.follows = true }) { _,i in
    i < 60 ? (mid,false) : (CGPoint(x: mid.x + 4*Double(min(i-60,100)), y: mid.y - 2*Double(min(i-60,100))), false) }

// The settings window, off screen.
let host = NSHostingView(rootView: SettingsView())
let w = NSWindow(contentRect: CGRect(x: -5000, y: -5000, width: 420, height: 10), styleMask: [.titled], backing: .buffered, defer: false)
w.contentView = host
w.setContentSize(host.fittingSize)
w.orderBack(nil)
RunLoop.main.run(until: Date().addingTimeInterval(1))
let rep = host.bitmapImageRepForCachingDisplay(in: host.bounds)!
host.cacheDisplay(in: host.bounds, to: rep)
try! rep.representation(using: .png, properties: [:])!.write(to: URL(fileURLWithPath: out + "/settings-window-mac.png"))
