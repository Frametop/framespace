// How fast a drag is going, from where it's lately been (DragGesture.Value.velocity).
import Dispatch

struct DragPace {
    private var trail: [(time: UInt64, at: Point3D)] = []
    /// How far back it looks: long enough to even out the hand's shake, short enough to be how it ends.
    private static let window: UInt64 = 80_000_000

    /// It's `at` there at `time`: its speed, points a second.
    mutating func at(_ at: Point3D, time: UInt64 = DispatchTime.now().uptimeNanoseconds) -> Vector3D {
        trail.append((time, at))
        while let first = trail.first, trail.count > 2, time - first.time > Self.window { trail.removeFirst() }
        // (nothing for a while: it had stopped)
        guard let first = trail.first, time > first.time, time - first.time <= Self.window * 2 else { return .zero }
        return (at - first.at) / (Double(time - first.time) / 1e9)
    }
}
