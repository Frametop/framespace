// What a laid-out window draws: its 2D views as drawing operations on layers (libftspace_ui's
// textures on quads), its taps, and the places of its 3D content. A layer is redrawn only when
// its operations change.
import CFTSpace
import CFTSpaceUI
import CPangoCairo

package enum ShapeKind: Hashable {
    case rect, rounded(Double), capsule, circle, ellipse
}

package enum DrawOp: Hashable {
    /// Text in `rect` (its top left), wrapped at `wrap` points (0: one line).
    case text(String, Font, RGBA, CGRect, wrap: Double, align: TextAlignment)
    /// A shape filled, or stroked `line` points wide.
    case shape(ShapeKind, CGRect, RGBA, line: Double)
    /// A path filled, or stroked.
    case path([Path.Element], RGBA, line: Double)
    /// A linear gradient over `rect`, from one unit point of it to another.
    case gradient([RGBA], CGRect, Double, Double, Double, Double)
    /// A picture over `rect`.
    case image(Picture, CGRect, alpha: Double)
    /// What's drawn after it is cut to a shape.
    case clip(ShapeKind, CGRect)

    func moved(_ dx: Double, _ dy: Double) -> DrawOp {
        switch self {
        case let .text(s, f, c, r, wrap, align): return .text(s, f, c, r.offsetBy(dx: dx, dy: dy), wrap: wrap, align: align)
        case let .shape(k, r, c, line): return .shape(k, r.offsetBy(dx: dx, dy: dy), c, line: line)
        case let .path(e, c, line): return .path(Path(e).offsetBy(dx: dx, dy: dy).elements, c, line: line)
        case let .gradient(cs, r, a, b, c, d): return .gradient(cs, r.offsetBy(dx: dx, dy: dy), a, b, c, d)
        case let .image(p, r, alpha): return .image(p, r.offsetBy(dx: dx, dy: dy), alpha: alpha)
        case let .clip(k, r): return .clip(k, r.offsetBy(dx: dx, dy: dy))
        }
    }
    var rect: CGRect {
        switch self {
        case let .text(_, _, _, r, _, _): return r
        case let .shape(_, r, _, line): return r.insetBy(dx: -line / 2, dy: -line / 2)
        case let .path(e, _, line): return Path(e).boundingRect.insetBy(dx: -line / 2, dy: -line / 2)
        case let .gradient(_, r, _, _, _, _): return r
        case let .image(_, r, _): return r
        case .clip: return .null
        }
    }
    func faded(_ alpha: Double) -> DrawOp {
        switch self {
        case let .text(s, f, c, r, wrap, align): return .text(s, f, c.times(alpha), r, wrap: wrap, align: align)
        case let .shape(k, r, c, line): return .shape(k, r, c.times(alpha), line: line)
        case let .path(e, c, line): return .path(e, c.times(alpha), line: line)
        case let .gradient(cs, r, a, b, c, d): return .gradient(cs.map { $0.times(alpha) }, r, a, b, c, d)
        case let .image(p, r, a): return .image(p, r, alpha: a * alpha)
        case .clip: return self
        }
    }
}

extension CGRect: @retroactive Hashable {
    public func hash(into h: inout Hasher) {
        h.combine(Double(minX)); h.combine(Double(minY)); h.combine(Double(width)); h.combine(Double(height))
    }
}

/// One layer's worth of a build: a flat picture at a depth, maybe taking taps and lighting up.
@MainActor package final class LayerSpec {
    let path: String
    var frame: CGRect
    /// Metres out from the window's 2D plane.
    let z: Double
    let hover: Bool
    let root: Bool
    /// Cut to what's drawn on it.
    let fit: Bool
    /// The control whose face it is (BuildContext's path for it), for WindowHost's isPressed.
    var control: String?
    var ops: [DrawOp] = []
    var taps: [(rect: CGRect, depth: Int, handlers: [_AnyGesture])] = []
    init(path: String, frame: CGRect, z: Double, hover: Bool, root: Bool, fit: Bool = false) {
        self.fit = fit
        self.path = path
        self.frame = frame
        self.z = z
        self.hover = hover
        self.root = root
    }
}

/// Where a RealityView or a Model3D is: its frame in the window, the depth of its layer, and
/// the gestures over it, innermost first.
package struct HostSpec {
    package let host: SpatialHost
    package let frame: CGRect
    package let z: Double
    package let gestures: [_AnyGesture]
    package let pose: HostPose
}

