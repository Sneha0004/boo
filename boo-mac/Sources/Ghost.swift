import AppKit

/// What the ghost is doing, feeling, and where it is. Knows nothing about drawing.
final class Ghost {
    enum Act: Int { case idle, nudge, twirl, bliss, dozing, asleep, waking }

    // MARK: State

    private(set) var act: Act = .idle
    private var actTime = 0.0
    private var twirlsLeft = 0

    /// Centre of the ghost's body, in screen points.
    var position: CGPoint
    private(set) var velocity = CGVector.zero
    /// How far the hem trails sideways, in art pixels. Springy, so it wobbles.
    private(set) var lean: CGFloat = 0
    private var leanVelocity: CGFloat = 0
    private(set) var particles: [Particle] = []

    private(set) var isHeld = false
    private var grabOffset = CGVector.zero

    var follows = false {
        didSet {
            forgetPlans()
            home = nil
            if follows { wake(); nudgesOnWaking = false }
        }
    }
    var wanders = true { didSet { forgetPlans() } }
    var scale: CGFloat = 3
    /// Heavier: throws carry less, slow down sooner, and lose more in each bounce.
    var weight: CGFloat = 1.25
    private var friction: CGFloat { 2.4 * weight }

    /// How much of the screen's width it keeps to, on each side.
    var sideShare: CGFloat = 0.15
    /// Where someone put it down. It stays around here until it's moved again.
    var home: CGPoint?

    private var destination: CGPoint?

    // Being ignored: sleep, wake up by itself, then go and nudge something.
    /// Finds things on screen worth nudging, best first.
    var lookAround: (@escaping ([NudgeTarget]) -> Void) -> Void = { $0([]) }
    private var target: NudgeTarget?
    private var targetAge = 0.0
    private var search = 0
    private var retries = 0
    private var nudgesOnWaking = false
    private var napLength: Double?          // nil sleeps until woken
    private var lastMouse = CGPoint.zero
    private var mouseRest = 0.0
    private var nudgeChecks = 0

    private var chasing = false
    private var strolling = false
    private var route: [CGPoint] = []       // where to go after the destination
    private var outing = false              // away from the sides on purpose
    private var crossing = false            // strolling out through a side of the screen
    private var nextWhim = 6.0
    private var sinceTouched = 0.0
    private var emoteCooldown = 0.0

    // Petting: count how often the pointer changes direction while over the ghost.
    private var strokeAnchor: CGFloat?
    private var strokeDirection: CGFloat = 0
    private var strokes = 0
    private var sinceStroke = 0.0

    // Poking
    private var pokes = 0
    private var sincePoke = 0.0

    // Adjustable in Settings. Times are in seconds.
    var sleepAfter = 5 * 60.0
    var napLengths: ClosedRange<Double>? = 5 * 60 ... 10 * 60    // nil sleeps until woken
    var sleepingOpacity: CGFloat = 0.7
    var gathersCobwebs = true
    var nudgesAfterWaking = true

    /// The fingertip, in art pixels from the body's centre, when facing right.
    static let hand = CGPoint(x: 13, y: 6)
    private static let nudgeFrames = [0, 1] + Array(2...12) + Array(2...12) + [13, 14]
    private static let nudgeFrameTime = 0.2

    /// Asking macOS for these is slow, so refresh once a second instead of every frame.
    private var screens = Ghost.currentScreens()
    private var screensAge = 0.0

    private static func currentScreens() -> [(frame: CGRect, visible: CGRect)] {
        NSScreen.screens.map { ($0.frame, $0.visibleFrame) }
    }

    init(position: CGPoint) { self.position = position }

    var isAsleep: Bool { act == .asleep || act == .dozing }

    /// Body in screen points, slightly forgiving so it is easy to grab.
    var bodyRect: CGRect {
        CGRect(x: position.x - 13 * scale, y: position.y - 22 * scale, width: 26 * scale, height: 44 * scale)
    }

    // MARK: Current picture

