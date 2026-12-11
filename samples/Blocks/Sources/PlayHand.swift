import RealityKit
import SwiftUI

/// A hand that blocks meet: a ball at each of its joints and a box for its palm.
@MainActor final class PlayHand {
    private typealias Joint = AnchoringComponent.Target.HandLocation.HandJoint
    let thumb: AnchorEntity
    let index: AnchorEntity
    let middle: AnchorEntity
    let palm: AnchorEntity
    /// What blocks meet of the thumb and the index finger, and of the rest.
    private let pinchers: [Entity]
    private let others: [Entity]
    /// It goes through blocks, all of it or only the two fingers that pinch.
    private var through = false, pinching = false

    init(_ side: AnchoringComponent.Target.Chirality, in root: Entity) {
        func anchor(_ location: AnchoringComponent.Target.HandLocation) -> AnchorEntity {
            let a = AnchorEntity(.hand(side, location: location), trackingMode: .predicted)
            a.anchoring.physicsSimulation = .none   // in the blocks' simulation, not one of the hand's own
            root.addChild(a)
            return a
        }
        func body(_ shape: ShapeResource, on anchor: AnchorEntity) -> Entity {
            let e = Entity()
            e.name = "finger"
            e.components.set(CollisionComponent(shapes: [shape], filter: CollisionFilter(group: .fingers, mask: .blocks)))
            // skin: what lies on it doesn't slide off
            e.components.set(PhysicsBodyComponent(massProperties: .default, material: .generate(friction: 2, restitution: 0), mode: .kinematic))
            anchor.addChild(e)
            return e
        }
        func ball(_ a: AnchorEntity) -> Entity { body(.generateSphere(radius: 0.008), on: a) }
        func joint(_ j: Joint) -> AnchorEntity { anchor(.joint(for: j)) }

        thumb = joint(.thumbTip)
        index = joint(.indexFingerTip)
        middle = joint(.middleFingerTip)
        palm = anchor(.palm)
        let pinch: [Joint] = [.thumbIntermediateTip, .indexFingerIntermediateTip, .indexFingerIntermediateBase]
        let rest: [Joint] = [
            .thumbIntermediateBase, .indexFingerKnuckle,
            .middleFingerIntermediateTip, .middleFingerIntermediateBase, .middleFingerKnuckle,
            .ringFingerTip, .ringFingerIntermediateTip, .ringFingerIntermediateBase, .ringFingerKnuckle,
            .littleFingerTip, .littleFingerIntermediateTip, .littleFingerIntermediateBase, .littleFingerKnuckle,
        ]
        pinchers = [ball(thumb), ball(index)] + pinch.map { ball(joint($0)) }
        // (the palm's x runs along the arm, its y out of the back of the hand)
        others = [ball(middle)] + rest.map { ball(joint($0)) } + [body(.generateBox(size: [0.08, 0.02, 0.07]), on: palm)]
    }

    var isSeen: Bool { thumb.isAnchored && palm.isAnchored }

    /// A thumb and a finger that come together on nothing go through blocks: they're about to
    /// pinch one, and would squirt it out from between them.
    func letThrough(all: Bool) {
        let apart = simd_distance(thumb.position(relativeTo: nil), index.position(relativeTo: nil))
        let pinching = isSeen && apart < (self.pinching ? 0.045 : 0.035)
        guard all != through || pinching != self.pinching else { return }
        (through, self.pinching) = (all, pinching)
        for e in pinchers { meet(e, !all && !pinching) }
        for e in others { meet(e, !all) }
    }

    private func meet(_ e: Entity, _ blocks: Bool) {
        let mask: CollisionGroup = blocks ? .blocks : []
        guard e.components[CollisionComponent.self]?.filter.mask != mask else { return }
        e.components[CollisionComponent.self]?.filter.mask = mask
    }
}
