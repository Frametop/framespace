// Sending entities to framespace. Before each commit (after SwiftUI has laid its windows out),
// the sync sends local transforms directly when only entities moved. Otherwise it walks the
// trees under each RealityView that shows and sends what differs from what it
// sent last: new and moved entities, transforms, models, input, enabled and opacity, and the
// gone ones. Meshes, materials and textures go the first time something shown uses them, and
// are freed once nothing does.
import CFTSpace
import FTSpaceRuntime
import simd

/// Inline 3x4 row-major transform for the wire: avoids heap-allocating [Float] per move.
package struct Matrix34: Equatable {
    var m: (Float, Float, Float, Float, Float, Float, Float, Float, Float, Float, Float, Float) = (0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0)

    init() {}
    init(_ s: simd_float4x4) {
        m = (s.columns.0.x, s.columns.1.x, s.columns.2.x, s.columns.3.x,
             s.columns.0.y, s.columns.1.y, s.columns.2.y, s.columns.3.y,
             s.columns.0.z, s.columns.1.z, s.columns.2.z, s.columns.3.z)
    }
    package static func == (a: Matrix34, b: Matrix34) -> Bool {
        a.m.0 == b.m.0 && a.m.1 == b.m.1 && a.m.2 == b.m.2 && a.m.3 == b.m.3 &&
        a.m.4 == b.m.4 && a.m.5 == b.m.5 && a.m.6 == b.m.6 && a.m.7 == b.m.7 &&
        a.m.8 == b.m.8 && a.m.9 == b.m.9 && a.m.10 == b.m.10 && a.m.11 == b.m.11
    }
    func send(_ c: OpaquePointer, id: UInt32) -> Int32 {
        var copy = m
        return withUnsafeBytes(of: &copy) { fts_transform(c, id, $0.baseAddress!.assumingMemoryBound(to: Float.self)) }
    }
}

package struct InputWire: Equatable {
    var flags: UInt32 = 0
    var cx: Float = 0, cy: Float = 0, cz: Float = 0
    var hx: Float = 0, hy: Float = 0, hz: Float = 0
    func send(_ c: OpaquePointer, id: UInt32) -> Int32 {
        var centre = (cx, cy, cz), half = (hx, hy, hz)
        return withUnsafeBytes(of: &centre) { cp in
            withUnsafeBytes(of: &half) { hp in
                fts_input(c, id, flags, cp.baseAddress!.assumingMemoryBound(to: Float.self),
                          hp.baseAddress!.assumingMemoryBound(to: Float.self))
            }
        }
    }
}

/// What the sync last sent of an entity.
package struct Wire {
    let id: UInt32
    var scene: UInt32 = 0
    var parent: UInt32 = 0
    var name = ""
    var matrix = Matrix34()
    var hasMatrix = false
    var mesh: MeshResource?
    var meshVersion = 0
    var mats: [_MaterialWire] = []
    var input = InputWire()
    var hasInput = false
    var enabled = true
    var opacity: Float = 1
}

