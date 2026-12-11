// Meshes and collision shapes. A MeshResource keeps its triangles in the app; the sync sends it
// to ft-space the first time an entity in a scene shows it, and frees it there when none does.
import ARKit
import CFTSpace
import Foundation
import simd

public final class MeshResource: @unchecked Sendable {
    package private(set) var positions: [Float]
    package private(set) var normals: [Float]
    package private(set) var uvs: [Float]
    package private(set) var indices: [UInt32]
    package private(set) var parts: [ft_part]
    public private(set) var bounds: BoundingBox
    /// Counts its changes (replace), so the sync sends it again.
    package private(set) var version = 0
    public var expectedMaterialCount: Int { Int((parts.map(\.slot).max() ?? 0) + 1) }

    package init(positions given: [Float], normals: [Float], uvs: [Float], indices: [UInt32], parts: [ft_part]? = nil) {
        // A vertex that isn't a number (a normalized zero, usually) shows nothing: ft-space refuses
        // one, so it goes to the origin and its triangles close up to nothing.
        let lost = MeshResource.lost(given)
        let positions = lost.isEmpty ? given : MeshResource.closed(given, lost)
        let indices = lost.isEmpty ? indices : MeshResource.without(lost, indices)
        self.positions = positions
        self.normals = normals.count == positions.count ? normals : MeshResource.smoothNormals(positions, indices)
        self.uvs = uvs.count == positions.count / 3 * 2 ? uvs : [Float](repeating: 0, count: positions.count / 3 * 2)
        self.indices = indices
        self.parts = parts ?? [ft_part(first: 0, count: UInt32(indices.count), slot: 0)]
        var b = BoundingBox()
        for i in stride(from: 0, to: positions.count, by: 3) { b.formUnion(SIMD3(positions[i], positions[i + 1], positions[i + 2])) }
        bounds = b
    }

    private static func lost(_ pos: [Float]) -> Set<UInt32> {
        var out: Set<UInt32> = []
        for (i, v) in pos.enumerated() where !(abs(v) <= 1e6) { out.insert(UInt32(i / 3)) }
        return out
    }
    private static func closed(_ pos: [Float], _ lost: Set<UInt32>) -> [Float] {
        var p = pos
        for v in lost { for k in 0..<3 { p[Int(v) * 3 + k] = 0 } }
        return p
    }
    /// The triangles touching any of `lost` made ones of no size, so that the parts keep their places.
    private static func without(_ lost: Set<UInt32>, _ idx: [UInt32]) -> [UInt32] {
        var out = idx
        for t in stride(from: 0, to: idx.count - idx.count % 3, by: 3) where idx[t..<t + 3].contains(where: lost.contains) {
            out[t + 1] = out[t]
            out[t + 2] = out[t]
        }
        return out
    }

    /// Becomes a copy of `m`: everything showing it shows that from the next commit.
    package func become(_ m: MeshResource) {
        positions = m.positions
        normals = m.normals
        uvs = m.uvs
        indices = m.indices
        parts = m.parts
        bounds = m.bounds
        ball = m.ball
        version += 1
        MainActor.assumeIsolated { RealitySync.touch() }
    }

    /// Whether it's a ball filling its bounds (generateSphere): hit as one.
    private(set) var ball = false

    package var vertexCount: Int { positions.count / 3 }

    private static func shape(_ make: (UnsafeMutablePointer<fts_shape>) -> Int32) -> MeshResource {
        var s = fts_shape()
        guard make(&s) == 0 else { return MeshResource(positions: [], normals: [], uvs: [], indices: []) }
        defer { fts_shape_free(&s) }
        let v = Int(s.vertices), n = Int(s.indices)
        return MeshResource(positions: Array(UnsafeBufferPointer(start: s.pos, count: v * 3)),
                            normals: Array(UnsafeBufferPointer(start: s.nrm, count: v * 3)),
                            uvs: Array(UnsafeBufferPointer(start: s.uv, count: v * 2)),
                            indices: Array(UnsafeBufferPointer(start: s.idx, count: n)))
    }

    // MARK: generated shapes (round corners come square)

    public static func generateBox(size: Float, cornerRadius: Float = 0) -> MeshResource {
        generateBox(width: size, height: size, depth: size, cornerRadius: cornerRadius)
    }
    public static func generateBox(size: SIMD3<Float>, cornerRadius: Float = 0) -> MeshResource {
        generateBox(width: size.x, height: size.y, depth: size.z, cornerRadius: cornerRadius)
    }
    public static func generateBox(width: Float, height: Float, depth: Float, cornerRadius: Float = 0, splitFaces: Bool = false) -> MeshResource {
        shape { fts_shape_box($0, width, height, depth) }
    }
    public static func generateBox(width: Float, height: Float, depth: Float, cornerRadius: Float = 0, cornerSegmentCount: Int) -> MeshResource {
        generateBox(width: width, height: height, depth: depth)
    }
    public static func generateSphere(radius: Float) -> MeshResource {
        let m = shape { fts_shape_sphere($0, radius, 48) }
        m.ball = true
        return m
    }
    /// Upright, facing +z.
    public static func generatePlane(width: Float, height: Float, cornerRadius: Float = 0) -> MeshResource {
        shape { fts_shape_plane_upright($0, width, height) }
    }
    /// Level, facing +y.
    public static func generatePlane(width: Float, depth: Float, cornerRadius: Float = 0) -> MeshResource {
        shape { fts_shape_plane($0, width, depth) }
    }
    public static func generateCylinder(height: Float, radius: Float) -> MeshResource { shape { fts_shape_cylinder($0, height, radius, 48) } }
    public static func generateCone(height: Float, radius: Float) -> MeshResource { shape { fts_shape_cone($0, height, radius, 48) } }

