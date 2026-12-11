// Entities that follow the viewer: an AnchorEntity (or any entity with an AnchoringComponent)
// whose target is a hand or the head, in an immersive space, moves as they do. One whose hand
// isn't seen isn't shown. In a window or a volume it stays where its parent has it, as on
// visionOS. Nothing here knows the room: an anchor to a plane stays where it's put, and the
// immersive space's floor is at y = 0.
import ARKit
import Dispatch
import FTSpaceRuntime
import SwiftUI
import simd

public struct AnchoringComponent: Component {
    public enum Target: Sendable {
        case world(transform: simd_float4x4)
        case head
        case hand(Chirality, location: HandLocation)
        case plane(Alignment, classification: Classification, minimumBounds: SIMD2<Float>)
        case image(group: String, name: String)

        public enum Chirality: Sendable { case left, right, either }
        public enum HandLocation: Sendable {
            public typealias HandJoint = HandSkeleton.JointName
            case wrist, palm, thumbTip, indexFingerTip, aboveHand
            case joint(for: HandJoint)
        }
        public struct Alignment: OptionSet, Sendable {
            public let rawValue: Int
            public init(rawValue: Int) { self.rawValue = rawValue }
            public static let horizontal = Alignment(rawValue: 1), vertical = Alignment(rawValue: 2), any: Alignment = [.horizontal, .vertical]
        }
        public struct Classification: OptionSet, Sendable {
            public let rawValue: Int
            public init(rawValue: Int) { self.rawValue = rawValue }
            public static let wall = Classification(rawValue: 1), floor = Classification(rawValue: 2), ceiling = Classification(rawValue: 4)
            public static let table = Classification(rawValue: 8), seat = Classification(rawValue: 16), any = Classification(rawValue: 0xffff)
        }
    }
    /// Continuous: where the cameras saw it. Predicted: a little ahead, where it should be by the
    /// time it shows. Once: where it first was.
    public enum TrackingMode: Sendable { case continuous, once, predicted }
    /// Whether what's under the anchor takes part in the scene's physics: isolated, it's in a
    /// world of its own and only meets what's under the same anchor.
    public enum PhysicsSimulation: Sendable { case isolated, none }

    public var target: Target
    public var trackingMode: TrackingMode
    public var physicsSimulation: PhysicsSimulation
    public init(_ target: Target, trackingMode: TrackingMode = .predicted, physicsSimulation: PhysicsSimulation = .isolated) {
        self.target = target
        self.trackingMode = trackingMode
        self.physicsSimulation = physicsSimulation
    }

    /// What it follows that has to be asked for.
    var wants: TrackingWants {
        switch target {
        case .head: return .head
        case .hand: return .hands
        default: return []
        }
    }
}

/// An entity that follows something, with what's under it.
@MainActor @preconcurrency open class AnchorEntity: Entity, HasAnchoring {
    public required init() { super.init() }
    public convenience init(_ target: AnchoringComponent.Target, trackingMode: AnchoringComponent.TrackingMode = .predicted,
                            physicsSimulation: AnchoringComponent.PhysicsSimulation = .isolated) {
        self.init()
        components.set(AnchoringComponent(target, trackingMode: trackingMode, physicsSimulation: physicsSimulation))
        if case .world(let m) = target { transform = Transform(matrix: m) }
    }
    public convenience init(world position: SIMD3<Float>) {
        self.init()
        self.position = position
    }
    public convenience init(world transform: simd_float4x4) {
        self.init()
        self.transform = Transform(matrix: transform)
    }
    public var anchoring: AnchoringComponent {
        get { components[AnchoringComponent.self] ?? AnchoringComponent(.world(transform: transform.matrix)) }
        set { components.set(newValue) }
    }
}

extension Entity {
    /// The anchor it's under, or is.
    public var anchor: HasAnchoring? {
        var e: Entity? = self
        while let c = e {
            if let a = c as? HasAnchoring { return a }
            e = c.parent
        }
        return nil
    }
    /// Whether its anchor has found what it follows.
    public var isAnchored: Bool { anchor.map { $0.contentRoot != nil && ($0.following?.found ?? true) } ?? false }
}

/// What an entity that follows something has come to.
@MainActor package final class Following {
    /// It has found what it follows, and shows.
    var found = false
    /// The hand it's on, when either would do.
    var right: Bool?
}

/// The entities that follow something, as the sync finds them in the trees that show (Sync.swift).
@MainActor final class Anchors {
    static let shared = Anchors()
    private var live: [ObjectIdentifier: Entity] = [:]
    private var now: [ObjectIdentifier: Entity] = [:]
    /// How far ahead a predicted anchor is put, past the age of what the cameras saw: the time
    /// till framespace has drawn it and the displays show it. Where the viewer sees their hand by
    /// then is what it's to be on, so what the hand itself shows late comes off.
    private let ahead = 0.03

    /// The sync is at `e`, in an immersive space: one that follows something isn't shown until it's found.
    func visit(_ e: Entity) {
        guard let a = e.components[AnchoringComponent.self], !a.wants.isEmpty else { return }
        if e.following == nil {
            e.following = Following()
            Physics.shared.touch()
        }
        now[ObjectIdentifier(e)] = e
    }