@MainActor package final class RealitySync {
    package static let shared = RealitySync()

    private struct Held<T: AnyObject> {
        let res: T
        let id: UInt32
        var count: Int
    }
    /// A mesh as it was at one of its versions.
    private struct MeshKey: Hashable {
        let mesh: ObjectIdentifier, version: Int
    }
    private struct HeldMaterial {
        let id: UInt32
        var count: Int
        let textures: [TextureResource]
    }

    private var needsWalk = false
    private var moves: Set<Entity> = []
    private var toggles: Set<Entity> = []
    /// The root the walk is under is in an immersive space, where anchors follow the viewer.
    private var immersive = false
    private var installed = false
    private var roots: [ContentRoot] = []
    private var sent: [ObjectIdentifier: Entity] = [:]
    private var meshes: [MeshKey: Held<MeshResource>] = [:]
    private var textures: [ObjectIdentifier: Held<TextureResource>] = [:]
    private var materials: [_MaterialWire: HeldMaterial] = [:]

    private init() {}

    /// Something about an entity changed: sync before the next commit.
    package static func touch() {
        Physics.shared.touch()
        shared.markChanged()
    }
    /// An entity moved, and nothing else.
    package static func moved(_ entity: Entity) {
        Physics.shared.moved()
        // A full walk already covers this move. An entity with no wire
        // will send its initial transform when it joins a visible tree.
        guard !shared.needsWalk, entity.wire != nil else { return }
        if shared.moves.insert(entity).inserted { Space.shared.needsCommit() }
    }
    /// An entity's enabled flag changed, and nothing else.
    package static func toggled(_ entity: Entity) {
        Physics.shared.touch()
        guard !shared.needsWalk, entity.wire != nil, !(entity is ViewAttachmentEntity) else {
            if entity.wire != nil || shared.needsWalk { shared.markChanged() }
            return
        }
        if shared.toggles.insert(entity).inserted { Space.shared.needsCommit() }
    }

    private func markChanged() {
        needsWalk = true
        Space.shared.needsCommit()
    }

    /// Shows `root`'s tree in its scene.
    package func attach(_ root: ContentRoot) {
        if !installed {
            installed = true
            Space.shared.addFlusher(order: 10) { RealitySync.shared.flush() }
        }
        if !roots.contains(where: { $0 === root }) { roots.append(root) }
        markChanged()
    }
    package func detach(_ root: ContentRoot) {
        roots.removeAll { $0 === root }
        markChanged()
    }
    package var attached: [ContentRoot] { roots }

    /// Forgets everything (the tests, with Space.reset).
    package func reset() {
        for (_, e) in sent { e.wire = nil }
        needsWalk = false
        moves = []
        toggles = []
        installed = false
        roots = []
        sent = [:]
        Anchors.shared.reset()
        Physics.shared.reset()
        meshes = [:]
        textures = [:]
        materials = [:]
    }

    // MARK: the walk

    package func flush() {
        guard let c = Space.shared.conn else { return }
        if !needsWalk {
            // The server composes children with their parents. A moved
            // parent does not change any child's local transform.
            for e in moves {
                guard Space.shared.conn == c, let w = e.wire else { continue }
                let m = Matrix34(e.local.matrix)
                if !w.hasMatrix || m != w.matrix {
                    Space.shared.call(m.send(c, id: w.id))
                    e.wire?.matrix = m
                    e.wire?.hasMatrix = true
                }
            }
            for e in toggles {
                guard Space.shared.conn == c, let w = e.wire else { continue }
                let enabled = e.isEnabled && e.following?.found != false
                if enabled != w.enabled {
                    Space.shared.call(fts_enabled(c, w.id, enabled ? 1 : 0))
                    e.wire?.enabled = enabled
                }
            }
            moves.removeAll(keepingCapacity: true)
            toggles.removeAll(keepingCapacity: true)
            return
        }
        needsWalk = false
        moves.removeAll(keepingCapacity: true)
        toggles.removeAll(keepingCapacity: true)
        var seen = Set<ObjectIdentifier>()
        seen.reserveCapacity(sent.count)
        for r in roots where r.sceneId != 0 {
            immersive = r.host?.window?.isImmersive ?? false
            visit(r, scene: r.sceneId, parent: 0, c, &seen)
        }
        Anchors.shared.visited()
        for (k, e) in sent where !seen.contains(k) && Space.shared.conn == c { gone(e, c) }
        if Space.shared.conn == c { freeUnused(c) }
    }

    private func visit(_ e: Entity, scene: UInt32, parent: UInt32, _ c: OpaquePointer, _ seen: inout Set<ObjectIdentifier>) {
        let space = Space.shared
        guard space.conn == c else { return }   // framespace hung up on the way
        if immersive { Anchors.shared.visit(e) }
        var w: Wire
        if let old = e.wire {
            w = old
        } else {
            w = Wire(id: space.newId())
            space.register(w.id, e)
        }
        // new, or into a scene it wasn't in: framespace has nothing of it, so everything goes
        let fresh = w.scene != scene
        if fresh || w.parent != parent || w.name != e.name {
            space.call(fts_entity(c, w.id, scene, parent, String(e.name.utf8.prefix(Int(FT_NAME) - 1)) ?? ""))
            w.scene = scene
            w.parent = parent
            w.name = e.name
        }
        let m = Matrix34(e.local.matrix)
        if fresh || !w.hasMatrix || m != w.matrix {
            space.call(m.send(c, id: w.id))
            w.matrix = m
            w.hasMatrix = true
        }
        syncModel(e, &w, fresh, c)
        let input = inputOf(e)
        if fresh || !w.hasInput || input != w.input {
            space.call(input.send(c, id: w.id))
            w.input = input
            w.hasInput = true
        }
        let enabled = e.isEnabled && e.following?.found != false
        if fresh || enabled != w.enabled {
            space.call(fts_enabled(c, w.id, enabled ? 1 : 0))
            w.enabled = enabled
        }
        let opacity = e.components[OpacityComponent.self]?.opacity ?? 1
        if fresh || opacity != w.opacity {
            space.call(fts_opacity(c, w.id, opacity))
            w.opacity = opacity
        }
        if let a = e as? ViewAttachmentEntity, let d = a.drawing { a.layer.show(d, scene: scene, parent: w.id) }
        e.wire = w
        let key = ObjectIdentifier(e)
        sent[key] = e
        seen.insert(key)
        for k in e.kids { visit(k, scene: scene, parent: w.id, c, &seen) }
    }

    private func syncModel(_ e: Entity, _ w: inout Wire, _ fresh: Bool, _ c: OpaquePointer) {
        let model = e.components[ModelComponent.self]
        let mesh = model.flatMap { $0.mesh.indices.isEmpty ? nil : $0.mesh }
        let mats = mesh == nil ? [] : (model?.materials.prefix(Int(FT_MAX_MODEL_MATERIALS)).map { $0._wire() } ?? [])
        let version = mesh?.version ?? 0
        guard fresh || mesh !== w.mesh || version != w.meshVersion || mats != w.mats else { return }
        let meshId = mesh.map { acquire($0, c) } ?? 0
        let ids = mats.map { acquire($0, c) }
        Space.shared.call(fts_model(c, w.id, meshId, UInt32(ids.count), ids))
        if let old = w.mesh { release(old, w.meshVersion) }
        for m in w.mats { release(m) }
        w.mesh = mesh
        w.meshVersion = version
        w.mats = mats
    }

    /// Flags, then the box's centre and half size, as ft_input has them.
    private func inputOf(_ e: Entity) -> InputWire {
        var flags: UInt32 = 0
        if let t = e.components[InputTargetComponent.self], t.isEnabled { flags |= FT_IN_TARGET.rawValue }
        if e.components.has(HoverEffectComponent.self) { flags |= FT_IN_HOVER.rawValue }
        var box = BoundingBox()
        if let col = e.components[CollisionComponent.self] {
            flags |= FT_IN_COLLISION.rawValue
            box = col.bounds
            // one shape is hit as it is; several, as the box round them all
            if col.shapes.count == 1 {
                switch col.shapes[0].kind {
                case .box: break
                case .ball: flags |= FT_IN_ROUND.rawValue
                case .capsule: flags |= FT_IN_CAPSULE.rawValue
                case .mesh(let m): if m === e.components[ModelComponent.self]?.mesh { flags |= FT_IN_MESH.rawValue }
                }
            }
        }
        let centre = box.isEmpty ? .zero : box.center, half = box.isEmpty ? .zero : box.extents / 2
        return InputWire(flags: flags, cx: centre.x, cy: centre.y, cz: centre.z, hx: half.x, hy: half.y, hz: half.z)
    }

    private func gone(_ e: Entity, _ c: OpaquePointer) {
        guard let w = e.wire else { return }
        Space.shared.call(fts_entity_gone(c, w.id))
        (e as? ViewAttachmentEntity)?.layer.hide()
        if let m = w.mesh { release(m, w.meshVersion) }
        for m in w.mats { release(m) }
        Space.shared.release(w.id)
        e.wire = nil
        sent[ObjectIdentifier(e)] = nil
    }

    // MARK: resources

    private func acquire(_ m: MeshResource, _ c: OpaquePointer) -> UInt32 {
        let k = MeshKey(mesh: ObjectIdentifier(m), version: m.version)
        if var h = meshes[k] {
            h.count += 1
            meshes[k] = h
            return h.id
        }
        let id = Space.shared.newId()
        Space.shared.call(fts_mesh(c, id, UInt32(m.vertexCount), m.positions, m.normals, m.uvs, UInt32(m.indices.count), m.indices,
                                   UInt32(m.parts.count), m.parts))
        meshes[k] = Held(res: m, id: id, count: 1)
        return id
    }
    private func release(_ m: MeshResource, _ version: Int) { meshes[MeshKey(mesh: ObjectIdentifier(m), version: version)]?.count -= 1 }

    private func acquire(_ t: TextureResource, _ c: OpaquePointer) -> UInt32 {
        let k = ObjectIdentifier(t)
        if var h = textures[k] {
            h.count += 1
            textures[k] = h
            return h.id
        }
        let id = Space.shared.newId()
        Space.shared.call(fts_texture(c, id, UInt32(t.width), UInt32(t.height), t.format, t.rgba))
        textures[k] = Held(res: t, id: id, count: 1)
        return id
    }
    private func release(_ t: TextureResource) { textures[ObjectIdentifier(t)]?.count -= 1 }

    private func acquire(_ w: _MaterialWire, _ c: OpaquePointer) -> UInt32 {
        if var h = materials[w] {
            h.count += 1
            materials[w] = h
            return h.id
        }
        let id = Space.shared.newId()
        var m = w.m
        m.id = id
        var held: [TextureResource] = []
        func tex(_ t: TextureResource?) -> UInt32 {
            guard let t else { return 0 }
            held.append(t)
            return acquire(t, c)
        }
        m.base_tex = tex(w.base)
        m.emissive_tex = tex(w.emissive)
        m.normal_tex = tex(w.normal)
        m.mr_tex = tex(w.metallicRoughness)
        Space.shared.call(fts_material(c, &m))
        materials[w] = HeldMaterial(id: id, count: 1, textures: held)
        return id
    }
    private func release(_ w: _MaterialWire) { materials[w]?.count -= 1 }

    /// Frees, after the changes that stopped using them, what nothing shown uses now.
    private func freeUnused(_ c: OpaquePointer) {
        let space = Space.shared
        for (k, h) in meshes where h.count <= 0 {
            space.call(fts_free(c, FT_FREE_MESH.rawValue, h.id))
            space.release(h.id)
            meshes[k] = nil
        }
        for (k, h) in materials where h.count <= 0 {
            space.call(fts_free(c, FT_FREE_MATERIAL.rawValue, h.id))
            space.release(h.id)
            for t in h.textures { release(t) }
            materials[k] = nil
        }
        for (k, h) in textures where h.count <= 0 {
            space.call(fts_free(c, FT_FREE_TEXTURE.rawValue, h.id))
            space.release(h.id)
            textures[k] = nil
        }
    }
}