    var sprite: (strip: Strip, frame: Int) {
        switch act {
        case .idle: return (Sprites.idle, Sprites.idle.looks[Int(actTime / 0.2) % Sprites.idle.bodies.count])
        case .nudge:
            let step = min(Int(actTime / Ghost.nudgeFrameTime), Ghost.nudgeFrames.count - 1)
            return (Sprites.nudge, Ghost.nudgeFrames[step])
        case .twirl: return (Sprites.twirl, Int(actTime / 0.07) % Sprites.twirl.bodies.count)
        case .bliss: return (Sprites.idle, 10)                       // the eyes-closed frame
        case .dozing: return (Sprites.sleep, min(Int(actTime / 0.2), 8))
        case .asleep: return (Sprites.sleep, 7 - Int(actTime / 0.9) % 2)
        case .waking: return (Sprites.sleep, max(8 - Int(actTime / 0.07), 0))
        }
    }

    /// Which way it faces: the hand is drawn on the right, so -1 mirrors it.
    var facing: CGFloat { act == .nudge ? target?.direction ?? 1 : 1 }

    /// Small whole-body moves, in art pixels: shuffling when petted, leaning into each nudge.
    var sway: CGFloat {
        switch act {
        case .bliss: return Int(actTime / 0.16) % 2 == 0 ? -1 : 1
        case .nudge: return (2...12).contains(sprite.frame) && sprite.frame % 2 == 0 ? facing : 0
        default: return 0
        }
    }

    /// See-through while asleep, fading there and back.
    private(set) var opacity: CGFloat = 1

    /// Cobwebs gather the longer it sleeps: 0 none, 1 a web, 2 more web and a spider.
    var cobwebs: Int { !gathersCobwebs || act != .asleep || actTime < 40 ? 0 : actTime < 120 ? 1 : 2 }
    var spiderDrop: Int { 12 + Int((sin(actTime * 0.25) * 4).rounded()) }

    // MARK: Things you can do to it

    func twirl(times: Int = 2) {
        forgetPlans()
        nudgesOnWaking = false
        twirlsLeft = times
        perform(.twirl)
    }

    /// Sleeps until woken, or only for a while if it nodded off from being ignored.
    func sleep(for nap: Double? = nil) {
        forgetPlans()
        napLength = nap
        perform(.dozing)
    }

    func wake() {
        touched()
        guard isAsleep else { return }
        if cobwebs > 0 { releaseBats(2) }
        nudgesOnWaking = nudgesAfterWaking
        perform(.waking)
        emit(.surprise)
    }

    func poke() {
        touched()
        pokes = sincePoke < 0.9 ? pokes + 1 : 1
        sincePoke = 0
        if isAsleep { return wake() }
        forgetPlans()
        if act == .nudge { perform(.idle) }
        if pokes >= 5 {
            pokes = 0
            releaseBats(6)
            perform(.idle)
            fleeAcrossScreen()
        } else {
            leanVelocity += (Bool.random() ? 90 : -90) / weight                 // just a flinch
        }
    }

    func grab(at mouse: CGPoint) {
        wake()
        nudgesOnWaking = false
        forgetPlans()
        if act == .nudge { perform(.idle) }
        isHeld = true
        velocity = .zero
        grabOffset = CGVector(dx: position.x - mouse.x, dy: position.y - mouse.y)
    }

    func letGo() {
        isHeld = false
        touched()
        let speed = hypot(velocity.dx, velocity.dy)
        if speed > 2600 {
            velocity.dx *= 2600 / speed
            velocity.dy *= 2600 / speed
        }
        velocity.dx /= weight
        velocity.dy /= weight
        if speed > 700 {
            home = nil
            twirl(times: 3)
        } else {
            settle(at: CGPoint(x: position.x + velocity.dx / friction, y: position.y + velocity.dy / friction))
        }
    }

    /// Put down at a side, it's free to drift as usual. Anywhere else, that's its spot now.
    private func settle(at point: CGPoint) {
        let spot = clamp(point)
        let atSide = spot.x < sideAreas.left.upperBound + 10 || spot.x > sideAreas.right.lowerBound - 10
        home = atSide ? nil : spot
    }

    func come(to point: CGPoint) {
        wake()
        nudgesOnWaking = false
        forgetPlans()
        if act == .nudge { perform(.idle) }
        destination = point
        settle(at: point)
    }