    /// The sync has been everywhere.
    func visited() {
        for (k, e) in live where now[k] == nil { e.following = nil }
        let fresh = now.contains { live[$0.key] == nil }
        live = now
        now = [:]
        let wants = live.values.reduce(into: TrackingWants()) { $0.formUnion($1.components[AnchoringComponent.self]?.wants ?? []) }
        Tracking.shared.ask(self, wants) { Anchors.shared.move() }
        if fresh { move() }
    }

    func reset() {
        for e in live.values { e.following = nil }
        live = [:]
        now = [:]
    }

    /// Puts each where what it follows is by now.
    func move() {
        let time = DispatchTime.now().uptimeNanoseconds
        for e in live.values {
            guard let a = e.components[AnchoringComponent.self], let f = e.following else { continue }
            if a.trackingMode == .once && f.found { continue }
            let at = place(a, f, time)
            if let at {
                let l = Transform(matrix: (e.parent?.worldMatrix ?? matrix_identity_float4x4).inverse * at)
                if e.local != l { e.local = l }
            }
            if f.found != (at != nil) {
                f.found = at != nil
                RealitySync.touch()
                if let h = e as? HasAnchoring {
                    Events.shared.send(SceneEvents.AnchoredStateChanged(anchor: h, isAnchored: f.found), scene: e.contentRoot?.sceneId, source: e)
                }
            }
        }
    }

    /// Where what `a` follows is, in the immersive space.
    private func place(_ a: AnchoringComponent, _ f: Following, _ time: UInt64) -> simd_float4x4? {
        switch a.target {
        case .head: return Tracking.shared.head?.pose
        case .hand(let side, let location):
            guard let hands = Tracking.shared.hands, let hand = pick(side, hands, f) else { return nil }
            var m = pose(location, hand).matrix
            if a.trackingMode == .predicted {
                let age = time > hands.ns ? Double(time - hands.ns) / 1e9 : 0
                m.columns.3 += SIMD4(hand.carried(age + ahead - hands.late), 0)
            }
            return m
        default: return nil
        }
    }

    private func pick(_ side: AnchoringComponent.Target.Chirality, _ hands: TrackedHands, _ f: Following) -> TrackedHand? {
        switch side {
        case .left: return hands.left
        case .right: return hands.right
        case .either:   // the one it's on, while that's seen
            let hand = f.right == false ? hands.left ?? hands.right : hands.right ?? hands.left
            f.right = hand?.right
            return hand
        }
    }

    private func pose(_ location: AnchoringComponent.Target.HandLocation, _ hand: TrackedHand) -> JointPose {
        switch location {
        case .wrist: return hand[.wrist]
        case .palm: return hand.palm
        case .thumbTip: return hand[.thumbTip]
        case .indexFingerTip: return hand[.indexFingerTip]
        case .joint(let name): return hand[name.runtime]
        case .aboveHand: return JointPose(position: hand.palm.position + SIMD3(0, 0.1, 0), rotation: simd_quatf())   // upright, over it
        }
    }
}

// MARK: asking the viewer

/// Asks the viewer to let the app know where anchors are. Here an anchor follows a hand whether
/// the app has run one or not; what this asks and answers is what visionOS's does.
public final class SpatialTrackingSession: @unchecked Sendable {
    public struct Configuration: Sendable {
        public struct AnchorCapability: Hashable, Sendable {
            let name: String
            public static let hand = AnchorCapability(name: "hand"), world = AnchorCapability(name: "world"), plane = AnchorCapability(name: "plane")
            public static let image = AnchorCapability(name: "image"), object = AnchorCapability(name: "object"), face = AnchorCapability(name: "face")
        }
        public struct SceneUnderstandingCapability: Hashable, Sendable {
            let name: String
            public static let collision = SceneUnderstandingCapability(name: "collision"), physics = SceneUnderstandingCapability(name: "physics")
            public static let occlusion = SceneUnderstandingCapability(name: "occlusion"), shadow = SceneUnderstandingCapability(name: "shadow")
        }
        public var anchorCapabilities: Set<AnchorCapability>
        public var sceneUnderstandingCapabilities: Set<SceneUnderstandingCapability>
        public init(tracking: Set<AnchorCapability>, sceneUnderstanding: Set<SceneUnderstandingCapability> = []) {
            anchorCapabilities = tracking
            sceneUnderstandingCapabilities = sceneUnderstanding
        }
    }
    public struct UnapprovedCapabilities: Sendable {
        public let anchor: Set<Configuration.AnchorCapability>
        public let sceneUnderstanding: Set<Configuration.SceneUnderstandingCapability>
    }

    public init() {}

    /// What can't be had, or the viewer doesn't allow: nil when it all can.
    @MainActor public func run(_ c: Configuration) async -> UnapprovedCapabilities? {
        var no = c.anchorCapabilities.subtracting([.hand, .world])
        if c.anchorCapabilities.contains(.hand), await HandsPermission.shared.ask() != true { no.insert(.hand) }
        guard !no.isEmpty || !c.sceneUnderstandingCapabilities.isEmpty else { return nil }
        return UnapprovedCapabilities(anchor: no, sceneUnderstanding: c.sceneUnderstandingCapabilities)
    }
    @MainActor public func stop() async {}
}
