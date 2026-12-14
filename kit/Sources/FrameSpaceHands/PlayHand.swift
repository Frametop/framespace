import Foundation
import RealityKit

/// What a `PlayHand` puts on a hand for things to meet: a collision between this and a thing is a
/// hand touching it.
public struct HandPartComponent: Component {
    public let chirality: AnchoringComponent.Target.Chirality
}

/// A hand that things meet: a ball at each of its joints and a box for its palm, which push
/// what's in their way and hold up what lies on them. It needs the hands' permission
/// (`SpatialTrackingSession` with `.hand`), and is nowhere until it has it.
@MainActor public final class PlayHand {
    private typealias Joint = AnchoringComponent.Target.HandLocation.HandJoint
    public let chirality: AnchoringComponent.Target.Chirality
    /// Its fingertips and its palm, anchored to the hand.
    public let thumb: AnchorEntity
    public let index: AnchorEntity
    public let middle: AnchorEntity
    public let palm: AnchorEntity
    /// What things meet of the thumb and the index finger, and of the rest.
    private let fingers: [[AnchorEntity]]
    private let pinchers: [Entity]
    private let others: [Entity]
    private let meets: CollisionGroup
    /// It goes through things, all of it or only the two fingers that pinch.
    private var through = false, pinching = false

    /// A hand under `root`, in the physics simulation `root` is in. Its parts are in the
    /// collision group `group`, and meet what's in `meets`.
    public init(_ side: AnchoringComponent.Target.Chirality, in root: Entity, group: CollisionGroup, meets: CollisionGroup) {
        func anchor(_ location: AnchoringComponent.Target.HandLocation) -> AnchorEntity {
            let a = AnchorEntity(.hand(side, location: location), trackingMode: .predicted)
            a.anchoring.physicsSimulation = .none   // in the things' simulation, not one of the hand's own
            root.addChild(a)
            return a
        }
        func body(_ shape: ShapeResource, on anchor: AnchorEntity) -> Entity {
            let e = Entity()
            e.name = "hand"
            e.components.set(HandPartComponent(chirality: side))
            e.components.set(CollisionComponent(shapes: [shape], filter: CollisionFilter(group: group, mask: meets)))
            // skin: what lies on it doesn't slide off
            e.components.set(PhysicsBodyComponent(massProperties: .default, material: .generate(friction: 2, restitution: 0), mode: .kinematic))
            anchor.addChild(e)
            return e
        }
        func ball(_ a: AnchorEntity) -> Entity { body(.generateSphere(radius: 0.008), on: a) }
        func joint(_ j: Joint) -> AnchorEntity { anchor(.joint(for: j)) }

        chirality = side
        self.meets = meets
        thumb = joint(.thumbTip)
        index = joint(.indexFingerTip)
        middle = joint(.middleFingerTip)
        palm = anchor(.palm)
        let rows: [[AnchorEntity]] = [
            [joint(.indexFingerKnuckle), joint(.indexFingerIntermediateBase), joint(.indexFingerIntermediateTip), index],
            [joint(.middleFingerKnuckle), joint(.middleFingerIntermediateBase), joint(.middleFingerIntermediateTip), middle],
            [joint(.ringFingerKnuckle), joint(.ringFingerIntermediateBase), joint(.ringFingerIntermediateTip), joint(.ringFingerTip)],
            [joint(.littleFingerKnuckle), joint(.littleFingerIntermediateBase), joint(.littleFingerIntermediateTip), joint(.littleFingerTip)],
        ]
        fingers = rows
        if meets.isEmpty {
            pinchers = []
            others = []
        } else {
            pinchers = [ball(thumb), ball(joint(.thumbIntermediateTip))] + rows[0].dropFirst().map(ball)
            let rest = [joint(.thumbIntermediateBase), rows[0][0]] + rows.dropFirst().flatMap { $0 }
            others = rest.map(ball) + [body(.generateBox(size: [0.08, 0.02, 0.07]), on: palm)]
        }
    }

    func shape(apart: Float) -> PowerGrip.Shape {
        let spans = fingers.compactMap { row -> Float? in
            guard row.allSatisfy({ $0.isAnchored }) else { return nil }
            let p = row.map { $0.position(relativeTo: nil) }
            let path = simd_distance(p[0], p[1]) + simd_distance(p[1], p[2]) + simd_distance(p[2], p[3])
            return path > 0.02 ? simd_distance(p[0], p[3]) / path : nil
        }
        return PowerGrip.shape(spans, apart: thumb.isAnchored ? apart : 0)
    }

    /// Whether the cameras have it now.
    public var isSeen: Bool { thumb.isAnchored && palm.isAnchored }

    /// Call it each frame. A thumb and a finger that come together on nothing go through things:
    /// they're about to pinch one, and would squirt it out from between them. With `all`, the
    /// whole hand does, as one that has just let a thing go.
    public func letThrough(all: Bool) {
        guard !pinchers.isEmpty || !others.isEmpty else { return }
        let apart = simd_distance(thumb.position(relativeTo: nil), index.position(relativeTo: nil))
        let pinching = isSeen && Grip.pinches(apart: apart, before: self.pinching)
        guard all != through || pinching != self.pinching else { return }
        (through, self.pinching) = (all, pinching)
        for e in pinchers { meet(e, !all && !pinching) }
        for e in others { meet(e, !all) }
    }

    private func meet(_ e: Entity, _ things: Bool) {
        let mask: CollisionGroup = things ? meets : []
        guard e.components[CollisionComponent.self]?.filter.mask != mask else { return }
        e.components[CollisionComponent.self]?.filter.mask = mask
    }
}
