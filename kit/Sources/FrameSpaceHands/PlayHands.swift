import Foundation
import RealityKit

/// What hands can pick up: an entity with this, and a box `size` across about its origin (in its
/// own space) that the fingers close on.
public struct HoldableComponent: Component {
    public var size: SIMD3<Float>
    /// Accept a fist around a handle and wait for a deliberate open hand.
    public var powerGrip: Bool
    public init(size: SIMD3<Float>, powerGrip: Bool = false) {
        self.size = size
        self.powerGrip = powerGrip
    }
}

/// The viewer's two hands, and the thing each holds. They push what they meet (`PlayHand`). A
/// thumb and a finger on two sides of a thing with a `HoldableComponent` hold it, and so does a
/// pinch the app tells of (`pinch`). It goes and turns with the palm till they open, and goes on
/// from there as fast as the hand was going.
///
///     let hands = PlayHands(group: .fingers, meets: .things)
///     hands.add(to: root)
///     content.subscribe(to: SceneEvents.Update.self) { hands.update($0.deltaTime) }
@MainActor public final class PlayHands {
    private struct Hold {
        let thing: Entity
        /// The thing, as the palm has it.
        let place: simd_float4x4
        /// A pinch holds it, and says when it's let go; otherwise a thumb and a finger do, this
        /// far apart at the least so far, on a thing this wide.
        let pinched: Bool
        var apart: Float
        let width: Float
        var lost: TimeInterval = 0
        var power: PowerGrip?
    }
    private struct Side {
        let hand: PlayHand
        var hold: Hold?
        /// For how much longer it goes through things.
        var through: TimeInterval = 0
    }
    private var sides: [Side] = []
    private var root: Entity?
    private let group: CollisionGroup, meets: CollisionGroup
    /// Told when a thing is picked up, and when one is let go.
    public var picked: (Entity) -> Void = { _ in }
    public var dropped: (Entity) -> Void = { _ in }

    /// Hands whose parts are in the collision group `group`, and meet what's in `meets`.
    public init(group: CollisionGroup, meets: CollisionGroup) {
        (self.group, self.meets) = (group, meets)
    }

    /// Puts the hands under `root`, in its physics simulation. What they pick up is under it too.
    public func add(to root: Entity) {
        self.root = root
        let all: [AnchoringComponent.Target.Chirality] = [.left, .right]
        sides = all.map { Side(hand: PlayHand($0, in: root, group: group, meets: meets)) }
    }

    public func holds(_ thing: Entity) -> Bool { sides.contains { $0.hold?.thing === thing } }

    /// Whether the hand holding a tool is currently tracked.
    public func tracks(_ thing: Entity) -> Bool {
        sides.contains { $0.hold?.thing === thing && $0.hand.palm.isAnchored }
    }

    /// Call it each frame (`SceneEvents.Update`).
    public func update(_ dt: TimeInterval) {
        for k in sides.indices {
            sides[k].through -= dt
            if sides[k].hold != nil { follow(k, dt) } else { feel(k) }
            sides[k].hand.letThrough(all: sides[k].through > 0)
        }
    }

    /// Lets go of everything.
    public func empty() {
        for k in sides.indices where sides[k].hold != nil { drop(k) }
    }

    // MARK: picking up

    /// Whether the hand has come to hold a thing.
    private func feel(_ k: Int) {
        let hand = sides[k].hand
        guard hand.palm.isAnchored, sides[k].through <= 0, let root else { return }
        _ = first(under: root) { thing, size in
            guard !holds(thing) else { return false }
            // in the thing's own axes, in metres whatever its scale
            let scale = thing.scale(relativeTo: nil), box = size * scale
            if thing.components[HoldableComponent.self]?.powerGrip == true,
               PowerGrip.near(hand.palm.position(relativeTo: thing) * scale, box: box),
               hand.shape(apart: apart(k)) == .closed {
                take(k, thing, pinched: false, width: 0)
                return true
            }
            guard hand.isSeen else { return false }
            let thumb = hand.thumb.position(relativeTo: thing) * scale
            for finger in [hand.index, hand.middle] {
                let tip = finger.position(relativeTo: thing) * scale
                guard Grip.holds(thumb: thumb, tip: tip, box: box) else { continue }
                take(k, thing, pinched: false, width: Grip.width(thumb: thumb, tip: tip, box: box))
                return true
            }
            return false
        }
    }