    /// Go and put a hand on something that is really there.
    func nudgeSomething() {
        if isAsleep {
            wake()
            nudgesOnWaking = true
            return
        }
        retries = 0
        lookForTarget()
    }

    private func lookForTarget() {
        forgetPlans()
        if act == .nudge { perform(.idle) }
        let thisSearch = search
        lookAround { [weak self] found in
            guard let self, self.search == thisSearch, !self.isHeld, !self.isAsleep else { return }
            let choice = found.first { self.canStand(beside: $0) } ?? self.nearestScreenEdge()
            self.target = choice
            self.targetAge = 0
            self.destination = self.standingSpot(for: choice)
        }
    }

    private func standingSpot(for t: NudgeTarget) -> CGPoint {
        CGPoint(x: t.contact.x - t.direction * Ghost.hand.x * scale, y: t.contact.y - Ghost.hand.y * scale)
    }

    private func canStand(beside t: NudgeTarget) -> Bool {
        let spot = standingSpot(for: t)
        let allowed = clamp(spot, to: roamArea(near: spot))
        return hypot(spot.x - allowed.x, spot.y - allowed.y) < 1
    }

    private func nearestScreenEdge() -> NudgeTarget {
        let area = roamArea
        let right = position.x > area.midX
        let y = min(max(position.y + .random(in: -120...120), area.minY), area.maxY)
        return NudgeTarget(contact: CGPoint(x: right ? area.maxX + 13 * scale : area.minX - 13 * scale,
                                            y: y + Ghost.hand.y * scale),
                           direction: right ? 1 : -1)
    }

    private func arrived() {
        if !route.isEmpty {
            destination = route.removeFirst()
            return
        }
        destination = nil
        strolling = false
        crossing = false
        guard let target else { return }
        velocity = .zero
        if target.stillThere() {
            perform(.nudge)
        } else if retries < 3 {                                      // it moved or closed on the way
            retries += 1
            lookForTarget()
        } else {
            self.target = nil
        }
    }

    private func forgetPlans() {
        destination = nil
        strolling = false
        crossing = false
        route = []
        target = nil
        search += 1
    }

    // MARK: Every frame

    func tick(_ dt: Double, mouse: CGPoint, buttonDown: Bool) {
        actTime += dt
        sinceTouched += dt
        sincePoke += dt
        emoteCooldown -= dt
        screensAge += dt
        if follows, mouse != lastMouse { sinceTouched = 0 }          // busy following isn't being ignored
        mouseRest = mouse == lastMouse ? mouseRest + dt : 0
        lastMouse = mouse

        if target != nil {
            targetAge += dt
            if act != .nudge, targetAge > 15 { forgetPlans() }       // can't get there, never mind
        }
        if screensAge > 1, !isStill {
            screens = Ghost.currentScreens()
            screensAge = 0
        }

        feelStrokes(dt, mouse: mouse, buttonDown: buttonDown)
        advanceAct()
        let step = CGFloat(dt) * (isAsleep ? 0.17 : 0.6)             // drifts off slowly, wakes quickly
        opacity = isAsleep ? max(sleepingOpacity, opacity - step) : min(1, opacity + step)
        followWhims(dt)
        move(min(dt, 0.05), mouse: mouse)                            // a long rest must not become a big jump

        for i in particles.indices {
            particles[i].age += dt
            particles[i].x += CGFloat(dt) * particles[i].drift.dx
            particles[i].y += CGFloat(dt) * particles[i].drift.dy
        }
        particles.removeAll { $0.age > $0.life }
    }

    // MARK: Resting

    private var isStill: Bool {
        !isHeld && !chasing && destination == nil && velocity == .zero && lean == 0 && leanVelocity == 0
    }

    /// Seconds until something could look different. The app does nothing at all until then.
    var nextUpdate: Double {
        if !isStill { return strolling ? 1 / 30 : 1 / 60 }

        var wait: Double
        switch act {
        case .idle:
            let looks = Sprites.idle.looks, now = Int(actTime / 0.2)
            let change = (1...looks.count).first { looks[(now + $0) % looks.count] != looks[now % looks.count] } ?? 1
            wait = Double(now + change) * 0.2 - actTime
        case .asleep: wait = 0.9 - actTime.truncatingRemainder(dividingBy: 0.9)
        case .twirl, .waking: wait = 0.035
        case .nudge, .dozing, .bliss: wait = 0.08
        }
        if opacity != (isAsleep ? sleepingOpacity : 1) { wait = min(wait, 0.05) }
        if !particles.isEmpty { wait = min(wait, particles.contains { $0.emote == .bat } ? 1 / 30 : 0.1) }
        if follows, !isAsleep { wait = min(wait, mouseRest < 0.5 ? 0.05 : 0.12) }
        return max(wait, 1 / 60)
    }

