import Foundation

/// Work in metres at a point partway along the rod. The short history lets
/// the player lift the rod, pause, then flick without releasing the grip.
package struct RodMotion {
    private typealias V = SIMD3<Float>
    private var samples: [(Float, V)] = []
    private var clock: Float = 0
    private var lastTwitch: V?
    package private(set) var steering: Float = 0
    package private(set) var twitch: Float = 0

    package init() {}

    package mutating func move(dt: Float, grip: SIMD3<Float>, aim: SIMD3<Float>,
                               top: SIMD3<Float>) -> SIMD3<Float>? {
        clock += dt
        let point = grip + aim * 0.55
        let side = aim.x + top.x * 0.65
        steering += (side - steering) * min(1, dt * 24)
        twitch = 0
        if let lastTwitch {
            let d = point - lastTwitch
            let travel = sqrt(d.x*d.x + d.y*d.y + d.z*d.z)
            if travel > 0.018 {
                self.lastTwitch = point
                if travel < 0.45 { twitch = travel * 0.45 }
            }
        } else { lastTwitch = point }
        samples.removeAll { clock - $0.0 > 0.23 }
        samples.append((clock, point))
        guard aim.z < -0.28 else { return nil }
        // Measure the forward part only. Including the pause or backswing
        // would give a hard snap and a gentle cast the same range.
        for (time, start) in samples.reversed() where clock - time >= 0.03 {
            let stroke = point - start
            let reach = max(-stroke.y, -stroke.z)
            guard reach >= 0.07 else { continue }
            guard reach < 0.60 else { break }
            let speed = reach / max(0.055, clock - time)
            let power = min(0.24, 0.045 + 0.13 * speed)
            return [aim.x * 0.32 + stroke.x * 0.25, 0, -power]
        }
        return nil
    }
}
