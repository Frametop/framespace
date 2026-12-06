// Models from files: Entity(named:in:) and its kin. A model loads in the app with libftspace's
// reader (ftspace_asset.h: USD, USDZ and glTF) into entities, meshes, materials and textures of
// this module, which the app can then change like any it made. A name is looked for in the
// bundle given and in the app's own files, inside Reality Composer Pro's .rkassets folders too,
// since a Linux build ships them as they are, not compiled into .reality files.
import CFTSpace
import CFTSpaceAsset
import FTSpaceRuntime
import Foundation
import simd

/// Where an app's files are found.
package enum Resources {
    static let models = ["usdz", "usda", "usdc", "usd", "glb", "gltf"]

    /// The file called `name` (with or without its extension, maybe under folders) of one of
    /// `kinds`: in `bundle`, then the main bundle, then beside the program and in the working
    /// folder, looking inside folders (.rkassets among them) a few levels down.
    package static func find(_ name: String, kinds: [String], in bundle: Bundle?) -> URL? {
        let fm = FileManager.default
        if name.hasPrefix("/"), fm.fileExists(atPath: name) { return URL(fileURLWithPath: name) }
        let ext = (name as NSString).pathExtension.lowercased()
        let wanted = kinds.contains(ext) ? [name] : kinds.map { "\(name).\($0)" }
        for root in roots(bundle) {
            for w in wanted {
                let direct = root.appendingPathComponent(w)
                if fm.fileExists(atPath: direct.path) { return direct }
            }
            if let hit = search(root, wanted, depth: 0) { return hit }
        }
        return nil
    }

    private static func roots(_ bundle: Bundle?) -> [URL] {
        var out: [URL] = []
        for b in [bundle, Bundle.main].compactMap({ $0 }) {
            if let r = b.resourceURL { out.append(r) }
            out.append(b.bundleURL)
        }
        let exe = URL(fileURLWithPath: CommandLine.arguments.first ?? ".").resolvingSymlinksInPath().deletingLastPathComponent()
        out += [exe, exe.appendingPathComponent("Resources"), URL(fileURLWithPath: FileManager.default.currentDirectoryPath)]
        var seen = Set<String>()
        return out.filter { seen.insert($0.standardizedFileURL.path).inserted }
    }

    private static func search(_ dir: URL, _ wanted: [String], depth: Int) -> URL? {
        guard depth < 5, let items = try? FileManager.default.contentsOfDirectory(at: dir, includingPropertiesForKeys: [.isDirectoryKey]) else { return nil }
        for w in wanted {
            let f = dir.appendingPathComponent(w)
            if FileManager.default.fileExists(atPath: f.path) { return f }
        }
        for item in items.sorted(by: { $0.lastPathComponent < $1.lastPathComponent }) {
            guard (try? item.resourceValues(forKeys: [.isDirectoryKey]).isDirectory) == true, !item.lastPathComponent.hasPrefix(".") else { continue }
            if let hit = search(item, wanted, depth: depth + 1) { return hit }
        }
        return nil
    }
}

/// A model read but not yet made into entities: read off the main actor, built on it.
private final class LoadedAsset: @unchecked Sendable {
    let a: OpaquePointer
    init(_ a: OpaquePointer) { self.a = a }
    deinit { fts_asset_free(a) }
}

public enum LoadError: Error, CustomStringConvertible {
    case resourceNotFound(String)
    case loadFailed(String)
    public var description: String {
        switch self {
        case .resourceNotFound(let n): return "no model called \(n)"
        case .loadFailed(let why): return why
        }
    }
}

extension Entity {
    public typealias LoadError = RealityKit.LoadError

    private nonisolated static func read(_ url: URL) throws -> LoadedAsset {
        var err = [CChar](repeating: 0, count: 512)
        guard let a = fts_asset_load(url.path, &err, err.count) else { throw LoadError.loadFailed(String(cString: err)) }
        return LoadedAsset(a)
    }

    private nonisolated static func locate(_ name: String, _ bundle: Bundle?) throws -> URL {
        guard let url = Resources.find(name, kinds: Resources.models, in: bundle) else { throw LoadError.resourceNotFound(name) }
        return url
    }

