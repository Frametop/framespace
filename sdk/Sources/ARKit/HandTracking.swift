// The hands: where each joint is, as the cameras see them (about 30 to 60 times a second).
// An anchor's origin is its wrist joint, and its joints are told in that space, as on visionOS
// (HandJoints.swift says which way their axes run).
import Foundation
import FTSpaceRuntime
import simd

public struct HandSkeleton: Sendable {
    public enum JointName: String, CaseIterable, Hashable, Sendable, CustomStringConvertible {
        case wrist
        case thumbKnuckle, thumbIntermediateBase, thumbIntermediateTip, thumbTip
        case indexFingerMetacarpal, indexFingerKnuckle, indexFingerIntermediateBase, indexFingerIntermediateTip, indexFingerTip
        case middleFingerMetacarpal, middleFingerKnuckle, middleFingerIntermediateBase, middleFingerIntermediateTip, middleFingerTip
        case ringFingerMetacarpal, ringFingerKnuckle, ringFingerIntermediateBase, ringFingerIntermediateTip, ringFingerTip
        case littleFingerMetacarpal, littleFingerKnuckle, littleFingerIntermediateBase, littleFingerIntermediateTip, littleFingerTip
        case forearmWrist, forearmArm

        public var description: String { rawValue }
        /// The runtime's, which are in the same order.
        private static let all = Dictionary(uniqueKeysWithValues: zip(allCases, HandJoint.allCases))
        package var runtime: HandJoint { JointName.all[self]! }
        fileprivate static let names = Dictionary(uniqueKeysWithValues: zip(HandJoint.allCases, allCases))
    }

    public struct Joint: Sendable, Identifiable {
        public let name: JointName
        public let isTracked: Bool
        /// The joint's space -> the hand anchor's.
        public let anchorFromJointTransform: simd_float4x4
        /// ...and -> the space of the joint before it, toward the elbow.
        public let parentFromJointTransform: simd_float4x4
        public var id: JointName { name }
    }

    private let joints: [Joint]

    init(_ h: TrackedHand, tracked: Bool) {
        let toAnchor = h[.wrist].matrix.inverse
        joints = HandJoint.allCases.map { j in
            let at = h[j].matrix
            let parent = j.parent.map { h[$0].matrix.inverse } ?? toAnchor
            return Joint(name: JointName.names[j]!, isTracked: tracked, anchorFromJointTransform: toAnchor * at, parentFromJointTransform: parent * at)
        }
    }

    public var allJoints: [Joint] { joints }
    public func joint(_ name: JointName) -> Joint { joints[name.runtime.rawValue] }
}

public struct HandAnchor: TrackableAnchor {
    public enum Chirality: Hashable, Sendable, CustomStringConvertible {
        case left, right
        public var description: String { self == .left ? "left" : "right" }
    }

    public let id: UUID
    public let chirality: Chirality
    public let isTracked: Bool
    public let originFromAnchorTransform: simd_float4x4
    public let handSkeleton: HandSkeleton?
    /// The palm's, metres a second: how far on it is at a time asked for (handAnchors(at:)).
    let velocity: SIMD3<Float>
    let seen: TimeInterval

    init(id: UUID, _ h: TrackedHand, at seen: TimeInterval) {
        self.id = id
        chirality = h.right ? .right : .left
        isTracked = true
        originFromAnchorTransform = h[.wrist].matrix
        handSkeleton = HandSkeleton(h, tracked: true)
        velocity = h.velocity
        self.seen = seen
    }
    private init(_ a: HandAnchor, isTracked: Bool, moved: SIMD3<Float> = .zero) {
        id = a.id
        chirality = a.chirality
        self.isTracked = isTracked
        var m = a.originFromAnchorTransform
        m.columns.3 += SIMD4(moved, 0)
        originFromAnchorTransform = m
        handSkeleton = a.handSkeleton
        velocity = a.velocity
        seen = a.seen
    }

    /// The same hand, gone from sight.
    var lost: HandAnchor { HandAnchor(self, isTracked: false) }
    /// The same hand at `time`, carried on the way it was going: 50 ms of it at the most.
    func at(_ time: TimeInterval) -> HandAnchor {
        guard isTracked else { return self }
        return HandAnchor(self, isTracked: true, moved: velocity * Float(Swift.min(Swift.max(time - seen, 0), 0.05)))
    }
}

public final class HandTrackingProvider: RunnableProvider, @unchecked Sendable {
    public static var isSupported: Bool { true }
    public static var requiredAuthorizations: [ARKitSession.AuthorizationType] { [.handTracking] }

    private let current = Locked<DataProviderState>(.initialized)
    private let latest = Locked<(left: HandAnchor?, right: HandAnchor?)>((nil, nil))
    private let feed = Feed<AnchorUpdate<HandAnchor>>()
    private let leftID = UUID(), rightID = UUID()

    public init() {}

    public var state: DataProviderState { current.read() }
    public var anchorUpdates: AnchorUpdateSequence<HandAnchor> { AnchorUpdateSequence(feed: feed) }
    public var latestAnchors: (leftHand: HandAnchor?, rightHand: HandAnchor?) {
        let l = latest.read()
        return (l.left, l.right)
    }
    /// The hands at `timestamp` (seconds, as CACurrentMediaTime counts), a little ahead of now:
    /// where they'll be when a frame that's being made shows.
    public func handAnchors(at timestamp: TimeInterval) -> (leftHand: HandAnchor?, rightHand: HandAnchor?) {
        let l = latest.read()
        return (l.left?.at(timestamp), l.right?.at(timestamp))
    }

    @MainActor func start() {
        guard state != .stopped else { return }
        current.write(.running)
        Tracking.shared.ask(self, .hands) { [weak self] in self?.heard() }
    }
    @MainActor func stop() {
        current.write(.stopped)
        Tracking.shared.ask(self, [])
        feed.finish()
    }

    @MainActor private func heard() {
        let before = latest.read(), hands = Tracking.shared.hands
        // the head moved, not the hands
        if let hands, seconds(hands.ns) == Swift.max(before.left?.seen ?? 0, before.right?.seen ?? 0),
           (before.left?.isTracked ?? false) == (hands.left != nil), (before.right?.isTracked ?? false) == (hands.right != nil) { return }
        let left = one(before.left, hands?.left, hands, leftID), right = one(before.right, hands?.right, hands, rightID)
        latest.write((left, right))
    }

    /// One hand's anchor now, its change told.
    private func one(_ before: HandAnchor?, _ now: TrackedHand?, _ hands: TrackedHands?, _ id: UUID) -> HandAnchor? {
        guard let hands else {   // the immersive space closed
            if let before { feed.send(AnchorUpdate(anchor: before.lost, timestamp: before.seen, event: .removed)) }
            return nil
        }
        let when = seconds(hands.ns)
        if let now {
            let a = HandAnchor(id: id, now, at: when)
            feed.send(AnchorUpdate(anchor: a, timestamp: when, event: before == nil ? .added : .updated))
            return a
        }
        guard let before, before.isTracked else { return before }
        feed.send(AnchorUpdate(anchor: before.lost, timestamp: when, event: .updated))
        return before.lost
    }
}
