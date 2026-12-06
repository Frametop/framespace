// Views drawn outside a window's own layers: RealityKit's attachments. The view is built with
// the window (so its state and observation work as anywhere in it), laid out at its ideal size,
// and drawn flat onto one layer that hangs under an entity rather than the window.
import CFTSpace
import FTSpaceRuntime

/// A view drawn at its ideal size: what goes on its layer, and where it takes taps.
package struct Drawing {
    package let size: CGSize
    let ops: [DrawOp]
    let taps: [(rect: CGRect, depth: Int, handlers: [_AnyGesture])]

    /// Whether it draws the same as `other` (taps aside, which can't be compared).
    package func looksLike(_ other: Drawing?) -> Bool { other.map { $0.size == size && $0.ops == ops } ?? false }
}

extension BuildContext {
    /// `view` built here, at its ideal size, and drawn on one layer.
    package func draw<V: View>(_ view: V) -> Drawing {
        let node = build(view)
        let want = node.size(.ideal)
        let size = CGSize(width: max(Double(want.width), 1).rounded(.up), height: max(Double(want.height), 1).rounded(.up))
        let whole = CGRect(origin: .zero, size: size)
        node.place(whole)
        let c = Collector(root: whole, flat: true)
        node.collect(c)
        c.finish()
        let l = c.layers.first
        return Drawing(size: size, ops: l?.ops ?? [], taps: l?.taps ?? [])
    }
}

/// A layer under an entity of the app's, showing a Drawing at the entity's middle.
@MainActor package final class DetachedLayer {
    private var live: LiveLayer?
    private var scene: UInt32 = 0
    private var parent: UInt32 = 0

    package init() {}

    /// Shows `d` under the entity `parent` in `scene`, making the layer again when either changed
    /// or the size did.
    package func show(_ d: Drawing, scene: UInt32, parent: UInt32) {
        guard let conn = Space.shared.conn else { return }
        let w = Int(d.size.width), h = Int(d.size.height)
        if let l = live, l.w != w || l.h != h || self.scene != scene || self.parent != parent {
            // its entity may be gone with the one it was under, but its mesh and pictures aren't
            l.gone()
            live = nil
        }
        if live == nil {
            live = LiveLayer(conn: conn, scene: scene, parent: parent, w: w, h: h)
            self.scene = scene
            self.parent = parent
        }
        live?.update(at: .zero, hover: false, taps: d.taps, ops: d.ops)
    }

    /// `d`'s taps on what it shows already, which draws the same.
    package func retap(_ d: Drawing) { live?.retap(d.taps) }

    /// Takes it away.
    package func hide() {
        live?.gone()
        live = nil
    }
}
