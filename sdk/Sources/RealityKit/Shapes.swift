// Collision shapes. A ShapeResource is hit by taps as the box round it, or the ball or capsule
// that fits it, which framespace knows (Sync.swift); physics has what it really is, where it
// really is (Physics.swift).
import ARKit
import simd

/// A shape for collision and input.
public final class ShapeResource: @unchecked Sendable {
    /// What of the box taps hit: all of it; the ball or the upright capsule that fits it; or a
    /// model's own triangles.
    enum Kind { case box, ball, capsule, mesh(MeshResource) }
    /// What physics has it as, round its own middle.
    enum Solid {
        case box(SIMD3<Float>)                        // half its width, height and depth
        case ball(Float)                              // its radius
        case capsule(radius: Float, half: Float)      // half the length of its straight part
        case hull([Float])                            // round these points
        case mesh([Float], [UInt32])
    }
    public let bounds: BoundingBox
    let kind: Kind
    let solid: Solid
    /// Where its solid is.
    let turn: simd_quatf, at: SIMD3<Float>

    init(_ bounds: BoundingBox, _ kind: Kind = .box, _ solid: Solid? = nil, turn: simd_quatf = simd_quatf(), at: SIMD3<Float>? = nil) {
        self.bounds = bounds
        self.kind = kind
        let half = bounds.extents / 2
        switch (solid, kind) {
        case (let s?, _): self.solid = s
        case (nil, .box): self.solid = .box(half)
        case (nil, .ball): self.solid = .ball(half.max())
        case (nil, .capsule):
            let r = Swift.max(half.x, half.z)
            self.solid = .capsule(radius: r, half: Swift.max(half.y - r, 0))
        case (nil, .mesh(let m)): self.solid = .mesh(m.positions, m.indices)
        }
        self.turn = turn
        // (a box, a ball or a capsule is round its own middle; points are where they are)
        if let at {
            self.at = at
        } else {
            switch self.solid {
            case .hull, .mesh: self.at = .zero
            default: self.at = bounds.center
            }
        }
    }
    /// One round all of `mesh`: the ball it is, or its box.
    convenience init(round mesh: MeshResource) { self.init(mesh.bounds, mesh.ball ? .ball : .box) }

    public static func generateBox(size: SIMD3<Float>) -> ShapeResource { ShapeResource(BoundingBox(min: -size / 2, max: size / 2)) }
    public static func generateBox(width: Float, height: Float, depth: Float) -> ShapeResource { generateBox(size: SIMD3(width, height, depth)) }
    public static func generateSphere(radius: Float) -> ShapeResource {
        ShapeResource(BoundingBox(min: SIMD3(repeating: -radius), max: SIMD3(repeating: radius)), .ball)
    }
    public static func generateCapsule(height: Float, radius: Float) -> ShapeResource {
        let half = SIMD3(radius, max(height / 2, radius), radius)
        return ShapeResource(BoundingBox(min: -half, max: half), .capsule)
    }
    public static func generateConvex(from points: [SIMD3<Float>]) -> ShapeResource {
        ShapeResource(points.reduce(BoundingBox()) { $0.union($1) }, .box, .hull(points.flatMap { [$0.x, $0.y, $0.z] }))
    }
    public static func generateConvex(from mesh: MeshResource) -> ShapeResource {
        mesh.ball ? ShapeResource(round: mesh) : ShapeResource(mesh.bounds, .box, .hull(mesh.positions))
    }
    public static func generateConvex(from mesh: MeshResource) async throws -> ShapeResource {
        mesh.ball ? ShapeResource(round: mesh) : ShapeResource(mesh.bounds, .box, .hull(mesh.positions))
    }
    public static func generateStaticMesh(from mesh: MeshResource) async throws -> ShapeResource { ShapeResource(mesh.bounds, .mesh(mesh)) }
    public static func generateStaticMesh(positions: [SIMD3<Float>], faceIndices: [UInt16]) async throws -> ShapeResource {
        ShapeResource(positions.reduce(BoundingBox()) { $0.union($1) }, .box, .mesh(positions.flatMap { [$0.x, $0.y, $0.z] }, faceIndices.map(UInt32.init)))
    }

    /// The room's own shape, which nothing here tells (ARKit's SceneReconstructionProvider).
    public static func generateStaticMesh(from anchor: MeshAnchor) async throws -> ShapeResource { ShapeResource(BoundingBox()) }

    public func offsetBy(translation: SIMD3<Float>) -> ShapeResource { offsetBy(rotation: simd_quatf(), translation: translation) }
    public func offsetBy(rotation: simd_quatf = simd_quatf(), translation: SIMD3<Float> = .zero) -> ShapeResource {
        let solidAt = rotation.act(at) + translation
        let turned = abs(rotation.real) < 0.999_999
        var box = turned ? bounds.transformed(by: Transform(rotation: rotation, translation: translation).matrix)
            : BoundingBox(min: bounds.min + translation, max: bounds.max + translation)
        var hit = kind
        switch kind {
        case .ball:   // turned, the same; its box turned would be bigger
            let c = rotation.act(bounds.center) + translation
            box = BoundingBox(min: c - bounds.extents / 2, max: c + bounds.extents / 2)
        case .capsule: if turned { hit = .box }
        default: hit = .box
        }
        return ShapeResource(box, hit, solid, turn: rotation * turn, at: solidAt)
    }

    /// The room it takes up, cubic metres, about.
    var volume: Float {
        let box = bounds.extents.x * bounds.extents.y * bounds.extents.z
        switch solid {
        case .ball(let r): return 4 / 3 * .pi * r * r * r
        case .capsule(let r, let h): return .pi * r * r * (4 / 3 * r + 2 * h)
        case .box(let h): return 8 * h.x * h.y * h.z
        case .hull, .mesh: return box / 2
        }
    }
}
