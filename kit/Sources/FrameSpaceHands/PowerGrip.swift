import Foundation
import RealityKit

/// A tool can stay in a closed hand even when the thumb is hidden. Compare
/// each finger's span to its own length so both hands use the same test.
struct PowerGrip {
    enum Shape { case closed, uncertain, open }

    static func shape(_ spans: [Float], apart: Float) -> Shape {
        if spans.filter({ $0 < 0.82 }).count >= 3 { return .closed }
        if apart > 0.062 && spans.filter({ $0 > 0.94 }).count >= 3 { return .open }
        return .uncertain
    }

    static func near(_ p: SIMD3<Float>, box: SIMD3<Float>) -> Bool {
        simd_length(simd_max(simd_abs(p) - box / 2, .zero)) < 0.065
    }

    private var opening: TimeInterval = 0
    private var missing: TimeInterval = 0

    /// Missing samples are not evidence of opening. Leave enough time to
    /// bring a hand back into view after winding up for a cast.
    mutating func release(_ shape: Shape?, dt: TimeInterval) -> Bool {
        missing = shape == nil ? missing + dt : 0
        opening = shape == .open ? opening + min(dt, 0.08) : 0
        return opening >= 0.24 || missing >= 2
    }
}
