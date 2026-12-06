// Entities, as RealityKit has them: a tree of objects, each with a transform and a set of
// components that say what it shows and how it takes input. Changing any of it marks the
// shared space for a sync (Sync.swift), which sends what changed before the next commit.
import Dispatch
import Foundation
import SwiftUI
import simd

@MainActor @preconcurrency open class Entity: Hashable, Identifiable {
    public typealias ID = UInt64
    private static var counter: UInt64 = 0

    public nonisolated let id: UInt64
    public var name: String = "" { didSet { RealitySync.touch() } }
    public private(set) weak var parent: Entity?
    package var kids: [Entity] = []
    package var store: [ObjectIdentifier: any Component] = [:]
    package var local = Transform() { didSet { RealitySync.touch() } }
    public var isEnabled = true { didSet { RealitySync.touch() } }
    /// What the sync last sent of it (Sync.swift).
    package var wire: Wire?

    public required init() {
        Entity.counter += 1
        id = Entity.counter
    }

    public nonisolated static func == (a: Entity, b: Entity) -> Bool { a === b }
    public nonisolated func hash(into h: inout Hasher) { h.combine(ObjectIdentifier(self)) }

    // MARK: components

    public var components: ComponentSet {
        get { ComponentSet(entity: self) }
        set {}
    }

    public var transform: Transform {
        get { local }
        set { local = newValue }
    }
    public var position: SIMD3<Float> {
        get { local.translation }
        set { local.translation = newValue }
    }
    public var orientation: simd_quatf {
        get { local.rotation }
        set { local.rotation = newValue }
    }
    public var scale: SIMD3<Float> {
        get { local.scale }
        set { local.scale = newValue }
    }

    public var isEnabledInHierarchy: Bool { isEnabled && (parent?.isEnabledInHierarchy ?? true) }
    /// Enabled and in a RealityView that shows.
    public var isActive: Bool { isEnabledInHierarchy && contentRoot?.host != nil }
    public var isAnchored: Bool { false }
    public var anchor: HasAnchoring? { nil }

    /// The RealityView this entity is in, if it's in one.
    package var contentRoot: ContentRoot? {
        var e: Entity? = self
        while let c = e {
            if let root = c as? ContentRoot { return root }
            e = c.parent
        }
        return nil
    }
    public var scene: Scene? { contentRoot?.host?.scene }

    // MARK: the tree

    public var children: ChildCollection {
        get { ChildCollection(entity: self) }
        set {}
    }

    public func addChild(_ child: Entity, preservingWorldTransform: Bool = false) {
        child.setParent(self, preservingWorldTransform: preservingWorldTransform)
    }
    public func removeChild(_ child: Entity, preservingWorldTransform: Bool = false) {
        guard child.parent === self else { return }
        child.setParent(nil, preservingWorldTransform: preservingWorldTransform)
    }
    public func removeFromParent(preservingWorldTransform: Bool = false) {
        setParent(nil, preservingWorldTransform: preservingWorldTransform)
    }
    public func setParent(_ newParent: Entity?, preservingWorldTransform: Bool = false) {
        if newParent === parent { return }
        var e = newParent
        while let a = e {
            precondition(a !== self, "an entity can't go under itself")
            e = a.parent
        }
        let world = worldMatrix
        if let p = parent { p.kids.removeAll { $0 === self } }
        parent = newParent
        newParent?.kids.append(self)
        if preservingWorldTransform { setTransformMatrix(world, relativeTo: nil) }
        RealitySync.touch()
    }
    package func insertChild(_ child: Entity, at index: Int) {
        child.setParent(self)
        kids.removeAll { $0 === child }
        kids.insert(child, at: Swift.min(index, kids.count))
    }

    /// The first entity named `name`, here or below, depth first.
    public func findEntity(named name: String) -> Entity? {
        if self.name == name { return self }
        for k in kids {
            if let found = k.findEntity(named: name) { return found }
        }
        return nil
    }

    /// A copy, with its components; its children copied too when `recursive`.
    public func clone(recursive: Bool) -> Self {
        let c = type(of: self).init()
        c.copy(from: self)
        if recursive { for k in kids { c.addChild(k.clone(recursive: true)) } }
        return c
    }

