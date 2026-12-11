// Physics and collisions, run in the app on Jolt (CFTSpacePhysics): framespace knows nothing of
// them, and sees entities move. They run on the ticker (Events.swift) while something moves, from
// the first time the app gives an entity a PhysicsBodyComponent, asks for CollisionEvents or casts
// a ray: an app that does none of these pays nothing.
//
// As in RealityKit, an entity with a PhysicsBodyComponent and a CollisionComponent is a body, and
// one with only a CollisionComponent is passed through, and tells of it. A scene is one
// simulation, and what's under a PhysicsSimulationComponent, or under an anchor that isolates its
// physics (AnchoringComponent.PhysicsSimulation), has its own.
//
// A carried body (kinematic) that's made dynamic goes on at the speed it was carried: thrown.
import CFTSpacePhysics
import simd

@MainActor final class Physics {
    static let shared = Physics()

    private struct Key: Hashable {
        let scene: UInt32
        let base: ObjectIdentifier?
    }
    private struct Push {
        let entity: Entity
        let kind: ftp_push_kind
        let v: SIMD3<Float>, at: SIMD3<Float>?
        var waits = 30   // ticks it's kept for while its entity isn't in a scene yet
    }
    private var worlds: [Key: PhysicsWorld] = [:]
    private var pushes: [Push] = []
    private var used = false, casts = false
    /// Something about the entities changed, other than where they are: who's in what has to be gathered again.
    private var stale = false
    /// Ticks since anything moved.
    private var quiet = 0
    /// Physics is moving entities itself.
    private var stepping = false
    private let restAfter = 45

    /// It wants ticks.
    var wanted: Bool { used && (stale || quiet < restAfter || !pushes.isEmpty) }

    /// The app wants physics, or collisions.
    func use() {
        used = true
        touch()
    }
    /// Something about an entity changed.
    func touch() {
        guard used, !stepping else { return }
        stale = true
        wake()
    }
    /// An entity moved.
    func moved() {
        guard used, !stepping else { return }
        wake()
    }
    private func wake() {
        quiet = 0
        Ticker.shared.wake()
    }

    func reset() {
        worlds = [:]
        pushes = []
        (used, casts, stale, quiet) = (false, false, false, 0)
    }

    // MARK: each tick

    func tick(_ dt: Double) {
        guard used else { return }
        Anchors.shared.move()
        gather()
        pushes = pushes.compactMap { p in
            var p = p
            if let w = world(of: p.entity) { w.push(p.entity, p.kind, p.v, p.at); return nil }
            p.waits -= 1
            return p.waits > 0 ? p : nil
        }
        let step = Float(Swift.min(Swift.max(dt, 1.0 / 240), 1.0 / 30))
        var busy = false
        let all = Array(worlds.values)
        for w in all { Events.shared.send(PhysicsSimulationEvents.WillSimulate(simulationRootEntity: w.base, deltaTime: Double(step)), scene: w.scene) }
        stepping = true
        for w in all where w.step(step) { busy = true }
        stepping = false
        quiet = busy ? 0 : quiet + 1
        for w in all {
            for c in w.contacts() { tell(c, w.scene) }
            Events.shared.send(PhysicsSimulationEvents.DidSimulate(simulationRootEntity: w.base, deltaTime: Double(step)), scene: w.scene)
        }
    }

    private func tell(_ c: PhysicsWorld.Contact, _ scene: UInt32) {
        switch c.phase {
        case FTP_BEGAN:
            Events.shared.send(pair: c.a, c.b, scene: scene) { CollisionEvents.Began(entityA: $0, entityB: $1, position: c.position, impulse: c.impulse) }
        case FTP_UPDATED:
            Events.shared.send(pair: c.a, c.b, scene: scene) { CollisionEvents.Updated(entityA: $0, entityB: $1, position: c.position, impulse: c.impulse) }
        default:
            Events.shared.send(pair: c.a, c.b, scene: scene) { CollisionEvents.Ended(entityA: $0, entityB: $1) }
        }
    }