    /// 3D text isn't drawn yet: the mesh is empty, and shows nothing.
    public static func generateText(_ string: String, extrusionDepth: Float = 0.25, font: MeshResource.Font = .systemFont(ofSize: 0.1),
                                    containerFrame: CGRect = .zero, alignment: TextAlignment = .left,
                                    lineBreakMode: LineBreakMode = .byTruncatingTail) -> MeshResource {
        MeshResource(positions: [], normals: [], uvs: [], indices: [])
    }
    public struct Font: Sendable {
        public var pointSize: CGFloat
        public static func systemFont(ofSize size: CGFloat, weight: Weight = .regular) -> Font { Font(pointSize: size) }
        public static func boldSystemFont(ofSize size: CGFloat) -> Font { Font(pointSize: size) }
        public init?(name: String, size: CGFloat) { pointSize = size }
        init(pointSize: CGFloat) { self.pointSize = pointSize }
        public struct Weight: Sendable {
            public static let regular = Weight(), bold = Weight(), medium = Weight(), semibold = Weight(), light = Weight(), heavy = Weight()
        }
    }
    public enum TextAlignment: Sendable { case left, center, right, justified, natural }
    public enum LineBreakMode: Sendable { case byWordWrapping, byCharWrapping, byClipping, byTruncatingHead, byTruncatingTail, byTruncatingMiddle }

    // MARK: from descriptors

    public static func generate(from descriptors: [MeshDescriptor]) throws -> MeshResource {
        var pos: [Float] = [], nrm: [Float] = [], uv: [Float] = [], idx: [UInt32] = []
        var parts: [ft_part] = []
        var allNormals = true
        for d in descriptors {
            let base = UInt32(pos.count / 3)
            for p in d.positions { pos += [p.x, p.y, p.z] }
            if let n = d.normals, n.count == d.positions.count {
                for v in n { nrm += [v.x, v.y, v.z] }
            } else {
                allNormals = false
            }
            if let t = d.textureCoordinates, t.count == d.positions.count {
                for v in t { uv += [v.x, v.y] }
            } else {
                uv += [Float](repeating: 0, count: d.positions.count * 2)
            }
            let tris = d.primitives?.triangles ?? Array(0..<UInt32(d.positions.count - d.positions.count % 3))
            guard tris.allSatisfy({ Int($0) < d.positions.count }) else { throw MeshResource.Error.indexOutOfRange }
            switch d.materials {
            case .allFaces(let slot):
                parts.append(ft_part(first: UInt32(idx.count), count: UInt32(tris.count), slot: slot))
                idx += tris.map { $0 + base }
            case .perFace(let slots):
                // a part for each run of faces with the same material
                var f = 0
                while f * 3 < tris.count {
                    let slot = f < slots.count ? slots[f] : 0
                    let first = idx.count
                    while f * 3 < tris.count && (f < slots.count ? slots[f] : 0) == slot {
                        idx += tris[f * 3..<f * 3 + 3].map { $0 + base }
                        f += 1
                    }
                    parts.append(ft_part(first: UInt32(first), count: UInt32(idx.count - first), slot: slot))
                }
            }
        }
        guard parts.count <= Int(FT_MAX_MESH_PARTS) else { throw MeshResource.Error.tooManyParts }
        return MeshResource(positions: pos, normals: allNormals ? nrm : [], uvs: uv, indices: idx, parts: parts)
    }
    public static func generate(from descriptor: MeshDescriptor) throws -> MeshResource { try generate(from: [descriptor]) }
    public convenience init(from descriptors: [MeshDescriptor]) async throws {
        let m = try MeshResource.generate(from: descriptors)
        self.init(positions: m.positions, normals: m.normals, uvs: m.uvs, indices: m.indices, parts: m.parts)
    }

    public enum Error: Swift.Error { case indexOutOfRange, tooManyParts }

    /// Each vertex's normal: the mean of its faces', weighted by their area.
    static func smoothNormals(_ pos: [Float], _ idx: [UInt32]) -> [Float] {
        var n = [Float](repeating: 0, count: pos.count)
        func p(_ i: UInt32) -> SIMD3<Float> { SIMD3(pos[Int(i) * 3], pos[Int(i) * 3 + 1], pos[Int(i) * 3 + 2]) }
        for t in stride(from: 0, to: idx.count - idx.count % 3, by: 3) {
            let a = idx[t], b = idx[t + 1], c = idx[t + 2]
            guard Int(max(a, b, c)) * 3 < pos.count else { continue }
            let f = cross(p(b) - p(a), p(c) - p(a))
            for v in [a, b, c] {
                n[Int(v) * 3] += f.x
                n[Int(v) * 3 + 1] += f.y
                n[Int(v) * 3 + 2] += f.z
            }
        }
        for i in stride(from: 0, to: n.count, by: 3) {
            let v = SIMD3(n[i], n[i + 1], n[i + 2]), l = simd.length(v)
            let u = l > 0 ? v / l : SIMD3(0, 1, 0)
            n[i] = u.x
            n[i + 1] = u.y
            n[i + 2] = u.z
        }
        return n
    }
}

