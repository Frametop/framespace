// A hand's joints as visionOS has them: 27 (ARKit's HandSkeleton.JointName), made from framespace's
// 21 (ft_hand). The ones the cameras' hand model doesn't have are worked out: each finger's
// metacarpal joint sits a fifth of the way from the wrist to its knuckle, as SteamVR's hands have
// it (Frametop's pointer/driver/hands/skeleton.h), and the forearm runs to the guessed elbow.
//
// framespace's joints have OpenXR's axes: -z along the bone toward the fingertip, +y out of the back
// of the hand. visionOS's differ, and from hand to hand: with the arms held out to the sides,
// palms down, in a T, a right hand's joints have +x back up the arm, +y up; a left hand's are the
// same turned half round, so its +x runs out along the fingers and its +y out of the palm. Apple's
// pages don't say so: it's from an answer on its forums (developer.apple.com/forums/thread/752795).
import CFTSpace
import Foundation
import simd

/// A hand's joints, in visionOS's order.
package enum HandJoint: Int, CaseIterable, Sendable {
    case wrist
    case thumbKnuckle, thumbIntermediateBase, thumbIntermediateTip, thumbTip
    case indexFingerMetacarpal, indexFingerKnuckle, indexFingerIntermediateBase, indexFingerIntermediateTip, indexFingerTip
    case middleFingerMetacarpal, middleFingerKnuckle, middleFingerIntermediateBase, middleFingerIntermediateTip, middleFingerTip
    case ringFingerMetacarpal, ringFingerKnuckle, ringFingerIntermediateBase, ringFingerIntermediateTip, ringFingerTip
    case littleFingerMetacarpal, littleFingerKnuckle, littleFingerIntermediateBase, littleFingerIntermediateTip, littleFingerTip
    case forearmWrist, forearmArm

    /// The joint before it, toward the elbow: none for the wrist.
    package var parent: HandJoint? {
        switch self {
        case .wrist: return nil
        case .thumbKnuckle, .indexFingerMetacarpal, .middleFingerMetacarpal, .ringFingerMetacarpal, .littleFingerMetacarpal, .forearmWrist:
            return .wrist
        default: return HandJoint(rawValue: rawValue - 1)
        }
    }
}

/// Where a joint is, and its turn, visionOS's way round.
package struct JointPose: Sendable, Equatable {
    package var position: SIMD3<Float>
    package var rotation: simd_quatf
    package init(position: SIMD3<Float>, rotation: simd_quatf) {
        self.position = position
        self.rotation = rotation
    }

    package var matrix: simd_float4x4 {
        let r = simd_float3x3(rotation)
        return simd_float4x4(SIMD4(r.columns.0, 0), SIMD4(r.columns.1, 0), SIMD4(r.columns.2, 0), SIMD4(position, 1))
    }
}

/// A hand the cameras see.
package struct TrackedHand: Sendable {
    package let right: Bool
    /// The palm's, metres a second.
    package let velocity: SIMD3<Float>
    /// In HandJoint's order, in the immersive space.
    package let joints: [JointPose]
    /// The middle of the palm: the joints' axes, the wrist's turn.
    package let palm: JointPose

    package subscript(_ j: HandJoint) -> JointPose { joints[j.rawValue] }

    /// How much further on its way it is `seconds` after it was seen. As Frametop's own hands are
    /// carried on (hands/frametop/fh_predict.h, Carry): a hand that's nearly still isn't, the
    /// motion dies away, and it's never carried on for longer than 120 ms.
    package func carried(_ seconds: Double) -> SIMD3<Float> {
        let still: Float = 0.05, settle = 0.3
        let believed = Swift.min(Swift.max((length(velocity) - still) / still, 0), 1)
        let lead = settle * (1 - exp(-Swift.min(Swift.max(seconds, 0), 0.12) / settle))
        return velocity * believed * Float(lead)
    }

    /// The turn from framespace's axes to visionOS's.
    package static func axes(right: Bool) -> simd_quatf {
        let h = Float(0.5).squareRoot()
        return right ? simd_quatf(ix: 0, iy: -h, iz: 0, r: h) : simd_quatf(ix: h, iy: 0, iz: -h, r: 0)
    }

    /// framespace's axes for a bone that runs `along`, with the back of the hand toward `up`.
    private static func bone(_ along: SIMD3<Float>, up: SIMD3<Float>) -> simd_quatf? {
        guard length(along) > 1e-5 else { return nil }
        let z = -normalize(along), x = cross(up, z)
        guard length(x) > 1e-5 else { return nil }
        let nx = normalize(x)
        return simd_quatf(simd_float3x3(nx, cross(z, nx), z)).normalized
    }

    /// nil when framespace says it isn't seen.
    package init?(_ h: ft_hand, right: Bool) {
        guard h.tracked != 0 else { return nil }
        var h = h
        let raw: [ft_joint] = withUnsafeBytes(of: &h.joint) { Array($0.bindMemory(to: ft_joint.self)) }
        let at = raw.map { SIMD3($0.p.0, $0.p.1, $0.p.2) }
        let turn = raw.map { simd_quatf(ix: $0.q.0, iy: $0.q.1, iz: $0.q.2, r: $0.q.3) }
        let fix = TrackedHand.axes(right: right)
        let wrist = at[0], back = turn[0].act(SIMD3(0, 1, 0))
        func pose(_ i: Int) -> JointPose { JointPose(position: at[i], rotation: turn[i] * fix) }

        var out = [pose(0), pose(1), pose(2), pose(3), pose(4)]
        for knuckle in stride(from: 5, through: 17, by: 4) {
            let q = TrackedHand.bone(at[knuckle] - wrist, up: back) ?? turn[0]
            out.append(JointPose(position: wrist + (at[knuckle] - wrist) * 0.2, rotation: q * fix))
            out += [pose(knuckle), pose(knuckle + 1), pose(knuckle + 2), pose(knuckle + 3)]
        }
        let elbow = SIMD3(h.elbow.0, h.elbow.1, h.elbow.2)
        let arm = (TrackedHand.bone(wrist - elbow, up: back) ?? turn[0]) * fix
        out += [JointPose(position: wrist, rotation: arm), JointPose(position: elbow, rotation: arm)]
        joints = out
        palm = JointPose(position: (wrist + at[9]) / 2, rotation: turn[0] * fix)
        velocity = SIMD3(h.velocity.0, h.velocity.1, h.velocity.2)
        self.right = right
    }
}