    /// Takes `other`'s name, transform and components, and its children (Entity(named:)).
    package func adopt(_ other: Entity) {
        copy(from: other)
        for k in other.kids { addChild(k) }
    }

    private func copy(from other: Entity) {
        name = other.name
        local = other.local
        isEnabled = other.isEnabled
        store = other.store
    }

    // MARK: spaces

    /// To the space the RealityView's content is in (nil: the scene's).
    package var worldMatrix: simd_float4x4 { (parent?.worldMatrix ?? matrix_identity_float4x4) * local.matrix }

    private static func space(_ e: Entity?) -> simd_float4x4 { e?.worldMatrix ?? matrix_identity_float4x4 }

    public func transformMatrix(relativeTo reference: Entity?) -> simd_float4x4 {
        Entity.space(reference).inverse * worldMatrix
    }
    public func setTransformMatrix(_ m: simd_float4x4, relativeTo reference: Entity?) {
        local = Transform(matrix: Entity.space(parent).inverse * Entity.space(reference) * m)
    }
    public func position(relativeTo reference: Entity?) -> SIMD3<Float> { transformMatrix(relativeTo: reference).columns.3.xyz }
    public func setPosition(_ p: SIMD3<Float>, relativeTo reference: Entity?) {
        var t = Transform(matrix: transformMatrix(relativeTo: reference))
        t.translation = p
        setTransformMatrix(t.matrix, relativeTo: reference)
    }
    public func orientation(relativeTo reference: Entity?) -> simd_quatf { Transform(matrix: transformMatrix(relativeTo: reference)).rotation }
    public func setOrientation(_ q: simd_quatf, relativeTo reference: Entity?) {
        var t = Transform(matrix: transformMatrix(relativeTo: reference))
        t.rotation = q
        setTransformMatrix(t.matrix, relativeTo: reference)
    }
    public func scale(relativeTo reference: Entity?) -> SIMD3<Float> { Transform(matrix: transformMatrix(relativeTo: reference)).scale }
    public func setScale(_ s: SIMD3<Float>, relativeTo reference: Entity?) {
        var t = Transform(matrix: transformMatrix(relativeTo: reference))
        t.scale = s
        setTransformMatrix(t.matrix, relativeTo: reference)
    }
    public func convert(transform t: Transform, from reference: Entity?) -> Transform {
        Transform(matrix: worldMatrix.inverse * Entity.space(reference) * t.matrix)
    }
    public func convert(transform t: Transform, to reference: Entity?) -> Transform {
        Transform(matrix: Entity.space(reference).inverse * worldMatrix * t.matrix)
    }
    public func convert(position p: SIMD3<Float>, from reference: Entity?) -> SIMD3<Float> {
        (worldMatrix.inverse * Entity.space(reference) * SIMD4(p, 1)).xyz
    }
    public func convert(position p: SIMD3<Float>, to reference: Entity?) -> SIMD3<Float> {
        (Entity.space(reference).inverse * worldMatrix * SIMD4(p, 1)).xyz
    }
    public func convert(direction d: SIMD3<Float>, from reference: Entity?) -> SIMD3<Float> {
        (worldMatrix.inverse * Entity.space(reference) * SIMD4(d, 0)).xyz
    }
    public func convert(direction d: SIMD3<Float>, to reference: Entity?) -> SIMD3<Float> {
        (Entity.space(reference).inverse * worldMatrix * SIMD4(d, 0)).xyz
    }
    public func convert(normal n: SIMD3<Float>, from reference: Entity?) -> SIMD3<Float> {
        normalize((Entity.space(reference).inverse * worldMatrix).transpose * SIMD4(n, 0)).xyz
    }
    public func convert(normal n: SIMD3<Float>, to reference: Entity?) -> SIMD3<Float> {
        normalize((worldMatrix.inverse * Entity.space(reference)).transpose * SIMD4(n, 0)).xyz
    }

