// One simulation (Physics.swift has them all): the bodies of a scene, or of what's under an
// entity simulated apart, in that space. Each step takes the entities the app has moved to where
// they are, runs the world, and puts the ones physics moved where they've got to.
import CFTSpacePhysics
import Dispatch
import simd

/// What a body is made from: when it changes, the body is made anew.
struct PhysicsMake: Equatable {
    var shapes: [ObjectIdentifier] = []
    var group: UInt32 = 0, mask: UInt32 = 0
    var sensor = false
    var mass: Float = 1
    var friction: Float = 0, restitution: Float = 0
    var linearDamping: Float = 0, angularDamping: Float = 0
    var gravity: Float = 1
    var locks: UInt32 = 0
    var continuous = false
    /// The motion, for a shape that only some motions can have: a mesh.
    var meshMotion: UInt32 = 0
}

@MainActor final class PhysicsBody {
    let entity: Entity
    var make: PhysicsMake
    var shapes: [ShapeResource]
    var motion: UInt32
    /// Where physics has it, and the size its shape was made at.
    var pos: SIMD3<Float>, rot: simd_quatf, scale: SIMD3<Float>
    /// It was carried in the last step, and is still going.
    var carried = false
    /// Where it's lately been carried, for how fast it's let go.
    var trail: [(time: UInt64, pos: SIMD3<Float>, rot: simd_quatf)] = []
    /// The speed physics last left in its PhysicsMotionComponent.
    var told: PhysicsMotionComponent?

    init(_ e: Entity, _ make: PhysicsMake, _ shapes: [ShapeResource], _ motion: UInt32, _ at: Transform) {
        entity = e
        self.make = make
        self.shapes = shapes
        self.motion = motion
        (pos, rot, scale) = (at.translation, at.rotation, at.scale)
    }

    /// How fast it has been carried lately, and how it's been turned.
    var thrown: PhysicsMotionComponent {
        guard let a = trail.first, let b = trail.last, b.time > a.time else { return PhysicsMotionComponent() }
        let dt = Float(b.time - a.time) / 1e9
        var turn = b.rot * a.rot.inverse
        if turn.real < 0 { turn = simd_quatf(vector: -turn.vector) }
        let angle = turn.angle
        return PhysicsMotionComponent(linearVelocity: (b.pos - a.pos) / dt, angularVelocity: angle > 1e-3 ? turn.axis * (angle / dt) : .zero)
    }
}

@MainActor final class PhysicsWorld {
    let scene: UInt32
    /// The entity whose space this is (nil: the scene's).
    private(set) weak var base: Entity?
    private let based: Bool
    private let world: OpaquePointer
    private var bodies: [UInt64: PhysicsBody] = [:]
    /// Those taken out since the last step: it tells of whom they touched.
    private var gone: [UInt64: Entity] = [:]
    private var gravity = SIMD3<Float>(0, -9.81, 0)

    struct Contact {
        let a: Entity, b: Entity
        let phase: ftp_phase
        let position: SIMD3<Float>   // in the scene's space
        let impulse: Float
    }
    struct Hit {
        let entity: Entity
        let position: SIMD3<Float>, normal: SIMD3<Float>
        let at: Float
    }

    init(scene: UInt32, base: Entity?) {
        self.scene = scene
        self.base = base
        based = base != nil
        world = ftp_world_new([0, -9.81, 0])
    }
    deinit { ftp_world_free(world) }

    /// The entity whose space it was has gone.
    var over: Bool { based && base == nil }
    var isEmpty: Bool { bodies.isEmpty && gone.isEmpty }
    func has(_ e: Entity) -> Bool { bodies[e.id] != nil }

    // MARK: who's in it

