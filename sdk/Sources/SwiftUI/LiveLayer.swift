// One 2D layer of a window on framespace (libftspace_ui): placed, drawn and given input flags as its
// view changes, and where a point on it is for taps and drags.
import CFTSpace
import CFTSpaceUI
import FTSpaceRuntime
#if canImport(Glibc)
import Glibc
#endif

/// One 2D layer on framespace, kept while its view draws on it.
@MainActor final class LiveLayer {
    let id: UInt32
    /// Nil once it's gone: libftspace_ui freed it, and an event or drag still on its way finds nothing.
    private var layer: OpaquePointer?
    let w: Int, h: Int
    private var ops: [DrawOp]?
    private var at: SIMD3<Float>?
    private var flags: UInt32?
    private var hover = false
    /// LayerSpec's.
    var control: String?
    private(set) var taps: [(rect: CGRect, depth: Int, handlers: [_AnyGesture])] = []

    init?(conn: OpaquePointer, scene: UInt32, parent: UInt32 = 0, w: Int, h: Int) {
        let id = Space.shared.newId()
        let scale = Float(min(Double(FTUI_SCALE), 4096 / Double(max(w, h, 1))))
        guard let l = ftui_layer_new(conn, id, scene, parent, Float(w), Float(h), scale) else {
            fputs("\(Space.shared.appName): a \(w) x \(h) layer: \(String(cString: strerror(errno)))\n", stderr)
            Space.shared.release(id)
            return nil
        }
        self.id = id
        layer = l
        self.w = w
        self.h = h
        Space.shared.markSent()
        Space.shared.register(id, self)
    }

    /// Where `local` (a point in its entity's space, metres) is on it, points; nil once it's gone.
    func point(_ local: [Float]) -> CGPoint? {
        guard let layer else { return nil }
        var x: Float = 0, y: Float = 0
        _ = ftui_layer_point(layer, local, &x, &y)
        return CGPoint(x: Double(x), y: Double(y))
    }

    func update(at p: SIMD3<Float>, hover: Bool, taps: [(rect: CGRect, depth: Int, handlers: [_AnyGesture])], ops: [DrawOp]) {
        guard let layer else { return }
        self.taps = taps
        self.hover = hover
        if at != p {
            at = p
            Space.shared.call(ftui_layer_place(layer, p.x, p.y, p.z))
        }
        let f: UInt32 = hover ? FT_IN_TARGET.rawValue | FT_IN_HOVER.rawValue | FT_IN_COLLISION.rawValue
            : taps.isEmpty ? 0 : FT_IN_TARGET.rawValue | FT_IN_COLLISION.rawValue
        if flags != f {
            flags = f
            Space.shared.call(ftui_layer_input(layer, f))
        }
        if self.ops != ops {
            self.ops = ops
            guard let cr = ftui_layer_draw(layer) else { return }
            draw(ops, on: cr)
            let label = ops.contains { if case .text = $0 { true } else { false } }
                && !ops.contains { if case .image = $0 { true } else { false } }
            Space.shared.call(label ? ftui_layer_show_text(layer, cr) : ftui_layer_show(layer, cr))
        }
    }

    /// New handlers for what it draws already (a view's closures change with every build).
    func retap(_ taps: [(rect: CGRect, depth: Int, handlers: [_AnyGesture])]) {
        guard let at, let ops else { return }
        update(at: at, hover: hover, taps: taps, ops: ops)
    }

    func gone() {
        guard let l = layer else { return }
        layer = nil
        taps = []
        if ftui_layer_gone(l) != 0 { Space.shared.call(-1) } else { Space.shared.markSent() }
        Space.shared.release(id)
    }
}
