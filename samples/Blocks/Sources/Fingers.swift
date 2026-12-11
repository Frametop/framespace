import RealityKit
import SwiftUI

/// Ten fingertips that push what they touch.
@MainActor final class Fingers {
    private struct Hand {
        let thumb: AnchorEntity
        let index: AnchorEntity
        /// The thumb and the index finger have come together, to pick something up.
        var pinching = false
    }
    private var hands: [Hand] = []

    func add(to root: Entity) {
        let sides: [AnchoringComponent.Target.Chirality] = [.left, .right]
        for side in sides {
            let thumb = tip(side, .thumbTip), index = tip(side, .indexFingerTip)
            hands.append(Hand(thumb: thumb, index: index))
            for anchor in [thumb, index, tip(side, .middleFingerTip), tip(side, .ringFingerTip), tip(side, .littleFingerTip)] {
                root.addChild(anchor)
            }
        }
    }

    /// A block between a thumb and a finger that close on it would squirt out: the two that are
    /// about to pinch go through blocks instead.
    func update() {
        for k in hands.indices {
            let thumb = hands[k].thumb, index = hands[k].index
            guard thumb.isAnchored && index.isAnchored else { continue }
            let apart = simd_distance(thumb.position(relativeTo: nil), index.position(relativeTo: nil))
            let pinching = apart < (hands[k].pinching ? 0.075 : 0.06)
            guard pinching != hands[k].pinching else { continue }
            hands[k].pinching = pinching
            for anchor in [thumb, index] {
                anchor.children.first?.components[CollisionComponent.self]?.filter.mask = pinching ? [] : .blocks
            }
        }
    }

    private func tip(_ side: AnchoringComponent.Target.Chirality, _ joint: AnchoringComponent.Target.HandLocation.HandJoint) -> AnchorEntity {
        let anchor = AnchorEntity(.hand(side, location: .joint(for: joint)), trackingMode: .predicted)
        anchor.anchoring.physicsSimulation = .none   // in the blocks' simulation, not one of the hand's own
        let ball = Entity()
        ball.name = "finger"
        ball.components.set(CollisionComponent(shapes: [.generateSphere(radius: 0.008)], filter: CollisionFilter(group: .fingers, mask: .blocks)))
        ball.components.set(PhysicsBodyComponent(massProperties: .default, mode: .kinematic))
        anchor.addChild(ball)
        return anchor
    }
}
