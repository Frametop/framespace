// Sample only spatial poses between state changes. Rebuilding the view on every
// tick would also re-evaluate arbitrary app code (including random axes).
import Foundation

public enum Edge3D: Int8, CaseIterable, Sendable {
    case top, leading, bottom, trailing, front, back
    public struct Set: OptionSet, Sendable {
        public let rawValue: Int8
        public init(rawValue: Int8) { self.rawValue = rawValue }
        public init(_ edge: Edge3D) { rawValue = 1 << edge.rawValue }
        public static let top = Set(.top), leading = Set(.leading), bottom = Set(.bottom), trailing = Set(.trailing)
        public static let front = Set(.front), back = Set(.back)
        public static let horizontal: Set = [.leading, .trailing], vertical: Set = [.top, .bottom], depth: Set = [.front, .back]
        public static let all: Set = [.horizontal, .vertical, .depth]
    }
}

private final class Previous<V> {
    var value: V
    init(_ value: V) { self.value = value }
}

struct AnimatedValue<V: Equatable>: ViewModifier, PrimitiveModifier {
    typealias Body = Never
    let animation: Animation?
    let value: V
    func makeNode(content: (BuildContext) -> Node, _ ctx: BuildContext) -> Node {
        let last = ctx.window.keep(ctx.path + "#animation") { Previous(value) }
        var inner = ctx
        if last.value != value {
            last.value = value
            inner.animation = animation
        }
        return content(inner)
    }
}

final class SpatialTrack {
    private var start = 0.0, from: Double, target: Double
    private var curve = Animation()
    private(set) var axis: RotationAxis3D
    init(_ value: Double, axis: RotationAxis3D = .x) {
        from = value
        target = value
        self.axis = axis
    }
    func set(_ value: Double, axis: RotationAxis3D = .x, animation: Animation?, now: Double) {
        if value == target {
            if !moving(now) { self.axis = axis }
            return
        }
        from = sample(now)
        self.axis = axis
        target = value
        start = now
        curve = animation ?? Animation()
    }
    func moving(_ now: Double) -> Bool { now - start < curve.duration }
    func sample(_ now: Double) -> Double {
        guard moving(now), curve.duration > 0 else { return target }
        let t = max(0, (now - start) / curve.duration)
        // A damped spring approximation. The envelope reaches zero at the deadline.
        let progress = 1 - pow(1 - t, 4) * cos(t * curve.frequency)
        return from + (target - from) * progress
    }
}

extension View {
    func spatialEffect(_ value: Double, axis: RotationAxis3D = .x,
                       apply: @escaping (inout HostPose, Double, RotationAxis3D) -> Void) -> some View {
        node(wrap: { n, ctx in
            let track = ctx.window.keep(ctx.path + "#pose") { SpatialTrack(value, axis: axis) }
            track.set(value, axis: axis, animation: ctx.animation, now: ProcessInfo.processInfo.systemUptime)
            return PoseNode(n) { pose in
                pose.effects.append { now, sampled in
                    apply(&sampled, track.sample(now), track.axis)
                    return track.moving(now)
                }
            }
        })
    }

    public func padding3D(_ edges: Edge3D.Set = .all, _ length: CGFloat? = nil) -> some View {
        let distance = Double(length ?? 16)
        let shift = ((edges.contains(.back) ? distance : 0) - (edges.contains(.front) ? distance : 0)) / 2
        return padding(Edge.Set(rawValue: edges.rawValue & Edge.Set.all.rawValue), length)
            .spatialEffect(shift) { pose, amount, _ in pose.shift += amount }
    }
}