    private func perform(_ new: Act) {
        act = new
        actTime = 0
    }

    private func touched() { sinceTouched = 0 }

    private func emit(_ emote: Emote) {
        let side = CGFloat.random(in: -9...9)
        particles.append(Particle(emote: emote, x: CGFloat(Canvas.width) / 2 + side, y: 56))
    }

    private func releaseBats(_ count: Int) {
        for i in 0..<count {
            let side: CGFloat = i % 2 == 0 ? 1 : -1
            particles.append(Particle(emote: .bat, x: Canvas.anchor.x - 5 + side * CGFloat(8 + i * 2), y: 26 + CGFloat(i / 2) * 12,
                                      life: .random(in: 1.2...1.7),
                                      drift: CGVector(dx: side * .random(in: 12...26), dy: .random(in: 8...22))))
        }
    }

    private func advanceAct() {
        switch act {
        case .nudge:
            let lost = Int(actTime / 0.3) != nudgeChecks && !(target?.stillThere() ?? false)
            nudgeChecks = Int(actTime / 0.3)
            if lost || actTime > Ghost.nudgeFrameTime * Double(Ghost.nudgeFrames.count) {
                forgetPlans()
                perform(.idle)
            }
        case .twirl where actTime > 0.7 * Double(twirlsLeft): perform(.idle)
        case .dozing where actTime > 1.8: perform(.asleep)
        case .waking where actTime > 0.63:
            perform(.idle)
            if nudgesOnWaking { nudgeSomething() }
            nudgesOnWaking = false
        case .asleep where actTime > napLength ?? .infinity: wake()
        case .bliss where sinceStroke > 1.0: perform(.idle)
        case .asleep where emoteCooldown <= 0:
            emit(.zed)
            emoteCooldown = 5
        default: break
        }
    }

    private func feelStrokes(_ dt: Double, mouse: CGPoint, buttonDown: Bool) {
        sinceStroke += dt
        if sinceStroke > 0.8 { strokes = 0 }
        guard bodyRect.contains(mouse), !buttonDown, !isHeld else { strokeAnchor = nil; return }
        guard let anchor = strokeAnchor else { strokeAnchor = mouse.x; strokeDirection = 0; return }

        let travelled = mouse.x - anchor
        if travelled * strokeDirection > 0 {
            strokeAnchor = mouse.x                                   // still going the same way
        } else if abs(travelled) > 6 {
            strokeDirection = travelled > 0 ? 1 : -1
            strokeAnchor = mouse.x
            strokes += 1
            sinceStroke = 0
        }

        guard strokes >= 3 else { return }
        touched()
        forgetPlans()
        if act == .idle || act == .nudge { perform(.bliss) }
        if emoteCooldown <= 0, sinceStroke < 0.5 {                   // petting a sleeper won't wake it
            emit(.heart)
            emoteCooldown = 0.3
        }
    }

    private func followWhims(_ dt: Double) {
        guard act == .idle, !isHeld, target == nil, destination == nil else { return }
        let isInTheWay = home == nil && !isAtSide && wanders && !follows
        if sinceTouched > sleepAfter, isInTheWay { return stroll(headingBack: true) }
        if sinceTouched > sleepAfter { return sleep(for: napLengths.map { .random(in: $0) }) }
        guard wanders, !follows else { return }
        if isInTheWay, !outing { nextWhim = min(nextWhim, 3) }       // after a throw or a nudge, say
        nextWhim -= dt
        guard nextWhim <= 0 else { return }
        nextWhim = .random(in: 15...35)
        stroll()
    }

