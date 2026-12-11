// What an entity has to take part in physics (Physics.swift): a body with a mass and a material,
// a speed, and a simulation of its own for what's under it. And the pushes an app can give one.
import CFTSpacePhysics
import simd

public struct PhysicsMassProperties: Sendable {
    public var mass: Float
    /// Kept, not used: what turns a body is worked out from its shape.
    public var inertia: SIMD3<Float>
    public var centerOfMass: (position: SIMD3<Float>, orientation: simd_quatf)
    public static let `default` = PhysicsMassProperties(mass: 1)

    public init(mass: Float = 1, inertia: SIMD3<Float> = SIMD3(repeating: 0.1),
                centerOfMass: (position: SIMD3<Float>, orientation: simd_quatf) = (.zero, simd_quatf())) {
        self.mass = mass
        self.inertia = inertia
        self.centerOfMass = centerOfMass
    }
    public init(shape: ShapeResource, mass: Float) { self.init(mass: mass) }
    public init(shape: ShapeResource, density: Float) { self.init(mass: shape.volume * density) }
}

/// An entity physics moves, or that other bodies bump into. Its shape is its CollisionComponent's:
/// without one it meets nothing.
public struct PhysicsBodyComponent: Component {
    public var massProperties: PhysicsMassProperties
    public var material: PhysicsMaterialResource
    public var mode: PhysicsBodyMode
    public var isAffectedByGravity = true
    /// Checked along its way and not only where it ends up, so a fast one doesn't pass through a thin one.
    public var isContinuousCollisionDetectionEnabled = false
    public var isTranslationLocked: (x: Bool, y: Bool, z: Bool) = (false, false, false)
    public var isRotationLocked: (x: Bool, y: Bool, z: Bool) = (false, false, false)
    public var linearDamping: Float = 0.05
    public var angularDamping: Float = 0.05

    public init(massProperties: PhysicsMassProperties = .default, material: PhysicsMaterialResource? = nil, mode: PhysicsBodyMode = .dynamic) {
        self.massProperties = massProperties
        self.material = material ?? .default
        self.mode = mode
    }
    public init(shapes: [ShapeResource], mass: Float, material: PhysicsMaterialResource? = nil, mode: PhysicsBodyMode = .dynamic) {
        self.init(massProperties: PhysicsMassProperties(mass: mass), material: material, mode: mode)
    }
    public init(shapes: [ShapeResource], density: Float, material: PhysicsMaterialResource? = nil, mode: PhysicsBodyMode = .dynamic) {
        self.init(massProperties: PhysicsMassProperties(mass: shapes.reduce(0) { $0 + $1.volume } * density), material: material, mode: mode)
    }
}

/// Static: stays. Kinematic: goes where the app puts it, pushing what it meets. Dynamic: falls and is pushed.
public enum PhysicsBodyMode: Sendable { case `static`, kinematic, dynamic }

public final class PhysicsMaterialResource: Sendable {
    public let staticFriction: Float, dynamicFriction: Float, restitution: Float
    public static let `default` = PhysicsMaterialResource(0.6, 0.6, 0.2)
    public static func generate(staticFriction: Float = 0.8, dynamicFriction: Float = 0.6, restitution: Float = 0.5) -> PhysicsMaterialResource {
        PhysicsMaterialResource(staticFriction, dynamicFriction, restitution)
    }
    public static func generate(friction: Float = 0.8, restitution: Float = 0.8) -> PhysicsMaterialResource {
        PhysicsMaterialResource(friction, friction, restitution)
    }
    private init(_ s: Float, _ d: Float, _ r: Float) {
        staticFriction = s
        dynamicFriction = d
        restitution = r
    }
}

/// A body's speed: physics keeps it as it goes, and takes it from the app when that changes it.
public struct PhysicsMotionComponent: Component, Equatable {
    public var linearVelocity: SIMD3<Float>
    public var angularVelocity: SIMD3<Float>
    public init(linearVelocity: SIMD3<Float> = .zero, angularVelocity: SIMD3<Float> = .zero) {
        self.linearVelocity = linearVelocity
        self.angularVelocity = angularVelocity
    }
}

/// What's under its entity is simulated apart, in that entity's own space.
public struct PhysicsSimulationComponent: Component {
    public var gravity = SIMD3<Float>(0, -9.81, 0)
    public init() {}
    /// The entity `entity`'s physics runs under: the nearest with one of these, or nil for its scene's.
    @MainActor public static func nearestSimulationEntity(for entity: Entity) -> Entity? {
        var e: Entity? = entity
        while let c = e {
            if c.components.has(PhysicsSimulationComponent.self) { return c }
            e = c.parent
        }
        return nil
    }
}

public enum PhysicsSimulationEvents {
    public struct WillSimulate: Event { public let simulationRootEntity: Entity?; public let deltaTime: Double }
    public struct DidSimulate: Event { public let simulationRootEntity: Entity?; public let deltaTime: Double }
}

// MARK: pushing one

/// Each in `reference`'s space (nil: the scene's). Forces push through the next step.
@MainActor extension HasPhysicsBody {
    public func addForce(_ force: SIMD3<Float>, relativeTo reference: Entity?) { push(FTP_FORCE, force, nil, reference) }
    public func addForce(_ force: SIMD3<Float>, at position: SIMD3<Float>, relativeTo reference: Entity?) { push(FTP_FORCE, force, position, reference) }
    public func addTorque(_ torque: SIMD3<Float>, relativeTo reference: Entity?) { push(FTP_TORQUE, torque, nil, reference) }
    public func applyLinearImpulse(_ impulse: SIMD3<Float>, relativeTo reference: Entity?) { push(FTP_IMPULSE, impulse, nil, reference) }
    public func applyAngularImpulse(_ impulse: SIMD3<Float>, relativeTo reference: Entity?) { push(FTP_TURN_IMPULSE, impulse, nil, reference) }
    public func applyImpulse(_ impulse: SIMD3<Float>, at position: SIMD3<Float>, relativeTo reference: Entity?) {
        push(FTP_IMPULSE, impulse, position, reference)
    }
    public func clearForcesAndTorques() { Physics.shared.unpush(self) }

    /// There, and still.
    public func resetPhysicsTransform(_ transform: Transform = .identity, recursive: Bool = true) {
        func reset(_ e: Entity) {
            if e.components.has(PhysicsBodyComponent.self) { e.components.set(PhysicsMotionComponent()) }
            if recursive { for k in e.kids { reset(k) } }
        }
        self.transform = transform
        reset(self)
    }

    private func push(_ kind: ftp_push_kind, _ v: SIMD3<Float>, _ at: SIMD3<Float>?, _ reference: Entity?) {
        let turn = reference?.orientation(relativeTo: nil) ?? simd_quatf()
        let place = at.map { reference?.convert(position: $0, to: nil) ?? $0 }
        Physics.shared.push(self, kind, turn.act(v), place)
    }
}
