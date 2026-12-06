// Where an entity sits, as RealityKit has it: scale, then rotation, then translation, in its
// parent's space (metres, +y up). And BoundingBox, the box things are measured with.
import simd

public struct Transform: Component, Hashable, Sendable {
    public var scale: SIMD3<Float>
    public var rotation: simd_quatf
    public var translation: SIMD3<Float>

    public static let identity = Transform()

    public init() {
        scale = SIMD3(repeating: 1)
        rotation = simd_quatf()
        translation = .zero
    }
    public init(scale: SIMD3<Float> = SIMD3(repeating: 1), rotation: simd_quatf = simd_quatf(), translation: SIMD3<Float> = .zero) {
        self.scale = scale
        self.rotation = rotation
        self.translation = translation
    }
    /// Euler angles in radians, applied as RealityKit does: roll (z), then pitch (x), then yaw (y).
    public init(pitch: Float = 0, yaw: Float = 0, roll: Float = 0) {
        self.init(rotation: simd_quatf(angle: yaw, axis: SIMD3(0, 1, 0)) * simd_quatf(angle: pitch, axis: SIMD3(1, 0, 0))
                      * simd_quatf(angle: roll, axis: SIMD3(0, 0, 1)))
    }
    public init(matrix m: simd_float4x4) {
        let c0 = m.columns.0.xyz, c1 = m.columns.1.xyz, c2 = m.columns.2.xyz
        var s = SIMD3(simd.length(c0), simd.length(c1), simd.length(c2))
        if dot(cross(c0, c1), c2) < 0 { s.x = -s.x }
        let safe = SIMD3<Float>(s.x == 0 ? 1 : s.x, s.y == 0 ? 1 : s.y, s.z == 0 ? 1 : s.z)
        scale = s
        rotation = simd_quatf(simd_float3x3(c0 / safe.x, c1 / safe.y, c2 / safe.z)).normalized
        translation = m.columns.3.xyz
    }

    public var matrix: simd_float4x4 {
        get {
            let r = simd_float3x3(rotation)
            return simd_float4x4(SIMD4(r.columns.0 * scale.x, 0), SIMD4(r.columns.1 * scale.y, 0), SIMD4(r.columns.2 * scale.z, 0),
                                 SIMD4(translation, 1))
        }
        set { self = Transform(matrix: newValue) }
    }
}

/// An axis-aligned box. An empty one has min past max.
public struct BoundingBox: Hashable, Sendable {
    public var min: SIMD3<Float>
    public var max: SIMD3<Float>

    public static let empty = BoundingBox()

    public init() {
        min = SIMD3(repeating: .infinity)
        max = SIMD3(repeating: -.infinity)
    }
    public init(min: SIMD3<Float>, max: SIMD3<Float>) {
        self.min = min
        self.max = max
    }

    public var isEmpty: Bool { min.x > max.x || min.y > max.y || min.z > max.z }
    public var center: SIMD3<Float> { isEmpty ? .zero : (min + max) / 2 }
    public var extents: SIMD3<Float> { isEmpty ? .zero : max - min }
    public var boundingRadius: Float { simd.length(extents) / 2 }

    public func union(_ b: BoundingBox) -> BoundingBox {
        if isEmpty { return b }
        if b.isEmpty { return self }
        return BoundingBox(min: pointwiseMin(min, b.min), max: pointwiseMax(max, b.max))
    }
    public func union(_ p: SIMD3<Float>) -> BoundingBox {
        isEmpty ? BoundingBox(min: p, max: p) : BoundingBox(min: pointwiseMin(min, p), max: pointwiseMax(max, p))
    }
    public mutating func formUnion(_ b: BoundingBox) { self = union(b) }
    public mutating func formUnion(_ p: SIMD3<Float>) { self = union(p) }
    public func contains(_ p: SIMD3<Float>) -> Bool { !isEmpty && all(p .>= min) && all(p .<= max) }
    public func intersects(_ b: BoundingBox) -> Bool { !isEmpty && !b.isEmpty && all(min .<= b.max) && all(b.min .<= max) }

    /// The box round this one's eight corners moved by `m`.
    public func transformed(by m: simd_float4x4) -> BoundingBox {
        guard !isEmpty else { return self }
        var out = BoundingBox()
        for i in 0..<8 {
            let c = SIMD3(i & 1 == 0 ? min.x : max.x, i & 2 == 0 ? min.y : max.y, i & 4 == 0 ? min.z : max.z)
            out.formUnion((m * SIMD4(c, 1)).xyz)
        }
        return out
    }
}