    /// `e` is in it, as its components have it now.
    func take(_ e: Entity) {
        let col = e.components[CollisionComponent.self], body = e.components[PhysicsBodyComponent.self]
        var make = PhysicsMake()
        let shapes = col?.shapes ?? []
        make.shapes = shapes.map(ObjectIdentifier.init)
        if let f = col?.filter { (make.group, make.mask) = (f.group.rawValue, f.mask.rawValue) }
        make.sensor = body == nil || col?.mode == .trigger
        var motion = FTP_KINEMATIC.rawValue
        if let b = body {
            motion = b.mode == .static ? FTP_STATIC.rawValue : b.mode == .kinematic ? FTP_KINEMATIC.rawValue : FTP_DYNAMIC.rawValue
            make.mass = b.massProperties.mass
            make.friction = b.material.dynamicFriction
            make.restitution = b.material.restitution
            make.linearDamping = b.linearDamping
            make.angularDamping = b.angularDamping
            make.gravity = b.isAffectedByGravity ? 1 : 0
            make.continuous = b.isContinuousCollisionDetectionEnabled
            let t = b.isTranslationLocked, r = b.isRotationLocked
            for (i, l) in [t.x, t.y, t.z, r.x, r.y, r.z].enumerated() where l { make.locks |= 1 << UInt32(i) }
        }
        // (a sensor that's still, as everything it might touch can be, would never be looked at)
        if make.sensor && motion == FTP_STATIC.rawValue { motion = FTP_KINEMATIC.rawValue }
        if shapes.contains(where: { if case .mesh = $0.solid { true } else { false } }) { make.meshMotion = motion }

        if let b = bodies[e.id] {
            if b.make == make && b.motion == motion { return }
            let from = b.motion, same = b.make == make
            b.make = make
            b.shapes = shapes
            b.motion = motion
            if same { ftp_set_motion(world, e.id, motion) } else { add(b) }
            if from == FTP_KINEMATIC.rawValue && motion == FTP_DYNAMIC.rawValue && e.components[PhysicsMotionComponent.self] == b.told {
                let v = b.thrown
                ftp_set_velocity(world, e.id, v.linearVelocity.array, v.angularVelocity.array)
            }
            b.trail = []
            b.carried = false
        } else {
            let b = PhysicsBody(e, make, shapes, motion, place(of: e))
            bodies[e.id] = b
            gone[e.id] = nil
            add(b)
        }
    }

    /// Only the entities in `ids` are in it.
    func keep(only ids: Set<UInt64>) {
        for (id, b) in bodies where !ids.contains(id) {
            ftp_remove(world, id)
            bodies[id] = nil
            gone[id] = b.entity
        }
    }

    private func add(_ b: PhysicsBody) {
        var pieces: [ftp_shape] = [], points: [Float] = [], indices: [UInt32] = []
        var spans: [(points: Int, indices: Int)] = []
        for s in b.shapes where !s.bounds.isEmpty {
            spans.append((points.count, indices.count))
            pieces.append(s.piece(b.scale, &points, &indices))
        }
        points.withUnsafeBufferPointer { p in
            indices.withUnsafeBufferPointer { i in
                for k in pieces.indices {
                    if pieces[k].point_count > 0 { pieces[k].points = p.baseAddress! + spans[k].points }
                    if pieces[k].index_count > 0 { pieces[k].indices = i.baseAddress! + spans[k].indices }
                }
                pieces.withUnsafeBufferPointer { s in
                    let m = b.make
                    var def = ftp_body()
                    def.id = b.entity.id
                    def.motion = b.motion
                    def.sensor = m.sensor ? 1 : 0
                    (def.group, def.mask, def.mass) = (m.group, m.mask, m.mass)
                    (def.friction, def.restitution, def.gravity) = (m.friction, m.restitution, m.gravity)
                    (def.linear_damping, def.angular_damping) = (m.linearDamping, m.angularDamping)
                    (def.locks, def.continuous) = (m.locks, m.continuous ? 1 : 0)
                    def.pos = (b.pos.x, b.pos.y, b.pos.z)
                    def.rot = (b.rot.vector.x, b.rot.vector.y, b.rot.vector.z, b.rot.vector.w)
                    def.shapes = s.baseAddress
                    def.shape_count = UInt32(s.count)
                    ftp_add(world, &def)
                }
            }
        }
    }

    // MARK: the step

    private var inverse: simd_float4x4 { base?.worldMatrix.inverse ?? matrix_identity_float4x4 }
    private func place(of e: Entity) -> Transform { Transform(matrix: inverse * e.worldMatrix) }

