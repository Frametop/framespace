// Components: what an entity has. The ones ft-space acts on are ModelComponent (what it shows),
// CollisionComponent and InputTargetComponent (taps and drags), HoverEffectComponent (the
// highlight) and OpacityComponent. The rest are kept so apps build, and do nothing yet: physics,
// lighting, shadows, anchoring and the like.
import Foundation
import SwiftUI
import simd

public protocol Component {
    static func registerComponent()
}
extension Component {
    public static func registerComponent() {}
}

/// An entity's components, one of each type.
@MainActor public struct ComponentSet {
    let entity: Entity

    public subscript<T: Component>(_ type: T.Type) -> T? {
        get {
            if type == Transform.self { return entity.local as? T }
            return entity.store[ObjectIdentifier(type)] as? T
        }
        nonmutating set {
            if type == Transform.self {
                entity.local = (newValue as? Transform) ?? Transform()
                return
            }
            entity.store[ObjectIdentifier(type)] = newValue
            RealitySync.touch()
        }
    }
    public subscript(componentType type: any Component.Type) -> (any Component)? {
        get { type == Transform.self ? entity.local : entity.store[ObjectIdentifier(type)] }
        nonmutating set {
            if type == Transform.self {
                entity.local = (newValue as? Transform) ?? Transform()
                return
            }
            entity.store[ObjectIdentifier(type)] = newValue
            RealitySync.touch()
        }
    }
    public func set<T: Component>(_ c: T) { put(c) }
    public func set(_ cs: [any Component]) { for c in cs { put(c) } }
    private func put(_ c: any Component) {
        if let t = c as? Transform {
            entity.local = t
            return
        }
        entity.store[ObjectIdentifier(Swift.type(of: c))] = c
        RealitySync.touch()
    }
    public func has(_ type: any Component.Type) -> Bool { type == Transform.self || entity.store[ObjectIdentifier(type)] != nil }
    public func remove(_ type: any Component.Type) {
        if entity.store.removeValue(forKey: ObjectIdentifier(type)) != nil { RealitySync.touch() }
    }
    public func removeAll() {
        entity.store = [:]
        RealitySync.touch()
    }
    public var count: Int { entity.store.count + 1 }
}

// MARK: what it shows

public struct ModelComponent: Component {
    public var mesh: MeshResource
    public var materials: [Material]
    public var boundsMargin: Float = 0
    public init(mesh: MeshResource, materials: [Material]) {
        self.mesh = mesh
        self.materials = materials
    }
}

public struct OpacityComponent: Component {
    public var opacity: Float
    public init(opacity: Float = 1) { self.opacity = opacity }
}

// MARK: input

public struct CollisionComponent: Component {
    public enum Mode: Sendable { case `default`, trigger, colliding }
    public var shapes: [ShapeResource]
    public var mode: Mode
    public var filter: CollisionFilter
    public var isStatic: Bool
    public init(shapes: [ShapeResource], mode: Mode = .default, filter: CollisionFilter = .default) {
        self.shapes = shapes
        self.mode = mode
        self.filter = filter
        isStatic = false
    }
    public init(shapes: [ShapeResource], isStatic: Bool, filter: CollisionFilter = .default) {
        self.shapes = shapes
        mode = .default
        self.filter = filter
        self.isStatic = isStatic
    }
    /// The box round its shapes, in its entity's space.
    package var bounds: BoundingBox { shapes.reduce(BoundingBox()) { $0.union($1.bounds) } }
}

public struct CollisionGroup: OptionSet, Hashable, Sendable {
    public let rawValue: UInt32
    public init(rawValue: UInt32) { self.rawValue = rawValue }
    public static let `default` = CollisionGroup(rawValue: 1)
    public static let all = CollisionGroup(rawValue: .max)
}

public struct CollisionFilter: Equatable, Sendable {
    public var group: CollisionGroup
    public var mask: CollisionGroup
    public init(group: CollisionGroup, mask: CollisionGroup) {
        self.group = group
        self.mask = mask
    }
    public static let `default` = CollisionFilter(group: .default, mask: .all)
    public static let sensor = CollisionFilter(group: .all, mask: .all)
}

public struct InputTargetComponent: Component {
    public struct InputType: OptionSet, Sendable {
        public let rawValue: Int
        public init(rawValue: Int) { self.rawValue = rawValue }
        public static let direct = InputType(rawValue: 1)
        public static let indirect = InputType(rawValue: 2)
        public static let all: InputType = [.direct, .indirect]
    }
    public var allowedInputTypes: InputType
    public var isEnabled = true
    public init(allowedInputTypes: InputType = .all) { self.allowedInputTypes = allowedInputTypes }
}