    /// Finds the bodies in the trees that show.
    private func gather() {
        guard stale else { return }
        stale = false
        var seen: [Key: Set<UInt64>] = [:]
        // what only senses needn't be there when nobody asks what it meets
        let sensors = casts || Events.shared.wantsCollisions
        func walk(_ e: Entity, _ key: Key, _ base: Entity?) {
            guard e.isEnabled, e.following?.found != false else { return }
            var key = key, base = base
            let isolated = e.following != nil && e.components[AnchoringComponent.self]?.physicsSimulation == .isolated
            if isolated || e.components.has(PhysicsSimulationComponent.self) {
                key = Key(scene: key.scene, base: ObjectIdentifier(e))
                base = e
            }
            if e.components.has(PhysicsBodyComponent.self) || (sensors && e.components.has(CollisionComponent.self)) {
                if worlds[key] == nil || worlds[key]!.over { worlds[key] = PhysicsWorld(scene: key.scene, base: base) }
                worlds[key]!.take(e)
                seen[key, default: []].insert(e.id)
            }
            for k in e.kids { walk(k, key, base) }
        }
        for r in RealitySync.shared.attached where r.sceneId != 0 { walk(r, Key(scene: r.sceneId, base: nil), nil) }
        for (k, w) in worlds {
            w.keep(only: seen[k] ?? [])
            if w.isEmpty || w.over { worlds[k] = nil }
        }
    }

    private func world(of e: Entity) -> PhysicsWorld? { worlds.values.first { $0.has(e) } }

    // MARK: from the app

    func push(_ e: Entity, _ kind: ftp_push_kind, _ v: SIMD3<Float>, _ at: SIMD3<Float>?) {
        pushes.append(Push(entity: e, kind: kind, v: v, at: at))
        use()
    }
    func unpush(_ e: Entity) { pushes.removeAll { $0.entity === e } }

    /// What a line in `scene` meets, nearest first.
    func cast(_ scene: UInt32, from: SIMD3<Float>, to: SIMD3<Float>, mask: UInt32) -> [PhysicsWorld.Hit] {
        if !casts {
            casts = true
            use()
        }
        gather()
        return worlds[Key(scene: scene, base: nil)]?.ray(from: from, to: to, mask: mask) ?? []
    }
}

// MARK: casting a ray

public enum CollisionCastQueryType: Sendable { case nearest, all, any }

public struct CollisionCastHit {
    public let entity: Entity
    public let position: SIMD3<Float>
    public let normal: SIMD3<Float>
    public let distance: Float
}

extension Scene {
    /// What a line meets of the entities with a CollisionComponent, nearest first, all in
    /// `reference`'s space (nil: the scene's).
    public func raycast(from: SIMD3<Float>, to: SIMD3<Float>, query: CollisionCastQueryType = .all, mask: CollisionGroup = .all,
                        relativeTo reference: Entity? = nil) -> [CollisionCastHit] {
        func out(_ p: SIMD3<Float>) -> SIMD3<Float> { reference?.convert(position: p, to: nil) ?? p }
        let hits = Physics.shared.cast(id, from: out(from), to: out(to), mask: mask.rawValue)
        let length = simd.distance(from, to)
        return (query == .all ? hits[...] : hits.prefix(1)).map { h in
            CollisionCastHit(entity: h.entity, position: reference?.convert(position: h.position, from: nil) ?? h.position,
                             normal: reference?.convert(normal: h.normal, from: nil) ?? h.normal, distance: h.at * length)
        }
    }
    public func raycast(origin: SIMD3<Float>, direction: SIMD3<Float>, length: Float = 100, query: CollisionCastQueryType = .all,
                        mask: CollisionGroup = .all, relativeTo reference: Entity? = nil) -> [CollisionCastHit] {
        guard simd.length(direction) > 0 else { return [] }
        return raycast(from: origin, to: origin + normalize(direction) * length, query: query, mask: mask, relativeTo: reference)
    }
}