    /// Drift somewhere out of the way: usually within the areas down the sides of the screen,
    /// sometimes along the top or bottom, never through the middle. If someone put it down
    /// somewhere, it stays around there instead.
    private func stroll(headingBack: Bool = false) {
        let area = roamArea
        forgetPlans()
        strolling = true

        if let home {
            destination = clamp(CGPoint(x: home.x + .random(in: -110...110), y: home.y + .random(in: -60...60)))
            return
        }

        let wasOut = !isAtSide
        let side: CGFloat = position.x > area.midX ? 1 : -1
        outing = !headingBack && Int.random(in: 0..<5) == 0
        if outing {
            // Up or down the side first, then along the edge.
            let band = area.height * 0.08
            let top = wasOut ? position.y > area.midY : Bool.random()
            let y = top ? area.maxY - .random(in: 0...band) : area.minY + .random(in: 0...band)
            destination = CGPoint(x: position.x, y: y)
            route = [CGPoint(x: .random(in: area.minX...area.maxX), y: y)]
        } else if !wasOut, Int.random(in: 0..<4) == 0 {
            slipOut(through: side)
        } else {
            let x = side > 0 ? sideAreas.right : sideAreas.left
            let drift: CGFloat = wasOut ? 20 : 220                   // straight to the side if it's in the way
            destination = clamp(CGPoint(x: .random(in: x), y: position.y + .random(in: -drift...drift)))
        }
    }

    /// Leave through a side of the screen and come back in from the other. (Being thrown is
    /// different, that still bounces.)
    private func slipOut(through side: CGFloat) {
        let area = roamArea
        let edge = side > 0 ? area.maxX + 13 * scale : area.minX - 13 * scale
        let hasNeighbour = screens.contains { $0.frame.contains(CGPoint(x: edge + side * 100, y: position.y)) }
        let depth = 13 * scale + .random(in: 0...(sideAreas.left.upperBound - sideAreas.left.lowerBound))
        destination = CGPoint(x: edge + side * (depth + (hasNeighbour ? 0 : 2 * hidden)), y: position.y)
        crossing = true
    }

    /// Where the body's centre may be so that all of it is within the side areas.
    private var sideAreas: (left: ClosedRange<CGFloat>, right: ClosedRange<CGFloat>) {
        let area = roamArea
        let room = max(0, (area.width + 26 * scale) * sideShare - 26 * scale)
        return (area.minX ... area.minX + room, area.maxX - room ... area.maxX)
    }

    private var isAtSide: Bool {
        position.x < sideAreas.left.upperBound + 10 || position.x > sideAreas.right.lowerBound - 10
    }

    /// How far past the edge it has to be before none of it shows.
    private var hidden: CGFloat { 24 * scale }

    /// Once fully out on one side, carry on from the other.
    private func passThroughSides() {
        let row = screens.filter { $0.frame.minY <= position.y && position.y <= $0.frame.maxY }
        guard let left = row.map(\.frame.minX).min(), let right = row.map(\.frame.maxX).max() else { return }
        let lap = right - left + 2 * hidden
        let shift = position.x > right + hidden ? -lap : position.x < left - hidden ? lap : 0
        if shift != 0 {
            position.x += shift
            if var goal = destination {
                goal.x += shift
                destination = clamp(goal, to: roamArea(near: goal))
            }
        }
    }

    private func fleeAcrossScreen() {
        let area = roamArea
        let x = position.x < area.midX ? area.maxX - 40 : area.minX + 40
        strolling = false
        crossing = false
        destination = clamp(CGPoint(x: x, y: .random(in: area.minY...area.maxY)))
        velocity.dx = x > position.x ? 500 : -500
    }

    // MARK: Movement

    private func move(_ dt: Double, mouse: CGPoint) {
        if isHeld {
            let new = CGPoint(x: mouse.x + grabOffset.dx, y: mouse.y + grabOffset.dy)
            let blend = min(1, dt * 14)                              // smoothed, so a throw feels right
            velocity.dx += ((new.x - position.x) / dt - velocity.dx) * blend
            velocity.dy += ((new.y - position.y) / dt - velocity.dy) * blend
            position = new
        } else {
            steer(dt, mouse: mouse)
            position.x += velocity.dx * dt
            position.y += velocity.dy * dt
            if crossing {
                passThroughSides()
            } else if !chasing, target == nil {
                bounceOffEdges(dt)
            }
        }

        // The hem trails behind on a loose spring.
        let target = max(-8, min(8, -velocity.dx / 70))
        leanVelocity += ((target - lean) * 160 - leanVelocity * 9) * dt
        lean = max(-9, min(9, lean + leanVelocity * dt))
        if velocity == .zero, abs(lean) < 0.3, abs(leanVelocity) < 4 { lean = 0; leanVelocity = 0 }
    }

