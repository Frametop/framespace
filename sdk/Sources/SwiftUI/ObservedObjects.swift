// A view's model objects, the older way (Combine's ObservableObject): @StateObject makes one and
// keeps it, @ObservedObject is handed one, and @EnvironmentObject finds one a view above gave with
// .environmentObject(_:). Each has its window built again when the object says it will change.
import Combine
import Dispatch

extension WindowHost {
    /// Builds this window again each time `object` is about to change.
    func watch<O: ObservableObject>(_ object: O) {
        guard let publisher = object.objectWillChange as? ObservableObjectPublisher else { return }
        let scene = self.scene
        publisher.watch(ObjectIdentifier(self)) {
            // after the change, not before it: once whoever is changing it has finished
            DispatchQueue.main.async {
                MainActor.assumeIsolated { AppRuntime.shared?.windows.first { $0.scene == scene }?.invalidate() }
            }
        }
    }
}

/// Bindings to an ObservableObject's properties: `$model.name`.
@dynamicMemberLookup public struct ObservedObjectWrapper<ObjectType: ObservableObject> {
    let object: ObjectType
    public subscript<T>(dynamicMember path: ReferenceWritableKeyPath<ObjectType, T>) -> Binding<T> {
        let object = object
        return Binding(get: { object[keyPath: path] }, set: { object[keyPath: path] = $0 })
    }
}

/// A model object a view is handed.
@propertyWrapper public struct ObservedObject<ObjectType: ObservableObject>: DynamicProperty {
    public typealias Wrapper = ObservedObjectWrapper<ObjectType>
    public var wrappedValue: ObjectType
    public init(wrappedValue: ObjectType) { self.wrappedValue = wrappedValue }
    public init(initialValue: ObjectType) { wrappedValue = initialValue }
    public var projectedValue: Wrapper { Wrapper(object: wrappedValue) }
}

extension ObservedObject: DynamicPropertyBox {
    package func link(_ ctx: BuildContext, _ index: Int) { ctx.window.watch(wrappedValue) }
}

/// A model object a view makes, once, and keeps while it's on screen.
@propertyWrapper public struct StateObject<ObjectType: ObservableObject>: DynamicProperty {
    final class Kept {
        var object: ObjectType?
    }
    let make: () -> ObjectType
    let kept = Kept()

    public init(wrappedValue thunk: @autoclosure @escaping () -> ObjectType) { make = thunk }

    public var wrappedValue: ObjectType {
        if let object = kept.object { return object }
        let object = make()   // (read before its view is in a window: this copy's own)
        kept.object = object
        return object
    }
    public var projectedValue: ObservedObject<ObjectType>.Wrapper { ObservedObjectWrapper(object: wrappedValue) }
}

extension StateObject: DynamicPropertyBox {
    package func link(_ ctx: BuildContext, _ index: Int) {
        let first = ctx.window.keep("\(ctx.path)$\(index)") { () -> Kept in
            let k = Kept()
            k.object = kept.object ?? make()
            return k
        }
        kept.object = first.object
        if let object = first.object { ctx.window.watch(object) }
    }
}

/// A model object a view above put in the environment.
@propertyWrapper public struct EnvironmentObject<ObjectType: ObservableObject>: DynamicProperty {
    public typealias Wrapper = ObservedObjectWrapper<ObjectType>
    final class Found {
        var object: ObjectType?
    }
    let found = Found()
    public init() {}

    public var wrappedValue: ObjectType {
        guard let object = found.object else {
            fatalError("No \(ObjectType.self) in the environment: give it with .environmentObject(_:) on a view above this one")
        }
        return object
    }
    public var projectedValue: Wrapper { Wrapper(object: wrappedValue) }
}

extension EnvironmentObject: DynamicPropertyBox {
    package func link(_ ctx: BuildContext, _ index: Int) {
        found.object = ctx.env.object(ObjectType.self)
        if let object = found.object { ctx.window.watch(object) }
    }
}

extension View {
    /// Puts a model object in the environment, for @EnvironmentObject below.
    public func environmentObject<T: ObservableObject>(_ object: T) -> some View {
        node(env: { $0.setObject(object) })
    }
}
