// Turning and scaling 3D content (.rotation3DEffect, .scaleEffect), its depth (.frame(depth:))
// and .position. A turn or a scale is of a RealityView's or Model3D's content, about the middle
// of its view; flat views keep facing the viewer at their own size.
import simd

/// An axis to turn about, in SwiftUI's space: x right, y down, z towards the viewer.
public struct RotationAxis3D: Hashable, Sendable {
    public var x: Double, y: Double, z: Double
    public init(x: Double = 0, y: Double = 0, z: Double = 0) { self.x = x; self.y = y; self.z = z }
    public static let x = RotationAxis3D(x: 1), y = RotationAxis3D(y: 1), z = RotationAxis3D(z: 1)
    public static let xy = RotationAxis3D(x: 1, y: 1), yz = RotationAxis3D(y: 1, z: 1), xz = RotationAxis3D(x: 1, z: 1)
    public static let xyz = RotationAxis3D(x: 1, y: 1, z: 1)
}

public struct EulerAngles: Hashable, Sendable {
    public enum Order: Hashable, Sendable { case xyz, zxy }
    public var angles: SIMD3<Double>
    public var order: Order
    public init(angles: SIMD3<Double>, order: Order) { self.angles = angles; self.order = order }
    public init(x: Angle = .zero, y: Angle = .zero, z: Angle = .zero, order: Order) {
        self.init(angles: SIMD3(x.radians, y.radians, z.radians), order: order)
    }
}

/// A turn in 3D.
public struct Rotation3D: Hashable, Sendable {
    /// x, y, z and w.
    private var q: SIMD4<Double>
    public static let identity = Rotation3D()
    public init() { q = SIMD4(0, 0, 0, 1) }
    private init(_ q: simd_quatf) { self.q = SIMD4(Double(q.imag.x), Double(q.imag.y), Double(q.imag.z), Double(q.real)) }
    public init(angle: Angle, axis: RotationAxis3D) {
        let v = SIMD3<Double>(axis.x, axis.y, axis.z), l = simd.length(v)
        let a = l > 0 ? v / l : SIMD3(0, 1, 0), s = sin(angle.radians / 2)
        q = SIMD4(a.x * s, a.y * s, a.z * s, cos(angle.radians / 2))
    }
    public init(eulerAngles e: EulerAngles) {
        let x = Rotation3D(angle: .radians(e.angles.x), axis: .x).quat, y = Rotation3D(angle: .radians(e.angles.y), axis: .y).quat
        let z = Rotation3D(angle: .radians(e.angles.z), axis: .z).quat
        self.init(e.order == .xyz ? x * y * z : z * x * y)
    }
    private var quat: simd_quatf { simd_quatf(ix: Float(q.x), iy: Float(q.y), iz: Float(q.z), r: Float(q.w)) }
    public var angle: Angle { .radians(2 * acos(max(-1, min(1, q.w)))) }
    /// The same turn in RealityKit's space, whose y runs up.
    var content: simd_quatf { simd_quatf(ix: Float(-q.x), iy: Float(q.y), iz: Float(-q.z), r: Float(q.w)) }
}

/// How 3D content is turned, scaled and faded by the modifiers round it.
package struct HostPose {
    package var rotation = simd_quatf(ix: 0, iy: 0, iz: 0, r: 1)
    package var scale: Float = 1
    package var opacity: Float = 1
    var shift = 0.0
    var effects: [(Double, inout HostPose) -> Bool] = []
    /// Its view's depth, points, when .frame(depth:) gave it one.
    package var depth: Double?
    package init() {}
}

/// A change of pose for the 3D content in its child.
final class PoseNode: Node {
    let change: (inout HostPose) -> Void
    init(_ child: Node, _ change: @escaping (inout HostPose) -> Void) {
        self.change = change
        super.init(child)
    }
    package override func collect(_ c: Collector) {
        let was = c.pose
        change(&c.pose)
        super.collect(c)
        c.pose = was
    }
}

/// .position: takes all it's offered, with its child's middle at a point in it.
final class PositionNode: Node {
    let x: Double, y: Double
    init(x: Double, y: Double, _ child: Node) {
        self.x = x
        self.y = y
        super.init(child)
    }
    package override func measure(_ p: Proposal) -> CGSize {
        let s = children[0].size(p)
        return CGSize(width: p.width.flatMap { $0.isFinite ? $0 : nil } ?? Double(s.width), height: p.height.flatMap { $0.isFinite ? $0 : nil } ?? Double(s.height))
    }
    package override func place(_ f: CGRect) {
        frame = f
        let s = children[0].size(Proposal(f.size))
        children[0].place(CGRect(x: Double(f.minX) + x - Double(s.width) / 2, y: Double(f.minY) + y - Double(s.height) / 2,
                                 width: Double(s.width), height: Double(s.height)))
    }
}

extension View {
    public func rotation3DEffect(_ rotation: Rotation3D, anchor: UnitPoint3D = .center) -> some View {
        node(wrap: { n, _ in PoseNode(n) {
            $0.effects.append { _, pose in pose.rotation = pose.rotation * rotation.content; return false }
        } })
    }
    public func rotation3DEffect(_ angle: Angle, axis: RotationAxis3D, anchor: UnitPoint3D = .center) -> some View {
        spatialEffect(angle.radians, axis: axis) { pose, radians, axis in
            pose.rotation = pose.rotation * Rotation3D(angle: .radians(radians), axis: axis).content
        }
    }
    public func rotation3DEffect(_ angle: Angle, axis: (x: CGFloat, y: CGFloat, z: CGFloat), anchor: UnitPoint3D = .center) -> some View {
        rotation3DEffect(angle, axis: RotationAxis3D(x: Double(axis.x), y: Double(axis.y), z: Double(axis.z)), anchor: anchor)
    }
    public func scaleEffect(_ s: CGFloat, anchor: UnitPoint = .center) -> some View {
        spatialEffect(Double(s)) { pose, amount, _ in pose.scale *= Float(amount) }
    }
    /// The depth its 3D content fits in, standing out from the view's back.
    public func frame(depth: CGFloat?, alignment: DepthAlignment = .center) -> some View {
        node(wrap: { n, _ in PoseNode(n) { if let depth { $0.depth = Double(depth) } } })
    }
    public func position(x: CGFloat = 0, y: CGFloat = 0) -> some View {
        node(wrap: { n, _ in PositionNode(x: Double(x), y: Double(y), n) })
    }
    public func position(_ p: CGPoint) -> some View { position(x: p.x, y: p.y) }
}
