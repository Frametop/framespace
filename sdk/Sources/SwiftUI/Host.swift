// Where 3D content sits in a window: a RealityView's or a Model3D's frame, as SwiftUI lays it
// out, given to RealityKit (which owns the entities) as a place in the scene. RealityKit's
// content space is metres, y up: its origin is the frame's middle, on the window's glass (or,
// in a volume, at the volume's middle), as visionOS has it.
import simd

/// 3D content in a window, kept by the window under its view's place in the tree.
@MainActor package protocol SpatialHost: AnyObject {
    /// Where it is now, after each layout.
    func place(_ p: HostPlacement)
    /// Its view went: take its entities out.
    func remove()
    /// Whether `entity` (from an event) is part of its content.
    func owns(_ entity: AnyObject) -> Bool
    /// Whether `entity` takes input from a hand at it (`direct`), or from afar.
    func takes(_ entity: AnyObject, direct: Bool) -> Bool
}

/// A 3D host's place: its frame in the window, and the way between its view's local space
/// (points, y down, z out from its back) and its content space (metres, y up).
package struct HostPlacement {
    package let scene: UInt32
    /// The content space's origin in the scene's space, metres.
    package let origin: SIMD3<Float>
    /// Its frame, points: width, height and depth.
    package let size: Size3D
    /// The content origin's depth in the view's local space, points: 0 on a window's glass,
    /// half the depth in a volume.
    package let zOrigin: Double
    /// How the modifiers round its view turn and scale it.
    package let pose: HostPose

    package func content(_ p: Point3D) -> SIMD3<Float> {
        SIMD3(Float((p.x - size.width / 2) / pointsPerMeter), Float(-(p.y - size.height / 2) / pointsPerMeter),
              Float((p.z - zOrigin) / pointsPerMeter))
    }
    package func local(_ c: SIMD3<Float>) -> Point3D {
        Point3D(x: Double(c.x) * pointsPerMeter + size.width / 2, y: size.height / 2 - Double(c.y) * pointsPerMeter,
                z: Double(c.z) * pointsPerMeter + zOrigin)
    }
    /// A point in the scene's space, in the view's local space.
    package func local(scene p: SIMD3<Float>) -> Point3D { local(p - origin) }
}

/// The node of a RealityView or a Model3D: as big as it's offered (or its ideal size when
/// asked for that), and its host placed in it.
package final class HostNode: Node {
    let host: SpatialHost
    let ideal: () -> CGSize?
    package init(_ host: SpatialHost, ideal: @escaping () -> CGSize? = { nil }) {
        self.host = host
        self.ideal = ideal
        super.init()
    }
    package override func measure(_ p: Proposal) -> CGSize {
        let i = ideal()
        func pick(_ v: Double?, _ fallback: CGFloat?) -> Double {
            if let v, v.isFinite { return v }
            return fallback.map { Double($0) } ?? 10
        }
        return CGSize(width: pick(p.width, i?.width), height: pick(p.height, i?.height))
    }
    package override func collect(_ c: Collector) { c.host(host, frame: frame) }
}