// MARK: descriptors

public struct MeshBuffer<Element>: Sequence {
    public var elements: [Element]
    public init<S: Sequence>(_ s: S) where S.Element == Element { elements = Array(s) }
    public var count: Int { elements.count }
    public subscript(i: Int) -> Element { elements[i] }
    public func makeIterator() -> IndexingIterator<[Element]> { elements.makeIterator() }
}

extension MeshBuffer: ExpressibleByArrayLiteral {
    public init(arrayLiteral elements: Element...) { self.elements = elements }
}

public enum MeshBuffers {
    public typealias Positions = MeshBuffer<SIMD3<Float>>
    public typealias Normals = MeshBuffer<SIMD3<Float>>
    public typealias Tangents = MeshBuffer<SIMD3<Float>>
    public typealias Bitangents = MeshBuffer<SIMD3<Float>>
    public typealias TextureCoordinates = MeshBuffer<SIMD2<Float>>
}

public struct MeshDescriptor {
    public enum Primitives {
        case triangles([UInt32])
        case polygons([UInt8], [UInt32])
        case trianglesAndQuads(triangles: [UInt32], quads: [UInt32])

        /// As triangles: polygons cut into fans.
        var triangles: [UInt32] {
            switch self {
            case .triangles(let t): return t
            case .polygons(let counts, let idx):
                var out: [UInt32] = [], at = 0
                for c in counts.map(Int.init) {
                    if c >= 3, at + c <= idx.count { for k in 1..<(c - 1) { out += [idx[at], idx[at + k], idx[at + k + 1]] } }
                    at += c
                }
                return out
            case .trianglesAndQuads(let t, let q):
                var out = t
                for i in stride(from: 0, to: q.count - q.count % 4, by: 4) { out += [q[i], q[i + 1], q[i + 2], q[i], q[i + 2], q[i + 3]] }
                return out
            }
        }
    }
    public enum Materials {
        case allFaces(UInt32)
        case perFace([UInt32])
    }
    public var name: String
    public var positions: MeshBuffers.Positions = []
    public var normals: MeshBuffers.Normals?
    public var tangents: MeshBuffers.Tangents?
    public var bitangents: MeshBuffers.Bitangents?
    public var textureCoordinates: MeshBuffers.TextureCoordinates?
    public var primitives: Primitives?
    public var materials: Materials = .allFaces(0)
    public init(name: String = "") { self.name = name }
}

// MARK: collision shapes

/// A shape for collision and input: the box round it, and what of the box ft-space hits.
public final class ShapeResource: @unchecked Sendable {
    /// All of the box; the ball or the upright capsule that fits it; or a model's own triangles.
    enum Kind { case box, ball, capsule, mesh(MeshResource) }
    public let bounds: BoundingBox
    let kind: Kind
    init(_ bounds: BoundingBox, _ kind: Kind = .box) {
        self.bounds = bounds
        self.kind = kind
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
        ShapeResource(points.reduce(BoundingBox()) { $0.union($1) })
    }
    public static func generateConvex(from mesh: MeshResource) -> ShapeResource { ShapeResource(round: mesh) }
    public static func generateConvex(from mesh: MeshResource) async throws -> ShapeResource { ShapeResource(round: mesh) }
    public static func generateStaticMesh(from mesh: MeshResource) async throws -> ShapeResource { ShapeResource(mesh.bounds, .mesh(mesh)) }
    public static func generateStaticMesh(positions: [SIMD3<Float>], faceIndices: [UInt16]) async throws -> ShapeResource {
        generateConvex(from: positions)
    }

    /// The room's own shape, which nothing here tells (ARKit's SceneReconstructionProvider).
    public static func generateStaticMesh(from anchor: MeshAnchor) async throws -> ShapeResource { ShapeResource(BoundingBox()) }

    public func offsetBy(translation: SIMD3<Float>) -> ShapeResource {
        let moved = BoundingBox(min: bounds.min + translation, max: bounds.max + translation)
        if case .mesh = kind { return ShapeResource(moved) }
        return ShapeResource(moved, kind)
    }
    public func offsetBy(rotation: simd_quatf = simd_quatf(), translation: SIMD3<Float> = .zero) -> ShapeResource {
        if case .ball = kind {   // turned, the same; its box turned would be bigger
            return ShapeResource(BoundingBox(min: -bounds.extents / 2, max: bounds.extents / 2), .ball)
                .offsetBy(translation: rotation.act(bounds.center) + translation)
        }
        return ShapeResource(bounds.transformed(by: Transform(rotation: rotation, translation: translation).matrix))
    }
}
