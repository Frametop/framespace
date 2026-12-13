// Gestures on entities: .targetedToAnyEntity() and .targetedToEntity(_:), as RealityKit adds
// them to SwiftUI's gestures. The window hands a RealityView's gestures the entity a tap or a
// drag landed on (Window.swift); these keep only those on an entity, or on the one asked for or
// under it, and give the entity with the value.
import SwiftUI
import simd

/// A gesture's value, and the entity it's on.
@dynamicMemberLookup
public struct EntityTargetValue<Value> {
    public let entity: Entity
    public let gestureValue: Value

    public subscript<T>(dynamicMember path: KeyPath<Value, T>) -> T { gestureValue[keyPath: path] }

    /// A point in the view's space (`.local`: points, y down) in `entity`'s (metres, y up).
    @MainActor public func convert<S: CoordinateSpace3D>(_ point: Point3D, from space: S, to entity: Entity) -> SIMD3<Float> {
        host?.toEntity(point, entity) ?? .zero
    }
    @MainActor public func convert<S: CoordinateSpace3D>(_ point: SIMD3<Float>, from entity: Entity, to space: S) -> Point3D {
        host?.fromEntity(point, entity) ?? .zero
    }
    /// A device orientation from the view's axes into the target's axes.
    @MainActor public func convert<S: CoordinateSpace3D>(rotation: Rotation3D, from space: S, to entity: Entity) -> simd_quatf {
        entity.orientation(relativeTo: nil).inverse * rotation.content
    }
    /// A vector, such as a drag's translation3D.
    @MainActor public func convert<S: CoordinateSpace3D>(_ vector: Vector3D, from space: S, to entity: Entity) -> SIMD3<Float> {
        convert(Point3D(vector), from: space, to: entity) - convert(Point3D.zero, from: space, to: entity)
    }
    @MainActor public func convert<S: CoordinateSpace3D>(_ vector: SIMD3<Float>, from entity: Entity, to space: S) -> Vector3D {
        let a: Point3D = convert(vector, from: entity, to: space), b: Point3D = convert(SIMD3<Float>.zero, from: entity, to: space)
        return a - b
    }

    /// Into the scene's space, or an entity's, whichever the app asks for by name (`to: .scene`).
    @MainActor public func convert<S: CoordinateSpace3D, R: RealityCoordinateSpace>(_ point: Point3D, from space: S, to other: R) -> SIMD3<Float> {
        if let e = other as? Entity { return convert(point, from: space, to: e) }
        guard let host else { return .zero }
        return host.root.convert(position: host.toEntity(point, nil), to: nil)
    }

    @MainActor private var host: RealityHost? { entity.contentRoot?.host }
}

/// A space RealityKit can give points in: an entity's, or the scene's.
public protocol RealityCoordinateSpace {}
extension Entity: RealityCoordinateSpace {}
public struct SceneRealityCoordinateSpace: RealityCoordinateSpace { public init() {} }
extension RealityCoordinateSpace where Self == SceneRealityCoordinateSpace {
    public static var scene: SceneRealityCoordinateSpace { .init() }
}

extension Gesture {
    /// Only on entities (with an InputTargetComponent and a CollisionComponent, here or above).
    public func targetedToAnyEntity() -> _HandledGesture<EntityTargetValue<Value>> {
        onEntities { e, v in (e.entity as? Entity).map { EntityTargetValue(entity: $0, gestureValue: v) } }
    }
    /// Only on `entity`, or an entity under it.
    public func targetedToEntity(_ entity: Entity) -> _HandledGesture<EntityTargetValue<Value>> {
        onEntities { e, v in
            guard let hit = e.entity as? Entity else { return nil }
            var a: Entity? = hit
            while let x = a, x !== entity { a = x.parent }
            return a == nil ? nil : EntityTargetValue(entity: hit, gestureValue: v)
        }
    }
    /// Only on entities `predicate` takes.
    public func targetedToEntity(where predicate: QueryPredicate<Entity>) -> _HandledGesture<EntityTargetValue<Value>> {
        onEntities { e, v in
            guard let hit = e.entity as? Entity, predicate.test(hit) else { return nil }
            return EntityTargetValue(entity: hit, gestureValue: v)
        }
    }

    private func onEntities(_ f: @escaping (_GestureEvent, Value) -> EntityTargetValue<Value>?) -> _HandledGesture<EntityTargetValue<Value>> {
        var r = _recognizer().mapped(f)
        r.entityOnly = true
        return _HandledGesture(r)
    }
}
