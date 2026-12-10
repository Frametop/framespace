// MeshResource.Contents: a mesh as models, parts and buffers, for an app that makes one by hand
// or changes it as it runs (MeshResource.replace).
import CFTSpace
import Foundation
import simd

/// Things known by their ids: a mesh's models, a model's parts.
public struct IdentifiedCollection<Element: Identifiable>: Sequence, ExpressibleByArrayLiteral {
    private var items: [Element] = []
    public init() {}
    public init(_ items: some Sequence<Element>) { self.items = Array(items) }
    public init(arrayLiteral items: Element...) { self.items = items }
    public func makeIterator() -> IndexingIterator<[Element]> { items.makeIterator() }
    public var count: Int { items.count }
    public var isEmpty: Bool { items.isEmpty }
    public mutating func insert(_ e: Element) {
        if let i = items.firstIndex(where: { $0.id == e.id }) { items[i] = e } else { items.append(e) }
    }
    public subscript(id: Element.ID) -> Element? {
        get { items.first { $0.id == id } }
        set {
            items.removeAll { $0.id == id }
            if let newValue { items.append(newValue) }
        }
    }
}

extension MeshResource {
    public struct Part: Identifiable {
        public var id: String
        public var materialIndex: Int
        public var positions = MeshBuffer<SIMD3<Float>>([])
        public var normals: MeshBuffer<SIMD3<Float>>?
        public var textureCoordinates: MeshBuffer<SIMD2<Float>>?
        public var triangleIndices: MeshBuffer<UInt32>?
        public init(id: String, materialIndex: Int) {
            self.id = id
            self.materialIndex = materialIndex
        }
    }
    public struct Model: Identifiable {
        public var id: String
        public var parts: IdentifiedCollection<Part>
        public init(id: String, parts: [Part]) {
            self.id = id
            self.parts = .init(parts)
        }
    }
    public struct Instance: Identifiable {
        public var id: String
        public var model: String
        public var transform: simd_float4x4
        public init(id: String, model: String, at transform: simd_float4x4 = matrix_identity_float4x4) {
            self.id = id
            self.model = model
            self.transform = transform
        }
    }
    public struct Contents {
        public var models = IdentifiedCollection<Model>()
        /// Where its models are: each once, where it is, when there are none.
        public var instances = IdentifiedCollection<Instance>()
        public init() {}
    }

    public static func generate(from contents: Contents) throws -> MeshResource {
        var placed: [(model: Model, at: simd_float4x4?)] = []
        if contents.instances.isEmpty {
            placed = contents.models.map { ($0, nil) }
        } else {
            for i in contents.instances { if let m = contents.models[i.model] { placed.append((m, i.transform)) } }
        }
        var all: [MeshDescriptor] = []
        for (model, at) in placed {
            for p in model.parts {
                var d = MeshDescriptor(name: p.id)
                d.positions = MeshBuffers.Positions(p.positions.elements.map { v in
                    at.map { let r = $0 * SIMD4(v.x, v.y, v.z, 1); return SIMD3(r.x, r.y, r.z) } ?? v
                })
                d.normals = p.normals.map { MeshBuffers.Normals($0.elements) }
                d.textureCoordinates = p.textureCoordinates.map { MeshBuffers.TextureCoordinates($0.elements) }
                d.primitives = .triangles(p.triangleIndices?.elements ?? Array(0..<UInt32(p.positions.count - p.positions.count % 3)))
                d.materials = .allFaces(UInt32(p.materialIndex))
                all.append(d)
            }
        }
        return try generate(from: all)
    }
    public convenience init(from contents: Contents) async throws {
        let m = try MeshResource.generate(from: contents)
        self.init(positions: m.positions, normals: m.normals, uvs: m.uvs, indices: m.indices, parts: m.parts)
    }
    /// Changes the mesh wherever it shows.
    @MainActor @preconcurrency public func replace(with contents: Contents) throws { become(try MeshResource.generate(from: contents)) }
    @MainActor @preconcurrency public func replace(with mesh: MeshResource) { become(mesh) }
}
