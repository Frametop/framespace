import Foundation
import RealityKit

/// The rules of holding a thing between a thumb and a finger, with no entities in them: where
/// fingertips are on a thing's box, and when they've let it go. Lengths are in metres.
enum Grip {
    /// How near a thing's side a fingertip's middle is, to be on it.
    static let touching: Float = 0.018
    /// A fingertip this near a thing's core (`out`) isn't on a side of it.
    static let middle: Float = 0.004
    /// They let it go once they're this much farther apart than they've been, and off its sides.
    /// Nothing's there for real to stop them, so they close to a centimetre, and held there the
    /// cameras have them wander by three.
    static let opening: Float = 0.014
    /// How much wider than the thing they are, to be off its sides.
    static let clear: Float = 0.003
    /// A thumb and a finger that come this close go through things, and till they're this far
    /// apart again.
    static let closing: Float = 0.035, closed: Float = 0.045
    /// How far from a pinch the hand that made it is, at the most.
    static let reach: Float = 0.08
    /// A hand that isn't seen for this long drops what it held between its fingers.
    static let lost: TimeInterval = 0.5
    /// For how long a hand goes through things once it has let one go.
    static let through: TimeInterval = 0.3

    /// From the box's core out to a point, in the box's own space, its middle at the origin. The
    /// core is what's left of the box with its narrowest half taken off every side: a cube's is
    /// its middle, a book's a sheet between its covers. Which way this runs is the side of the
    /// box the point is on, wherever along a long box it is.
    static func out(_ p: SIMD3<Float>, box size: SIMD3<Float>) -> SIMD3<Float> {
        let half = size / 2, core = half - SIMD3<Float>(repeating: half.min())
        return p - p.clamped(lowerBound: -core, upperBound: core)
    }

    /// Whether a point is on a box `size` across.
    static func on(_ p: SIMD3<Float>, box size: SIMD3<Float>) -> Bool {
        let beyond = simd_max(simd_abs(p) - size / 2, SIMD3<Float>.zero)
        return simd_length(beyond) < touching && simd_length(out(p, box: size)) > middle
    }

    /// Whether a thumb and a fingertip hold the box: each is on it, on sides that face apart.
    static func holds(thumb: SIMD3<Float>, tip: SIMD3<Float>, box size: SIMD3<Float>) -> Bool {
        guard on(thumb, box: size), on(tip, box: size) else { return false }
        return simd_dot(simd_normalize(out(thumb, box: size)), simd_normalize(out(tip, box: size))) < -0.4
    }

    /// How wide the box is between the sides they hold it by: along the axis of its own that
    /// runs nearest from the one side to the other.
    static func width(thumb: SIMD3<Float>, tip: SIMD3<Float>, box size: SIMD3<Float>) -> Float {
        let across = simd_abs(out(tip, box: size) - out(thumb, box: size))
        if across.x >= across.y && across.x >= across.z { return size.x }
        return across.y >= across.z ? size.y : size.z
    }

    /// Whether fingers `apart` have let go of a thing `width` wide that they've held `least`
    /// apart at the least.
    static func opened(apart: Float, least: Float, width: Float) -> Bool {
        apart > max(least + opening, width + clear)
    }

    /// Whether a thumb and a finger `apart` are about to pinch, or pinch still (`before`).
    static func pinches(apart: Float, before: Bool) -> Bool {
        apart < (before ? closed : closing)
    }
}
