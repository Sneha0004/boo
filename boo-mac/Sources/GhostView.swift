import AppKit

/// The drawing area in art pixels: the sprite, plus room for a swishing hem and emotes.
enum Canvas {
    static let width = 112, height = 100
    static let spriteX = 28
    /// Where the body's centre sits inside the canvas.
    static let anchor = CGPoint(x: 56, y: 33)
}

/// Shows the ghost. Draws at one pixel per art pixel and leaves the scaling to the GPU.
final class GhostView: NSView {
    let ghost: Ghost
    private var lastPicture: [Int] = []
    private let canvas = CGContext(data: nil, width: Canvas.width, height: Canvas.height, bitsPerComponent: 8,
                                   bytesPerRow: 0, space: CGColorSpace(name: CGColorSpace.sRGB)!,
                                   bitmapInfo: CGImageAlphaInfo.premultipliedFirst.rawValue
                                       | CGBitmapInfo.byteOrder32Little.rawValue)!

    init(ghost: Ghost) {
        self.ghost = ghost
        super.init(frame: .zero)
        wantsLayer = true
        layerContentsRedrawPolicy = .never
        layer?.magnificationFilter = .nearest
        layer?.contentsGravity = .resize
        canvas.interpolationQuality = .none
        canvas.setShouldAntialias(false)
    }

    required init?(coder: NSCoder) { fatalError("not used") }

    // MARK: Drawing

    /// Changes whenever the picture would, so nothing is drawn twice.
    private var pictureKey: [Int] {
        return [ghost.sprite.frame, Int(ghost.lean.rounded()), Int(ghost.sway),
                ghost.isHeld ? 1 : 0, ghost.act.rawValue, Int(ghost.facing),
                ghost.cobwebs, ghost.cobwebs == 2 ? ghost.spiderDrop : 0]
            + ghost.particles.flatMap { [Int($0.x), Int($0.y), Int($0.age * 10)] }
    }

    func refresh() {
        let picture = pictureKey
        guard picture != lastPicture else { return }
        lastPicture = picture
        CATransaction.begin()
        CATransaction.setDisableActions(true)
        layer?.contents = render()
        CATransaction.commit()
    }

    func render() -> CGImage? {
        canvas.clear(CGRect(x: 0, y: 0, width: Canvas.width, height: Canvas.height))
        drawGhost(in: canvas)
        return canvas.makeImage()
    }

    private func drawGhost(in ctx: CGContext) {
        let (strip, frame) = ghost.sprite
        let w = Strip.width, h = Strip.height
        let x = CGFloat(Canvas.spriteX) + ghost.sway * ghost.facing

        if !ghost.isHeld {
            ctx.draw(strip.shadows[frame], in: CGRect(x: Canvas.spriteX, y: 0, width: w, height: h))
        }

        if ghost.facing < 0 {
            ctx.saveGState()
            ctx.translateBy(x: CGFloat(Canvas.width), y: 0)
            ctx.scaleBy(x: -1, y: 1)
        }
        let body = strip.bodies[frame]
        if Int(ghost.lean.rounded()) == 0 {
            ctx.draw(body, in: CGRect(x: x, y: 0, width: CGFloat(w), height: CGFloat(h)))
        } else {
            // Slide the rows of pixels sideways, more towards the hem, a band at a time.
            func shift(_ row: Int) -> CGFloat {
                let down = max(0, CGFloat(row - 14) / 40)
                return (ghost.lean * ghost.facing * down * down).rounded()
            }
            var top = 0
            while top < h {
                var end = top + 1
                while end < h, shift(end) == shift(top) { end += 1 }
                ctx.saveGState()
                ctx.clip(to: CGRect(x: 0, y: h - end, width: Canvas.width, height: end - top))
                ctx.draw(body, in: CGRect(x: x + shift(top), y: 0, width: CGFloat(w), height: CGFloat(h)))
                ctx.restoreGState()
                top = end
            }
        }

        if ghost.facing < 0 { ctx.restoreGState() }

        drawCobwebs(in: ctx)
        for p in ghost.particles { draw(p, in: ctx) }
    }

    private static let ink = NSColor(red: 0.16, green: 0.13, blue: 0.24, alpha: 1)