    /// Runs it `dt` on, and says whether anything in it is on the move.
    func step(_ dt: Float) -> Bool {
        let g = base?.components[PhysicsSimulationComponent.self]?.gravity ?? SIMD3(0, -9.81, 0)
        if g != gravity {
            gravity = g
            ftp_gravity(world, g.array)
        }
        follow(dt)
        ftp_step(world, dt)
        return settle()
    }

    /// Takes the entities the app has moved to where they are, by the end of a step `dt` long
    /// (nil: at once, all but the carried ones).
    func follow(_ dt: Float?) {
        let to = inverse, now = DispatchTime.now().uptimeNanoseconds
        for (id, b) in bodies {
            let t = Transform(matrix: to * b.entity.worldMatrix)
            if any(abs(abs(t.scale) - abs(b.scale)) .> abs(b.scale) * 1e-3 + 1e-6) {
                (b.pos, b.rot, b.scale) = (t.translation, t.rotation, t.scale)
                add(b)
            }
            let kinematic = b.motion == FTP_KINEMATIC.rawValue
            let far = distance(t.translation, b.pos)
            let moved = far > 1e-5 || abs(dot(t.rotation, b.rot)) < 1 - 1e-6
            if kinematic && dt == nil { continue }
            if moved {
                (b.pos, b.rot) = (t.translation, t.rotation)
                if kinematic, let dt, far < b.entity.reach(dt) {
                    ftp_carry(world, id, b.pos.array, b.rot.array, dt)
                    b.carried = true
                } else {
                    ftp_place(world, id, b.pos.array, b.rot.array)
                    if kinematic { ftp_set_velocity(world, id, [0, 0, 0], [0, 0, 0]) }
                    b.trail = []
                }
            } else if b.carried, let dt {
                ftp_carry(world, id, b.pos.array, b.rot.array, dt)   // it's there: it stops
                b.carried = false
            }
            if kinematic && !b.make.sensor {
                b.trail.append((now, b.pos, b.rot))
                while let f = b.trail.first, now - f.time > 100_000_000 { b.trail.removeFirst() }
            }
            if let m = b.entity.components[PhysicsMotionComponent.self], m != b.told {
                b.told = m
                ftp_set_velocity(world, id, m.linearVelocity.array, m.angularVelocity.array)
            }
        }
    }

    /// Puts the entities physics has moved where they are now.
    private func settle() -> Bool {
        var buf = [ftp_moved](repeating: ftp_moved(), count: bodies.count)
        let n = Swift.min(Int(ftp_moves(world, &buf, UInt32(buf.count))), buf.count)
        var busy = false
        let from = base?.worldMatrix ?? matrix_identity_float4x4
        for m in buf[..<n] {
            guard let b = bodies[m.id] else { continue }
            if b.motion == FTP_KINEMATIC.rawValue {
                busy = busy || b.carried
                // one the app gave a speed goes at it; any other goes only where it's carried
                guard let v = b.entity.components[PhysicsMotionComponent.self], v != PhysicsMotionComponent() else { continue }
            }
            busy = true
            let pos = SIMD3(m.pos.0, m.pos.1, m.pos.2), rot = simd_quatf(vector: SIMD4(m.rot.0, m.rot.1, m.rot.2, m.rot.3))
            let parent = b.entity.parent?.worldMatrix ?? matrix_identity_float4x4
            let local = Transform(matrix: parent.inverse * from * Transform(rotation: rot, translation: pos).matrix)
            var t = b.entity.local
            (t.translation, t.rotation) = (local.translation, local.rotation)
            if t != b.entity.local { b.entity.local = t }
            let at = place(of: b.entity)
            (b.pos, b.rot) = (at.translation, at.rotation)
            if b.entity.components.has(PhysicsMotionComponent.self) {
                let v = PhysicsMotionComponent(linearVelocity: SIMD3(m.linear.0, m.linear.1, m.linear.2),
                                               angularVelocity: SIMD3(m.angular.0, m.angular.1, m.angular.2))
                b.entity.store[ObjectIdentifier(PhysicsMotionComponent.self)] = v
                b.told = v
            }
        }
        return busy
    }