    public enum ForwardDirection: Sendable {
        case positiveZ, negativeZ
    }
    /// Turns it to face `target` from `position`, both in `reference`'s space.
    public func look(at target: SIMD3<Float>, from position: SIMD3<Float>, upVector: SIMD3<Float> = SIMD3(0, 1, 0), relativeTo reference: Entity?,
                     forward: ForwardDirection = .negativeZ) {
        var f = target - position
        guard simd.length(f) > 1e-6 else { return setPosition(position, relativeTo: reference) }
        f = normalize(f)
        let z = forward == .negativeZ ? -f : f
        var x = cross(upVector, z)
        if simd.length(x) < 1e-6 { x = cross(SIMD3(1, 0, 0), z) }
        x = normalize(x)
        let y = cross(z, x)
        let s = scale(relativeTo: reference)
        let m = simd_float4x4(SIMD4(x * s.x, 0), SIMD4(y * s.y, 0), SIMD4(z * s.z, 0), SIMD4(position, 1))
        setTransformMatrix(m, relativeTo: reference)
    }

    // MARK: size and collision

    /// The box round what it shows (and its children's, when `recursive`), in `reference`'s space.
    public func visualBounds(recursive: Bool = true, relativeTo reference: Entity?, excludeInactive: Bool = false) -> BoundingBox {
        let toRef = Entity.space(reference).inverse
        var box = BoundingBox()
        func walk(_ e: Entity) {
            if excludeInactive && !e.isEnabled { return }
            if let m = e.components[ModelComponent.self] { box.formUnion(m.mesh.bounds.transformed(by: toRef * e.worldMatrix)) }
            if recursive { for k in e.kids { walk(k) } }
        }
        walk(self)
        return box
    }

    /// Gives it (and its children, when `recursive`) a collision box round what it shows.
    public func generateCollisionShapes(recursive: Bool, static isStatic: Bool = false) {
        if let m = components[ModelComponent.self], !m.mesh.bounds.isEmpty {
            let b = m.mesh.bounds
            components.set(CollisionComponent(shapes: [ShapeResource.generateBox(size: b.extents).offsetBy(translation: b.center)], isStatic: isStatic))
        }
        if recursive { for k in kids { k.generateCollisionShapes(recursive: true, static: isStatic) } }
    }

    // MARK: animation

    public var availableAnimations: [AnimationResource] { [] }

    /// Moves it to `target` over `duration`, eased by `timingFunction`.
    @discardableResult
    public func move(to target: Transform, relativeTo reference: Entity?, duration: TimeInterval = 0,
                     timingFunction: AnimationTimingFunction = .default) -> AnimationPlaybackController {
        let goal = Transform(matrix: Entity.space(parent).inverse * Entity.space(reference) * target.matrix)
        return Animator.shared.move(self, to: goal, duration: duration, timing: timingFunction)
    }
    @discardableResult
    public func move(to target: simd_float4x4, relativeTo reference: Entity?, duration: TimeInterval = 0,
                     timingFunction: AnimationTimingFunction = .default) -> AnimationPlaybackController {
        move(to: Transform(matrix: target), relativeTo: reference, duration: duration, timingFunction: timingFunction)
    }
    @discardableResult
    public func playAnimation(_ animation: AnimationResource, transitionDuration: TimeInterval = 0, startsPaused: Bool = false) -> AnimationPlaybackController {
        animation.play(on: self, startsPaused: startsPaused)
    }
    public func stopAllAnimations(recursive: Bool = true) {
        Animator.shared.stop(self)
        if recursive { for k in kids { k.stopAllAnimations(recursive: true) } }
    }
}

/// An entity's children: a view onto its tree.
public struct ChildCollection: RandomAccessCollection {
    let entity: Entity
    public var startIndex: Int { 0 }
    public var endIndex: Int { MainActor.assumeIsolated { entity.kids.count } }
    public subscript(i: Int) -> Entity { MainActor.assumeIsolated { entity.kids[i] } }

