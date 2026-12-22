import AppKit

/// One animation: a strip of 56x64 frames, ghost on the top row, its shadow below.
final class Strip {
    static let width = 56, height = 64
    let bodies: [CGImage]
    let shadows: [CGImage]
    /// For each frame, the first frame that looks exactly the same.
    let looks: [Int]

    init(_ name: String) {
        guard let url = Bundle.main.url(forResource: name, withExtension: "png"),
              let source = CGImageSourceCreateWithURL(url as CFURL, nil),
              let file = CGImageSourceCreateImageAtIndex(source, 0, nil)
        else { fatalError("Missing sprite \(name).png in the app bundle") }

        // Unpack the PNG once, here, rather than every time a frame is drawn.
        let ctx = CGContext(data: nil, width: file.width, height: file.height, bitsPerComponent: 8, bytesPerRow: 0,
                            space: CGColorSpace(name: CGColorSpace.sRGB)!,
                            bitmapInfo: CGImageAlphaInfo.premultipliedFirst.rawValue
                                | CGBitmapInfo.byteOrder32Little.rawValue)!
        ctx.draw(file, in: CGRect(x: 0, y: 0, width: file.width, height: file.height))
        let sheet = ctx.makeImage()!
        let bytes = UnsafeRawBufferPointer(start: ctx.data!, count: ctx.bytesPerRow * file.height)

        func row(_ y: Int) -> [CGImage] {
            (0..<sheet.width / Strip.width).map {
                sheet.cropping(to: CGRect(x: $0 * Strip.width, y: y, width: Strip.width, height: Strip.height))!
            }
        }
        bodies = row(0)
        shadows = row(Strip.height)

        let stride = ctx.bytesPerRow, frameBytes = Strip.width * 4
        var frames: [[UInt8]] = []
        for frame in 0..<bodies.count {
            var pixels: [UInt8] = []
            for y in 0..<sheet.height {
                let start = y * stride + frame * frameBytes
                pixels.append(contentsOf: bytes[start ..< start + frameBytes])
            }
            frames.append(pixels)
        }
        looks = frames.map { frames.firstIndex(of: $0)! }
    }
}

enum Sprites {
    static let idle = Strip("idle")
    static let nudge = Strip("nudge")
    static let twirl = Strip("twirl")
    static let sleep = Strip("sleep")

    /// The ghost's head, one art pixel per point, for the menu bar.
    static let menuBarIcon: NSImage = {
        let head = idle.bodies[0].cropping(to: CGRect(x: 17, y: 9, width: 20, height: 20))!
        return NSImage(cgImage: head, size: NSSize(width: 20, height: 20))
    }()
}

/// Little pixel-art feelings that float up from the ghost's head.
enum Emote {
    case heart, zed, surprise, bat

    var color: NSColor {
        switch self {
        case .heart: return NSColor(red: 1.00, green: 0.42, blue: 0.56, alpha: 1)
        case .zed: return NSColor(red: 0.72, green: 0.78, blue: 1.00, alpha: 1)
        case .surprise: return NSColor(red: 1.00, green: 0.82, blue: 0.30, alpha: 1)
        case .bat: return NSColor(red: 0.45, green: 0.35, blue: 0.70, alpha: 1)
        }
    }

    func pixels(at age: Double) -> [String] {
        switch self {
        case .heart: return [".#.#.",
                             "#####",
                             "#####",
                             ".###.",
                             "..#.."]
        case .zed: return ["#####",
                           "...#.",
                           "..#..",
                           ".#...",
                           "#####"]
        case .surprise: return ["##",
                                "##",
                                "##",
                                "..",
                                "##"]
        case .bat where Int(age * 9) % 2 == 0: return ["#.........#",
                                                       "##..#.#..##",
                                                       "###.###.###",
                                                       ".#########.",
                                                       "...#####...",
                                                       ".....#....."]
        case .bat: return ["...........",
                           "....#.#....",
                           "....###....",
                           ".#########.",
                           "####.#.####",
                           "##.......##"]
        }
    }
}

/// A quarter of a spider web, as pixels from the corner it hangs in.
enum Cobweb {
    static func line(_ a: CGPoint, _ b: CGPoint) -> [(x: Int, y: Int)] {
        let steps = max(1, Int(max(abs(b.x - a.x), abs(b.y - a.y)).rounded()))
        return (0...steps).map { i in
            let t = CGFloat(i) / CGFloat(steps)
            return (Int((a.x + (b.x - a.x) * t).rounded()), Int((a.y + (b.y - a.y) * t).rounded()))
        }
    }

    static func pixels(radius: CGFloat) -> [(x: Int, y: Int)] {
        let spokes = stride(from: 0.0, through: 90, by: 30).map { $0 * .pi / 180 }
        var seen = Set<[Int]>()
        func line(_ a: CGPoint, _ b: CGPoint) { for p in Cobweb.line(a, b) { seen.insert([p.x, p.y]) } }
        func at(_ angle: Double, _ r: CGFloat) -> CGPoint { CGPoint(x: cos(angle) * r, y: sin(angle) * r) }
        for angle in spokes { line(.zero, at(angle, radius)) }
        for r in [radius * 0.45, radius * 0.8] {
            for (a, b) in zip(spokes, spokes.dropFirst()) {
                let sag = at((a + b) / 2, r * 0.84)
                line(at(a, r), sag)
                line(sag, at(b, r))
            }
        }
        return seen.map { ($0[0], $0[1]) }
    }

    static let big = pixels(radius: 20)
    static let small = pixels(radius: 14)

    static let spider = ["....#....",
                         ".#.###.#.",
                         "#.#####.#",
                         ".#######.",
                         "#.#####.#",
                         "#..###..#"]
}

struct Particle {
    var emote: Emote
    var x: CGFloat          // art pixels, from the canvas' bottom-left
    var y: CGFloat
    var age: Double = 0
    var life: Double = 1.6
    var drift = CGVector(dx: 0, dy: 9)      // art pixels per second
}
