import Foundation

/// Measure winding around the axle. Ignore passes through the hub, tracking
/// jumps and small reversals. A sustained turn works in either direction.
package struct Crank {
    private var previous: Float?
    private var arc: Float = 0

    package init() {}

    package mutating func turn(x: Float, y: Float) -> Float {
        guard (0.023...0.19).contains(hypot(x, y)) else {
            self = Crank()
            return 0
        }
        let angle = atan2(y, x)
        defer { previous = angle }
        guard let previous else { return 0 }
        let delta = atan2(sin(angle - previous), cos(angle - previous))
        guard abs(delta) < .pi * 0.6 else { arc = 0; return 0 }
        arc += delta
        guard abs(arc) >= .pi / 2 else { return 0 }
        let step: Float = arc > 0 ? .pi / 2 : -.pi / 2
        arc -= step
        return 0.25
    }
}