@MainActor package final class Collector {
    package var layers: [LayerSpec] = []
    package var hosts: [HostSpec] = []
    package var lifecycles: [LifecycleNode] = []
    package var alpha = 1.0
    /// How the 3D content it comes to is turned, scaled and so on (Rotation.swift).
    package var pose = HostPose()
    /// In a volume, how far out from its back its front is, metres: where what's over 3D content goes.
    var front: Double?
    /// How far `current` is out for that.
    private var lifted = 0.0
    private let area: CGRect
    package var gestures: [_AnyGesture] = []
    private var current: LayerSpec
    private var depth = 0

    /// Everything drawn on one layer (an attachment's), not cut to what's on it.
    private let flat: Bool

    /// No edges: an immersive space's views may be anywhere round its origin.
    private let unbounded: Bool
    /// How round the root's corners are, points: what's drawn past them is cut off.
    var corner = 0.0

    init(root: CGRect, flat: Bool = false, unbounded: Bool = false) {
        self.flat = flat
        self.unbounded = unbounded
        area = root
        current = LayerSpec(path: "root", frame: root, z: 0, hover: false, root: !flat)
        layers = [current]
    }

    private var unseen: Bool { alpha <= 0.001 }

    package func op(_ o: DrawOp) {
        if unseen { return }
        current.ops.append(alpha == 1 ? o : o.faded(alpha))
    }

    package func tap(_ rect: CGRect, _ handlers: [_AnyGesture]) {
        if !unseen { current.taps.append((rect, depth, handlers)) }
    }

    package func host(_ h: SpatialHost, frame: CGRect) {
        var p = pose
        p.opacity = Float(alpha)
        hosts.append(HostSpec(host: h, frame: frame, z: current.z - lifted, gestures: gestures.reversed(), pose: p))
    }

    /// What `body` draws goes on a layer of its own over `frame`, `dz` metres out from the one
    /// it's on (and a millimetre more, so it's never level with it).
    package func layer(path: String, frame: CGRect, dz: Double, hover: Bool, fit: Bool = false, control: String? = nil, _ body: () -> Void) {
        if flat || unseen {
            depth += 1
            body()
            depth -= 1
            return
        }
        let outer = current
        let l = LayerSpec(path: path, frame: frame, z: outer.z + dz + 0.001, hover: hover, root: false, fit: fit)
        l.control = control
        layers.append(l)
        current = l
        depth += 1
        body()
        depth -= 1
        current = outer
    }

    /// What `body` draws goes at a volume's front, in front of the 3D content already in it.
    func inFront(path: String, frame: CGRect, _ body: () -> Void) {
        guard let front, lifted == 0, !unseen else { return body() }
        lifted = front - current.z
        layer(path: path, frame: frame, dz: lifted, hover: false, fit: true, body)
        lifted = 0
    }

    /// Each layer's operations moved to its own top left, and the window's layer cut to what's
    /// on it.
    func finish() {
        for l in layers {
            if l.root || l.fit {
                var r = CGRect.null
                for o in l.ops { r = r.union(o.rect) }
                for t in l.taps { r = r.union(t.rect) }
                if l.root, !unbounded { r = r.intersection(area) }
                l.frame = r.isNull ? .zero : r.integral
            }
            if l.root, corner > 0, !l.ops.isEmpty { l.ops.insert(.clip(.rounded(corner), area), at: 0) }
            let dx = -Double(l.frame.minX), dy = -Double(l.frame.minY)
            l.ops = l.ops.map { $0.moved(dx, dy) }
            l.taps = l.taps.map { ($0.rect.offsetBy(dx: dx, dy: dy), $0.depth, $0.handlers) }
        }
        layers.removeAll { !flat && $0.ops.isEmpty && $0.taps.isEmpty || $0.frame.width < 1 || $0.frame.height < 1 }
    }
}

// MARK: text

/// Pango's measure of text, in points (a context of its own, never drawn on).
@MainActor package enum TextMeasure {
    static let cr: OpaquePointer = {
        let s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 1, 1)
        return cairo_create(s)!
    }()

    package static func size(_ text: String, _ font: Font, wrap: Double) -> CGSize {
        var w = 0.0, h = 0.0
        ftui_text_size(cr, text, font.pango, font.size, wrap, &w, &h)
        return CGSize(width: ceil(w) + 1, height: ceil(h))
    }
}

// MARK: drawing a layer