    /// Who touched whom in the last step.
    func contacts() -> [Contact] {
        let n = ftp_contacts(world, nil, 0)
        defer { gone = [:] }
        guard n > 0 else { return [] }
        var buf = [ftp_contact](repeating: ftp_contact(), count: Int(n))
        _ = ftp_contacts(world, &buf, n)
        let m = base?.worldMatrix ?? matrix_identity_float4x4
        return buf.compactMap { c in
            guard let a = bodies[c.a]?.entity ?? gone[c.a], let b = bodies[c.b]?.entity ?? gone[c.b] else { return nil }
            return Contact(a: a, b: b, phase: ftp_phase(c.phase), position: (m * SIMD4(c.pos.0, c.pos.1, c.pos.2, 1)).xyz, impulse: c.impulse)
        }
    }

    // MARK: asking it

    /// A push, in the scene's space.
    func push(_ e: Entity, _ kind: ftp_push_kind, _ v: SIMD3<Float>, _ at: SIMD3<Float>?) {
        let m = inverse
        let way = Transform(matrix: m).rotation.act(v)
        if let at {
            ftp_push(world, e.id, kind.rawValue, way.array, (m * SIMD4(at, 1)).xyz.array)
        } else {
            ftp_push(world, e.id, kind.rawValue, way.array, nil)
        }
    }

    func ray(from: SIMD3<Float>, to: SIMD3<Float>, mask: UInt32) -> [Hit] {
        follow(nil)
        var buf = [ftp_hit](repeating: ftp_hit(), count: Swift.max(bodies.count, 1))
        let n = ftp_ray(world, from.array, to.array, mask, &buf, UInt32(buf.count))
        return buf[..<Int(n)].compactMap { h in
            bodies[h.id].map { Hit(entity: $0.entity, position: SIMD3(h.pos.0, h.pos.1, h.pos.2), normal: SIMD3(h.normal.0, h.normal.1, h.normal.2), at: h.at) }
        }
    }
}

extension Entity {
    /// How far it may be carried in a step. One that goes further is put there, and hits nothing
    /// on its way: a hand that's back after being lost somewhere else doesn't sweep the room,
    /// and a joint that's been mistaken for a moment doesn't knock what's round it flying.
    fileprivate func reach(_ dt: Float) -> Float {
        var e: Entity? = self
        while let c = e {
            if c.following != nil { return 5 * dt }   // (a fast swat's fingertips go at 4 m/s)
            e = c.parent
        }
        return 0.25
    }
}

extension SIMD3 where Scalar == Float {
    fileprivate var array: [Float] { [x, y, z] }
}
extension simd_quatf {
    fileprivate var array: [Float] { [vector.x, vector.y, vector.z, vector.w] }
}

extension ShapeResource {
    /// It as physics has it, `scale` times the size; its points go on the end of `points` and `indices`.
    fileprivate func piece(_ scale: SIMD3<Float>, _ points: inout [Float], _ indices: inout [UInt32]) -> ftp_shape {
        let s = abs(scale)
        var p = ftp_shape()
        let place = at * scale
        p.pos = (place.x, place.y, place.z)
        p.rot = (turn.vector.x, turn.vector.y, turn.vector.z, turn.vector.w)
        func put(_ kind: ftp_kind, _ size: SIMD3<Float>) {
            p.kind = kind.rawValue
            p.size = (size.x, size.y, size.z)
        }
        func put(_ kind: ftp_kind, _ given: [Float]) {
            p.kind = kind.rawValue
            for i in stride(from: 0, to: given.count - given.count % 3, by: 3) {
                let v = (turn.act(SIMD3(given[i], given[i + 1], given[i + 2])) + at) * scale
                points += [v.x, v.y, v.z]
            }
            p.point_count = UInt32(given.count / 3)
            p.pos = (0, 0, 0)
            p.rot = (0, 0, 0, 1)
        }
        switch solid {
        case .box(let half): put(FTP_BOX, half * abs(turn.inverse.act(s)))
        case .ball(let r): put(FTP_BALL, SIMD3(r * s.max(), 0, 0))
        case .capsule(let r, let half): put(FTP_CAPSULE, SIMD3(r * Swift.max(s.x, s.z), half * s.y, 0))
        case .hull(let v): put(FTP_HULL, v)
        case .mesh(let v, let idx):
            put(FTP_MESH, v)
            indices += idx
            p.index_count = UInt32(idx.count)
        }
        return p
    }
}