    @MainActor public func append(_ child: Entity) { entity.addChild(child) }
    @MainActor public func append<S: Sequence>(contentsOf s: S) where S.Element: Entity { for c in s { entity.addChild(c) } }
    @MainActor public func insert(_ child: Entity, at index: Int) { entity.insertChild(child, at: index) }
    @MainActor public func remove(_ child: Entity) { entity.removeChild(child) }
    @MainActor public func remove(at index: Int) { entity.removeChild(entity.kids[index]) }
    @MainActor public func removeAll() { for c in entity.kids { entity.removeChild(c) } }
    @MainActor public func removeAll(where p: (Entity) -> Bool) { for c in entity.kids where p(c) { entity.removeChild(c) } }
    @MainActor public func replaceAll<S: Sequence>(_ s: S) where S.Element: Entity {
        removeAll()
        append(contentsOf: s)
    }
}

// MARK: entity kinds

public protocol HasTransform: Entity {}
public protocol HasHierarchy: Entity {}
public protocol HasModel: HasTransform {}
public protocol HasCollision: HasTransform {}
public protocol HasPhysicsBody: HasCollision {}
public protocol HasPhysicsMotion: HasPhysicsBody {}
public typealias HasPhysics = HasPhysicsBody & HasPhysicsMotion
public protocol HasAnchoring: Entity {}

extension Entity: HasTransform, HasHierarchy {}

@MainActor extension HasModel {
    public var model: ModelComponent? {
        get { components[ModelComponent.self] }
        set { components[ModelComponent.self] = newValue }
    }
}
@MainActor extension HasCollision {
    public var collision: CollisionComponent? {
        get { components[CollisionComponent.self] }
        set { components[CollisionComponent.self] = newValue }
    }
}
@MainActor extension HasPhysicsBody {
    public var physicsBody: PhysicsBodyComponent? {
        get { components[PhysicsBodyComponent.self] }
        set { components[PhysicsBodyComponent.self] = newValue }
    }
}
@MainActor extension HasPhysicsMotion {
    public var physicsMotion: PhysicsMotionComponent? {
        get { components[PhysicsMotionComponent.self] }
        set { components[PhysicsMotionComponent.self] = newValue }
    }
}

/// An entity that shows a mesh.
@MainActor @preconcurrency open class ModelEntity: Entity, HasModel, HasPhysics {
    public required init() { super.init() }
    public init(mesh: MeshResource, materials: [Material] = []) {
        super.init()
        model = ModelComponent(mesh: mesh, materials: materials)
    }
    public init(mesh: MeshResource, materials: [Material] = [], collisionShape: ShapeResource, mass: Float) {
        super.init()
        model = ModelComponent(mesh: mesh, materials: materials)
        collision = CollisionComponent(shapes: [collisionShape])
        physicsBody = PhysicsBodyComponent(shapes: [collisionShape], mass: mass)
    }
    public init(mesh: MeshResource, materials: [Material] = [], collisionShapes: [ShapeResource], mass: Float) {
        super.init()
        model = ModelComponent(mesh: mesh, materials: materials)
        collision = CollisionComponent(shapes: collisionShapes)
        physicsBody = PhysicsBodyComponent(shapes: collisionShapes, mass: mass)
    }
}

/// Anchors don't follow the world in the shared space: an anchor entity is a plain entity there,
/// as visionOS has it outside an immersive space.
@MainActor @preconcurrency open class AnchorEntity: Entity, HasAnchoring {
    public required init() { super.init() }
    public init(_ target: AnchoringComponent.Target, trackingMode: AnchoringComponent.TrackingMode = .continuous) {
        super.init()
        components.set(AnchoringComponent(target, trackingMode: trackingMode))
    }
    public init(world position: SIMD3<Float>) {
        super.init()
        self.position = position
    }
    public init(world transform: simd_float4x4) {
        super.init()
        self.transform = Transform(matrix: transform)
    }
}

/// The SwiftUI view an attachment shows, placed by the app like any entity.
@MainActor @preconcurrency open class ViewAttachmentEntity: Entity {
    public required init() { super.init() }
    /// Its size, metres, round its middle.
    public package(set) var attachmentBounds = BoundingBox()
    public var bounds: BoundingBox { attachmentBounds }
    /// Its view as last drawn, and the layer that shows it (Sync.swift).
    package var drawing: Drawing?
    package let layer = DetachedLayer()
}