@MainActor func draw(_ ops: [DrawOp], on cr: OpaquePointer) {
    for o in ops {
        switch o {
        case let .text(s, f, c, r, wrap, align):
            var rgba = [c.r, c.g, c.b, c.a]
            let a: Int32 = align == .center ? 1 : align == .trailing ? 2 : 0
            let width = wrap > 0 ? wrap : (a != 0 ? Double(r.width) : 0)
            ftui_text(cr, Double(r.minX), Double(r.minY), width, s, f.pango, f.size, &rgba, a)
        case let .shape(k, r, c, line):
            cairo_save(cr)
            shapePath(k, r, cr)
            paint(c, line, cr)
            cairo_restore(cr)
        case let .path(elements, c, line):
            cairo_save(cr)
            cairo_new_path(cr)
            for e in elements {
                switch e {
                case let .move(x, y): cairo_move_to(cr, x, y)
                case let .line(x, y): cairo_line_to(cr, x, y)
                case let .quad(cx, cy, x, y):
                    // a quadratic as Cairo's cubic: its controls two thirds of the way to the quadratic's
                    var x0 = 0.0, y0 = 0.0
                    cairo_get_current_point(cr, &x0, &y0)
                    cairo_curve_to(cr, x0 + 2 / 3 * (cx - x0), y0 + 2 / 3 * (cy - y0), x + 2 / 3 * (cx - x), y + 2 / 3 * (cy - y), x, y)
                case let .curve(a, b, c2, d, x, y): cairo_curve_to(cr, a, b, c2, d, x, y)
                case let .arc(x, y, r, a0, a1, clockwise):
                    // SwiftUI's clockwise is y up's: the other way round on Cairo's y-down page
                    if clockwise { cairo_arc_negative(cr, x, y, r, a0, a1) } else { cairo_arc(cr, x, y, r, a0, a1) }
                case .close: cairo_close_path(cr)
                case let .shape(k, r): shapePath(k, r, cr)
                }
            }
            paint(c, line, cr)
            cairo_restore(cr)
        case let .gradient(colors, r, sx, sy, ex, ey):
            guard !colors.isEmpty else { continue }
            let x = Double(r.minX), y = Double(r.minY), w = Double(r.width), h = Double(r.height)
            let p = cairo_pattern_create_linear(x + sx * w, y + sy * h, x + ex * w, y + ey * h)
            for (i, c) in colors.enumerated() {
                cairo_pattern_add_color_stop_rgba(p, colors.count == 1 ? 0 : Double(i) / Double(colors.count - 1), c.r, c.g, c.b, c.a)
            }
            cairo_save(cr)
            cairo_rectangle(cr, x, y, w, h)
            cairo_set_source(cr, p)
            cairo_fill(cr)
            cairo_restore(cr)
            cairo_pattern_destroy(p)
        case let .clip(k, r):
            cairo_new_path(cr)
            shapePath(k, r, cr)
            cairo_clip(cr)
        case let .image(picture, r, alpha): picture.draw(r, alpha: alpha, on: cr)
        }
    }
}

private func shapePath(_ k: ShapeKind, _ r: CGRect, _ cr: OpaquePointer) {
    switch k {
    case .rect: cairo_rectangle(cr, Double(r.minX), Double(r.minY), Double(r.width), Double(r.height))
    case .rounded(let radius): ftui_rounded(cr, Double(r.minX), Double(r.minY), Double(r.width), Double(r.height), min(radius, Double(min(r.width, r.height)) / 2))
    case .capsule: ftui_rounded(cr, Double(r.minX), Double(r.minY), Double(r.width), Double(r.height), Double(min(r.width, r.height)) / 2)
    case .circle:
        let d = Double(min(r.width, r.height))
        cairo_new_sub_path(cr)
        cairo_arc(cr, Double(r.midX), Double(r.midY), d / 2, 0, 2 * .pi)
    case .ellipse:
        cairo_save(cr)   // the path stays; the scale goes back for the stroke
        cairo_translate(cr, Double(r.midX), Double(r.midY))
        cairo_scale(cr, max(Double(r.width), 0.01) / 2, max(Double(r.height), 0.01) / 2)
        cairo_new_sub_path(cr)
        cairo_arc(cr, 0, 0, 1, 0, 2 * .pi)
        cairo_restore(cr)
    }
}

private func paint(_ c: RGBA, _ line: Double, _ cr: OpaquePointer) {
    cairo_set_source_rgba(cr, c.r, c.g, c.b, c.a)
    if line > 0 {
        cairo_set_line_width(cr, line)
        cairo_stroke(cr)
    } else {
        cairo_fill(cr)
    }
}