    /// The first thing to hold under `e` that `found` takes.
    private func first(under e: Entity, _ found: (Entity, SIMD3<Float>) -> Bool) -> Bool {
        for child in e.children {
            if let size = child.components[HoldableComponent.self]?.size, found(child, size) { return true }
            if first(under: child, found) { return true }
        }
        return false
    }

    /// Has the hand that pinches at `point` (in the root's space) hold `thing`, till `letGo`. An
    /// app calls it from its own drag gesture, when a pinch on the thing begins. False when no
    /// hand is there: something else pinched it, a laser for one.
    public func pinch(_ thing: Entity, at point: SIMD3<Float>) -> Bool {
        guard let root, !holds(thing) else { return false }
        for k in sides.indices where sides[k].hold == nil && sides[k].hand.isSeen {
            let hand = sides[k].hand
            let a = hand.thumb.position(relativeTo: root), b = hand.index.position(relativeTo: root)
            guard simd_distance((a + b) / 2, point) < Grip.reach else { continue }
            take(k, thing, pinched: true, width: 0)
            return true
        }
        return false
    }

    private func take(_ k: Int, _ thing: Entity, pinched: Bool, width: Float) {
        guard let root else { return }
        let palm = sides[k].hand.palm.transformMatrix(relativeTo: root)
        sides[k].hold = Hold(thing: thing, place: palm.inverse * thing.transformMatrix(relativeTo: root), pinched: pinched, apart: apart(k), width: width)
        if thing.components[HoldableComponent.self]?.powerGrip == true { sides[k].hold?.power = PowerGrip() }
        thing.components[PhysicsBodyComponent.self]?.mode = .kinematic
        picked(thing)
    }

    // MARK: holding

    private func apart(_ k: Int) -> Float {
        let hand = sides[k].hand
        let thumb = hand.thumb.position(relativeTo: nil)
        return min(simd_distance(thumb, hand.index.position(relativeTo: nil)), simd_distance(thumb, hand.middle.position(relativeTo: nil)))
    }

    private func follow(_ k: Int, _ dt: TimeInterval) {
        guard var hold = sides[k].hold, let root else { return }
        guard hold.thing.parent != nil else { return drop(k) }   // the app took it away
        let hand = sides[k].hand
        if hold.power != nil {
            let shape = hand.palm.isAnchored ? hand.shape(apart: apart(k)) : nil
            if hold.power?.release(shape, dt: dt) == true { return drop(k) }
            if hand.palm.isAnchored {
                hold.thing.setTransformMatrix(hand.palm.transformMatrix(relativeTo: root) * hold.place, relativeTo: root)
            }
            sides[k].hold = hold
            return
        }
        hold.lost = hand.isSeen ? 0 : hold.lost + dt
        if hand.isSeen {
            let now = apart(k)
            if !hold.pinched && Grip.opened(apart: now, least: hold.apart, width: hold.width) { return drop(k) }
            hold.apart = min(hold.apart, now)
            hold.thing.setTransformMatrix(hand.palm.transformMatrix(relativeTo: root) * hold.place, relativeTo: root)
        } else if hold.lost > Grip.lost && !hold.pinched {
            return drop(k)
        }
        sides[k].hold = hold
    }

    /// The pinch that held `thing` has ended.
    public func letGo(_ thing: Entity) {
        for k in sides.indices where sides[k].hold?.thing === thing && sides[k].hold?.pinched == true && sides[k].hold?.power == nil { drop(k) }
    }

    /// Lets go: it goes on as fast as the hand was going, and the fingers that are still round it
    /// don't knock it away.
    private func drop(_ k: Int) {
        guard let thing = sides[k].hold?.thing else { return }
        thing.components[PhysicsBodyComponent.self]?.mode = .dynamic
        sides[k].hold = nil
        sides[k].through = Grip.through
        sides[k].hand.letThrough(all: true)
        dropped(thing)
    }
}