    /// Entities for a model read: a root (the file's units and up axis to metres, +y up) and a
    /// tree of its nodes, ModelEntity where a node shows a mesh.
    private static func build(_ loaded: LoadedAsset, name: String) -> Entity {
        let a = loaded.a
        var info = fts_asset_info()
        fts_asset_info(a, &info)
        var images: [TextureResource?] = []
        for i in 0..<info.textures {
            var im = fts_asset_image()
            guard fts_asset_image(a, i, &im) == 0, let p = im.rgba else {
                images.append(nil)
                continue
            }
            images.append(TextureResource(width: Int(im.width), height: Int(im.height),
                                          rgba: Array(UnsafeBufferPointer(start: p, count: Int(im.width) * Int(im.height) * 4)),
                                          srgb: im.format == FT_RGBA8_SRGB.rawValue))
        }
        func tex(_ i: UInt32) -> TextureResource? { i > 0 && Int(i) <= images.count ? images[Int(i) - 1] : nil }
        var materials: [Material] = []
        for i in 0..<info.materials {
            var w = _MaterialWire()
            _ = fts_asset_material(a, i, &w.m)
            w.base = tex(w.m.base_tex)
            w.emissive = tex(w.m.emissive_tex)
            w.normal = tex(w.m.normal_tex)
            w.metallicRoughness = tex(w.m.mr_tex)
            w.m.base_tex = 0
            w.m.emissive_tex = 0
            w.m.normal_tex = 0
            w.m.mr_tex = 0
            materials.append(AssetMaterial(wire: w))
        }
        var meshes: [MeshResource] = []
        for i in 0..<info.meshes {
            var m = fts_asset_mesh()
            _ = fts_asset_mesh(a, i, &m)
            let v = Int(m.vertices)
            meshes.append(MeshResource(positions: Array(UnsafeBufferPointer(start: m.pos, count: v * 3)),
                                       normals: m.nrm.map { Array(UnsafeBufferPointer(start: $0, count: v * 3)) } ?? [],
                                       uvs: m.uv.map { Array(UnsafeBufferPointer(start: $0, count: v * 2)) } ?? [],
                                       indices: Array(UnsafeBufferPointer(start: m.idx, count: Int(m.indices))),
                                       parts: Array(UnsafeBufferPointer(start: m.part, count: Int(m.parts)))))
        }
        let root = Entity()
        root.name = name
        var r = [Float](repeating: 0, count: 12)
        fts_asset_root(a, &r)
        root.transform = Transform(matrix: matrix34(r))
        var nodes: [Entity] = []
        for i in 0..<UInt32(max(Int(info.entities) - 1, 0)) {
            var n = fts_asset_node()
            guard fts_asset_node(a, i, &n) == 0 else { break }
            let e: Entity
            if n.mesh >= 0, Int(n.mesh) < meshes.count {
                let mats = (0..<Int(n.materials)).map { k -> Material in
                    let idx = Int(n.mats[k])
                    return idx < materials.count ? materials[idx] : SimpleMaterial()
                }
                e = ModelEntity(mesh: meshes[Int(n.mesh)], materials: mats)
            } else {
                e = Entity()
            }
            e.name = n.name.map { String(cString: $0) } ?? ""
            e.transform = Transform(matrix: withUnsafeBytes(of: n.m) { matrix34(Array($0.bindMemory(to: Float.self))) })
            let parent = n.parent >= 0 && Int(n.parent) < nodes.count ? nodes[Int(n.parent)] : root
            parent.addChild(e)
            nodes.append(e)
        }
        return root
    }

    // MARK: the ways to load

    public convenience init(named name: String, in bundle: Bundle? = nil) async throws {
        let url = try Entity.locate(name, bundle)
        let loaded = try await Task.detached { try Entity.read(url) }.value
        self.init()
        adopt(Entity.build(loaded, name: name))
    }
    public convenience init(contentsOf url: URL, withName name: String? = nil) async throws {
        let loaded = try await Task.detached { try Entity.read(url) }.value
        self.init()
        adopt(Entity.build(loaded, name: name ?? url.deletingPathExtension().lastPathComponent))
    }
    public static func load(named name: String, in bundle: Bundle? = nil) throws -> Entity {
        build(try read(try locate(name, bundle)), name: name)
    }
    public static func load(contentsOf url: URL, withName name: String? = nil) throws -> Entity {
        build(try read(url), name: name ?? url.deletingPathExtension().lastPathComponent)
    }
    public static func loadModel(named name: String, in bundle: Bundle? = nil) throws -> ModelEntity {
        let m = ModelEntity()
        m.adopt(try load(named: name, in: bundle))
        return m
    }
    public static func loadModel(contentsOf url: URL, withName name: String? = nil) throws -> ModelEntity {
        let m = ModelEntity()
        m.adopt(try load(contentsOf: url, withName: name))
        return m
    }
}