    /// Just below and to the right of the pointer, or the other side where there's no room.
    private func spotBeside(_ mouse: CGPoint) -> CGPoint {
        let area = roamArea(near: mouse)
        let dx = 13 * scale + 8, dy = 22 * scale + 6
        return clamp(CGPoint(x: mouse.x + dx <= area.maxX ? mouse.x + dx : mouse.x - dx,
                             y: mouse.y - dy >= area.minY ? mouse.y - dy : mouse.y + dy), to: area)
    }

    private func steer(_ dt: Double, mouse: CGPoint) {
        var goal = destination
        var topSpeed = strolling ? 110.0 : 420.0

        if follows, target == nil, !isAsleep, act != .bliss {
            // Keep up when the pointer gets away, and settle into place once it rests.
            // In between it holds still, so you can reach over and pet it.
            let spot = spotBeside(mouse)
            let off = hypot(spot.x - position.x, spot.y - position.y)
            let reach = hypot(spot.x - mouse.x, spot.y - mouse.y) + 25
            if off > reach || (off > 10 && mouseRest > 0.4 && !bodyRect.contains(mouse)) { chasing = true }
            if off < 3 || (off < reach && bodyRect.contains(mouse)) { chasing = false }
            goal = chasing ? spot : nil
            topSpeed = 1600
        } else {
            chasing = false
        }

        guard let goal, !isAsleep, act != .nudge else {
            let drag = exp(-dt * (follows && act != .twirl ? 8 : friction))
            velocity.dx *= drag
            velocity.dy *= drag
            if hypot(velocity.dx, velocity.dy) < 8 { velocity = .zero }
            return
        }

        let dx = goal.x - position.x, dy = goal.y - position.y
        let distance = hypot(dx, dy)
        if destination != nil, distance < (target == nil ? 6 : 1.5) {
            if target != nil { position = goal }                     // the hand has to land exactly
            return arrived()
        }
        let speed = min(topSpeed, max(distance * (chasing ? 4 : 1.3), target != nil ? 35 : strolling ? 30 : 0))
        let grip = min(1, dt * (chasing ? 12 : 5))
        velocity.dx += (dx / max(distance, 1) * speed - velocity.dx) * grip
        velocity.dy += (dy / max(distance, 1) * speed - velocity.dy) * grip
    }

    private var roamArea: CGRect { roamArea(near: position) }

    /// Where the body's centre may go on the screen containing (or closest to) a point.
    private func roamArea(near p: CGPoint) -> CGRect {
        func distance(_ r: CGRect) -> CGFloat {
            hypot(max(r.minX - p.x, 0, p.x - r.maxX), max(r.minY - p.y, 0, p.y - r.maxY))
        }
        let here = screens.min { distance($0.frame) < distance($1.frame) }
        let visible = here?.visible ?? CGRect(x: 0, y: 0, width: 1200, height: 800)
        return visible.insetBy(dx: 13 * scale, dy: 26 * scale)
    }

    private func clamp(_ p: CGPoint, to area: CGRect? = nil) -> CGPoint {
        let a = area ?? roamArea
        return CGPoint(x: min(max(p.x, a.minX), a.maxX), y: min(max(p.y, a.minY), a.maxY))
    }

    /// Turns back at the edge and eases inside, so being dropped half off screen isn't a jump.
    private func bounceOffEdges(_ dt: Double) {
        let safe = clamp(position)
        let dx = safe.x - position.x, dy = safe.y - position.y
        if dx * velocity.dx < 0 { velocity.dx *= -min(0.8, 0.6 / weight) }
        if dy * velocity.dy < 0 { velocity.dy *= -min(0.8, 0.6 / weight) }
        let ease = min(1, dt * 12)
        position.x += dx * ease
        position.y += dy * ease
    }
}
