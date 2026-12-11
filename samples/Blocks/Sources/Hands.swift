import RealityKit
import SwiftUI

/// The viewer's hands, and the block each holds: a thumb and a finger on two sides of a block
/// hold it, and so does a pinch. It goes and turns with the palm till they open.
@MainActor final class Hands {
    private struct Hold {
        let block: Entity
        /// The block, as the palm has it.
        let place: simd_float4x4
        /// A pinch holds it, and says when it's let go; otherwise a thumb and a finger do, this
        /// far apart at the least so far.
        let pinched: Bool
        var apart: Float
        var lost: TimeInterval = 0
    }
    private struct Side {
        let hand: PlayHand
        var hold: Hold?
        /// For how much longer it goes through blocks.
        var through: TimeInterval = 0
    }
    private var sides: [Side] = []
    private var root: Entity?
    /// Told when a block is picked up, and when one is let go.
    var picked: () -> Void = {}
    var dropped: () -> Void = {}

    /// How near a block's side a fingertip's middle is, to be on it.
    private let touching: Float = 0.018
    /// They let it go once they're this much farther apart than they've been, and off its sides.
    /// Nothing's there for real to stop them, so they close to a centimetre, and held there the
    /// cameras have them wander by three.
    private let opening: Float = 0.014, off = Table.side + 0.003

    func add(to root: Entity) {
        self.root = root
        let all: [AnchoringComponent.Target.Chirality] = [.left, .right]
        sides = all.map { Side(hand: PlayHand($0, in: root)) }
    }

    func holds(_ block: Entity) -> Bool { sides.contains { $0.hold?.block === block } }

    func update(_ dt: TimeInterval) {
        for k in sides.indices {
            sides[k].through -= dt
            if sides[k].hold != nil { follow(k, dt) } else { feel(k) }
            sides[k].hand.letThrough(all: sides[k].through > 0)
        }
    }

    /// Stacked again: nothing's held.
    func empty() {
        for k in sides.indices where sides[k].hold != nil { drop(k) }
    }

    // MARK: picking up

    /// Whether the hand has come to hold a block.
    private func feel(_ k: Int) {
        let hand = sides[k].hand
        guard hand.isSeen, sides[k].through <= 0, let root else { return }
        for block in root.children where block.components.has(BlockComponent.self) && !holds(block) {
            let thumb = hand.thumb.position(relativeTo: block)
            guard on(thumb) else { continue }
            for finger in [hand.index, hand.middle] {
                let tip = finger.position(relativeTo: block)
                // either side of its middle
                guard on(tip), simd_dot(simd_normalize(thumb), simd_normalize(tip)) < -0.4 else { continue }
                take(k, block, pinched: false)
                return
            }
        }
    }

    /// Whether a point in a block's space is on it.
    private func on(_ p: SIMD3<Float>) -> Bool {
        let half = SIMD3<Float>(repeating: Table.side / 2)
        let out = simd_max(simd_abs(p) - half, SIMD3<Float>.zero)
        return simd_length(out) < touching && simd_length(p) > 0.004
    }

    /// Has the hand that pinches at `point` hold a block; false when no hand is there.
    func pinch(_ block: Entity, at point: SIMD3<Float>) -> Bool {
        guard let root, !holds(block) else { return false }
        for k in sides.indices where sides[k].hold == nil && sides[k].hand.isSeen {
            let hand = sides[k].hand
            let a = hand.thumb.position(relativeTo: root), b = hand.index.position(relativeTo: root)
            guard simd_distance((a + b) / 2, point) < 0.08 else { continue }
            take(k, block, pinched: true)
            return true
        }
        return false
    }

    private func take(_ k: Int, _ block: Entity, pinched: Bool) {
        guard let root else { return }
        let palm = sides[k].hand.palm.transformMatrix(relativeTo: root)
        sides[k].hold = Hold(block: block, place: palm.inverse * block.transformMatrix(relativeTo: root), pinched: pinched, apart: apart(k))
        block.components[PhysicsBodyComponent.self]?.mode = .kinematic
        picked()
    }

    // MARK: holding

    private func apart(_ k: Int) -> Float {
        let hand = sides[k].hand
        let thumb = hand.thumb.position(relativeTo: root)
        return min(simd_distance(thumb, hand.index.position(relativeTo: root)), simd_distance(thumb, hand.middle.position(relativeTo: root)))
    }

    private func follow(_ k: Int, _ dt: TimeInterval) {
        guard var hold = sides[k].hold, let root else { return }
        let hand = sides[k].hand
        hold.lost = hand.isSeen ? 0 : hold.lost + dt
        if hand.isSeen {
            let now = apart(k)
            if !hold.pinched && now > max(hold.apart + opening, off) { return drop(k) }
            hold.apart = min(hold.apart, now)
            hold.block.setTransformMatrix(hand.palm.transformMatrix(relativeTo: root) * hold.place, relativeTo: root)
        } else if hold.lost > 0.5 && !hold.pinched {
            return drop(k)
        }
        sides[k].hold = hold
    }

    /// The pinch that held it has ended.
    func letGo(_ block: Entity) {
        for k in sides.indices where sides[k].hold?.block === block && sides[k].hold?.pinched == true { drop(k) }
    }

    /// Lets go: it goes on as fast as the hand was going, and the fingers that are still round it
    /// don't knock it away.
    private func drop(_ k: Int) {
        sides[k].hold?.block.components[PhysicsBodyComponent.self]?.mode = .dynamic
        sides[k].hold = nil
        sides[k].through = 0.3
        sides[k].hand.letThrough(all: true)
        dropped()
    }
}