    /// Webs between the sleeping ghost and the floor. Later also a strand from the top of its
    /// head, over a high point on the right and down to the floor, with a spider hanging off it.
    private func drawCobwebs(in ctx: CGContext) {
        guard ghost.cobwebs > 0 else { return }
        let floor = 6, left = Canvas.spriteX + 17, right = Canvas.spriteX + 38
        let head = CGPoint(x: Canvas.spriteX + 30, y: 48), hook = CGPoint(x: Canvas.spriteX + 55, y: 55)
        let strands = Cobweb.line(head, hook) + Cobweb.line(hook, CGPoint(x: Canvas.spriteX + 69, y: floor))
        var webs = [(pixels: Cobweb.big, x: right, y: floor, dx: 1, dy: 1)]
        if ghost.cobwebs > 1 {
            webs.append((Cobweb.small, left, floor, -1, 1))
        }
        let knot = 52, spider = (x: Canvas.spriteX + 45, y: knot - ghost.spiderDrop)
        for (offset, color) in [(-1, NSColor.black.withAlphaComponent(0.3)), (0, NSColor(white: 0.97, alpha: 0.9))] {
            ctx.setFillColor(color.cgColor)
            for web in webs {
                for p in web.pixels {
                    ctx.fill(CGRect(x: web.x + p.x * web.dx, y: web.y + p.y * web.dy + offset, width: 1, height: 1))
                }
            }
            if ghost.cobwebs > 1 {
                for p in strands { ctx.fill(CGRect(x: p.x, y: p.y + offset, width: 1, height: 1)) }
                ctx.fill(CGRect(x: spider.x - offset, y: spider.y, width: 1, height: knot - spider.y))
            }
        }
        guard ghost.cobwebs > 1 else { return }

        // Not quite black, so it still shows on dark wallpapers.
        ctx.setFillColor(NSColor(red: 0.33, green: 0.26, blue: 0.48, alpha: 1).cgColor)
        for (r, row) in Cobweb.spider.enumerated() {
            for (c, char) in row.enumerated() where char == "#" {
                ctx.fill(CGRect(x: spider.x - 4 + c, y: spider.y - r, width: 1, height: 1))
            }
        }
    }

    private func draw(_ p: Particle, in ctx: CGContext) {
        let fade = min(1, (p.life - p.age) / 0.4)
        let wobble = p.emote == .bat ? 0 : (sin(p.age * 4) * 1.5).rounded()
        let rows = p.emote.pixels(at: p.age)
        func fill(_ color: NSColor, dx: CGFloat, dy: CGFloat) {
            ctx.setFillColor(color.withAlphaComponent(fade * color.alphaComponent).cgColor)
            for (r, row) in rows.enumerated() {
                for (c, char) in row.enumerated() where char == "#" {
                    ctx.fill(CGRect(x: p.x.rounded() + wobble + CGFloat(c) + dx,
                                    y: p.y.rounded() + CGFloat(rows.count - r) + dy, width: 1, height: 1))
                }
            }
        }
        // A dark edge keeps emotes readable on any wallpaper.
        for (dx, dy) in [(-1, 0), (1, 0), (0, -1), (0, 1)] { fill(GhostView.ink, dx: CGFloat(dx), dy: CGFloat(dy)) }
        fill(p.emote.color, dx: 0, dy: 0)
    }
}

/// Sits exactly over the ghost's body and takes the mouse. Everywhere else the clicks go to
/// whatever is underneath, and macOS says when the pointer arrives, so nobody has to check.
final class TouchView: NSView {
    let ghost: Ghost
    /// Called after anything the ghost should react to straight away.
    var onTouch: () -> Void = {}
    var onDrop: () -> Void = {}
    private var pressed: CGPoint?

    init(ghost: Ghost) {
        self.ghost = ghost
        super.init(frame: .zero)
        addTrackingArea(NSTrackingArea(rect: .zero, options: [.activeAlways, .mouseEnteredAndExited, .mouseMoved, .inVisibleRect],
                                       owner: self))
    }

    required init?(coder: NSCoder) { fatalError("not used") }

    override func acceptsFirstMouse(for event: NSEvent?) -> Bool { true }

    override func mouseEntered(with event: NSEvent) { onTouch() }
    override func mouseMoved(with event: NSEvent) { onTouch() }
    override func mouseExited(with event: NSEvent) { onTouch() }

    override func mouseDown(with event: NSEvent) { pressed = NSEvent.mouseLocation }

    override func mouseDragged(with event: NSEvent) {
        guard let start = pressed, !ghost.isHeld else { return }
        let now = NSEvent.mouseLocation
        if hypot(now.x - start.x, now.y - start.y) > 4 {
            ghost.grab(at: start)
            onTouch()
        }
    }

    override func mouseUp(with event: NSEvent) {
        pressed = nil
        if ghost.isHeld {
            ghost.letGo()
            onDrop()
        } else if event.clickCount == 2, !ghost.isAsleep {
            ghost.twirl()
        } else {
            ghost.poke()
        }
        onTouch()
    }

    override func menu(for event: NSEvent) -> NSMenu? { menu }
}