public struct HoverEffectComponent: Component {
    public struct SpotlightHoverEffectStyle: Sendable {
        public var color: UIColor?
        public var strength: Float
        public init(color: UIColor? = nil, strength: Float = 1) {
            self.color = color
            self.strength = strength
        }
    }
    public struct HighlightHoverEffectStyle: Sendable {
        public var color: UIColor?
        public var strength: Float
        public init(color: UIColor? = nil, strength: Float = 1) {
            self.color = color
            self.strength = strength
        }
    }
    public enum HoverEffect: Sendable {
        case spotlight(SpotlightHoverEffectStyle)
        case highlight(HighlightHoverEffectStyle)
    }
    public var hoverEffect: HoverEffect
    public init() { hoverEffect = .spotlight(SpotlightHoverEffectStyle()) }
    public init(_ effect: HoverEffect) { hoverEffect = effect }
}

// MARK: kept, without effect yet

public struct PhysicsBodyComponent: Component {
    public var shapes: [ShapeResource]
    public var mass: Float
    public var mode: PhysicsBodyMode
    public var isAffectedByGravity = true
    public var material: PhysicsMaterialResource?
    public init(shapes: [ShapeResource], mass: Float, material: PhysicsMaterialResource? = nil, mode: PhysicsBodyMode = .dynamic) {
        self.shapes = shapes
        self.mass = mass
        self.material = material
        self.mode = mode
    }
    public init() {
        shapes = []
        mass = 1
        mode = .dynamic
    }
}

public enum PhysicsBodyMode: Sendable { case `static`, kinematic, dynamic }

public final class PhysicsMaterialResource: @unchecked Sendable {
    public static let `default` = PhysicsMaterialResource()
    public static func generate(staticFriction: Float = 0.8, dynamicFriction: Float = 0.6, restitution: Float = 0.5) -> PhysicsMaterialResource {
        PhysicsMaterialResource()
    }
    public static func generate(friction: Float = 0.8, restitution: Float = 0.8) -> PhysicsMaterialResource { PhysicsMaterialResource() }
}

public struct PhysicsMotionComponent: Component {
    public var linearVelocity: SIMD3<Float>
    public var angularVelocity: SIMD3<Float>
    public init(linearVelocity: SIMD3<Float> = .zero, angularVelocity: SIMD3<Float> = .zero) {
        self.linearVelocity = linearVelocity
        self.angularVelocity = angularVelocity
    }
}

public struct GroundingShadowComponent: Component {
    public var castsShadow: Bool
    public init(castsShadow: Bool) { self.castsShadow = castsShadow }
}

public struct ImageBasedLightComponent: Component {
    public enum Source { case none, single(EnvironmentResource) }
    public var source: Source
    public var intensityExponent: Float
    public var inheritsRotation = false
    public init(source: Source, intensityExponent: Float = 0) {
        self.source = source
        self.intensityExponent = intensityExponent
    }
}

public struct ImageBasedLightReceiverComponent: Component {
    public var imageBasedLight: Entity
    public init(imageBasedLight: Entity) { self.imageBasedLight = imageBasedLight }
}

public final class EnvironmentResource: @unchecked Sendable {
    public convenience init(named name: String, in bundle: Bundle? = nil) async throws { self.init() }
    public static func load(named name: String, in bundle: Bundle? = nil) throws -> EnvironmentResource { EnvironmentResource() }
    init() {}
}

public struct AccessibilityComponent: Component {
    public var isAccessibilityElement = false
    public var label: LocalizedStringResource?
    public var value: LocalizedStringResource?
    public var customActions: [LocalizedStringResource] = []
    public init() {}
}

public struct BillboardComponent: Component {
    public init() {}
}

public struct AnchoringComponent: Component {
    public enum Target: Sendable {
        case world(transform: simd_float4x4)
        case head
        case hand(Chirality, location: HandLocation)
        case plane(Alignment, classification: Classification, minimumBounds: SIMD2<Float>)
        case image(group: String, name: String)
    }
    public enum Chirality: Sendable { case left, right, either }
    public enum HandLocation: Sendable { case wrist, palm, thumbTip, indexFingerTip, aboveHand }
    public struct Alignment: OptionSet, Sendable {
        public let rawValue: Int
        public init(rawValue: Int) { self.rawValue = rawValue }
        public static let horizontal = Alignment(rawValue: 1), vertical = Alignment(rawValue: 2), any: Alignment = [.horizontal, .vertical]
    }
    public struct Classification: OptionSet, Sendable {
        public let rawValue: Int
        public init(rawValue: Int) { self.rawValue = rawValue }
        public static let wall = Classification(rawValue: 1), floor = Classification(rawValue: 2), ceiling = Classification(rawValue: 4)
        public static let table = Classification(rawValue: 8), seat = Classification(rawValue: 16), any = Classification(rawValue: 0xffff)
    }
    public enum TrackingMode: Sendable { case continuous, once }
    public var target: Target
    public var trackingMode: TrackingMode
    public init(_ target: Target, trackingMode: TrackingMode = .continuous) {
        self.target = target
        self.trackingMode = trackingMode
    }
}
