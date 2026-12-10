// A view's state and what it reads from around it: @State, @Binding, @Bindable, @Environment
// and EnvironmentValues. A view struct is made afresh each time its parent's body runs, so its
// @State keeps its value in its window (WindowHost), under the view's place in the tree, and the
// window points each new copy at it before reading the body (BuildContext.inject).
import Observation

/// A stored property a window fills in before it reads a view's body.
@MainActor package protocol DynamicPropertyBox {
    func link(_ ctx: BuildContext, _ index: Int)
}

public protocol DynamicProperty {}

package final class StateStorage<Value> {
    var value: Value
    var target: StateStorage<Value>?
    weak var window: WindowHost?
    init(_ value: Value) { self.value = value }
    var live: StateStorage<Value> { target ?? self }
}

@propertyWrapper public struct State<Value>: DynamicProperty {
    let storage: StateStorage<Value>
    public init(wrappedValue: Value) { storage = StateStorage(wrappedValue) }
    public init(initialValue: Value) { storage = StateStorage(initialValue) }
    public init() where Value: ExpressibleByNilLiteral { storage = StateStorage(nil) }

    public var wrappedValue: Value {
        get { storage.live.value }
        nonmutating set {
            let s = storage.live
            s.value = newValue
            MainActor.assumeIsolated { s.window?.invalidate() }
        }
    }
    public var projectedValue: Binding<Value> {
        let s = storage.live
        return Binding(get: { s.value }, set: { v in
            s.value = v
            MainActor.assumeIsolated { s.window?.invalidate() }
        })
    }
}

extension State: DynamicPropertyBox {
    package func link(_ ctx: BuildContext, _ index: Int) {
        let kept = ctx.window.keep("\(ctx.path)$\(index)") { storage }
        if kept !== storage { storage.target = kept }
        storage.live.window = ctx.window
    }
}

@propertyWrapper @dynamicMemberLookup public struct Binding<Value>: DynamicProperty {
    let get: () -> Value
    let set: (Value) -> Void
    public init(get: @escaping () -> Value, set: @escaping (Value) -> Void) { self.get = get; self.set = set }
    public init(projectedValue: Binding<Value>) { self = projectedValue }
    public static func constant(_ value: Value) -> Binding<Value> { Binding(get: { value }, set: { _ in }) }
    public var wrappedValue: Value {
        get { get() }
        nonmutating set { set(newValue) }
    }
    public var projectedValue: Binding<Value> { self }
    public subscript<T>(dynamicMember path: WritableKeyPath<Value, T>) -> Binding<T> {
        Binding<T>(get: { self.get()[keyPath: path] }, set: { v in
            var whole = self.get()
            whole[keyPath: path] = v
            self.set(whole)
        })
    }
}

/// Bindings to an @Observable object's properties: `$model.isOn`.
@propertyWrapper @dynamicMemberLookup public struct Bindable<Value: AnyObject>: DynamicProperty {
    public var wrappedValue: Value
    public init(wrappedValue: Value) { self.wrappedValue = wrappedValue }
    public init(_ value: Value) { wrappedValue = value }
    public var projectedValue: Bindable<Value> { self }
    public subscript<T>(dynamicMember path: ReferenceWritableKeyPath<Value, T>) -> Binding<T> {
        let object = wrappedValue
        return Binding(get: { object[keyPath: path] }, set: { object[keyPath: path] = $0 })
    }
}

// MARK: environment

public protocol EnvironmentKey {
    associatedtype Value
    static var defaultValue: Value { get }
}

public struct EnvironmentValues: CustomStringConvertible {
    var values: [ObjectIdentifier: Any] = [:]
    var objects: [ObjectIdentifier: AnyObject] = [:]
    public init() {}

    public subscript<K: EnvironmentKey>(key: K.Type) -> K.Value {
        get { values[ObjectIdentifier(key)] as? K.Value ?? K.defaultValue }
        set { values[ObjectIdentifier(key)] = newValue }
    }
    package mutating func setObject<T: AnyObject>(_ object: T?) { objects[ObjectIdentifier(T.self)] = object }
    package func object<T: AnyObject>(_ type: T.Type) -> T? { objects[ObjectIdentifier(type)] as? T }

    public var description: String { "EnvironmentValues(\(values.count) values)" }

    // what the SDK keeps here
    package var font: Font? = nil
    package var foreground: RGBA? = nil
    package var tint = Color.blue.rgba
    package var textAlignment: TextAlignment = .leading
    package var lineLimit: Int? = nil
    package var buttonStyle: ButtonStyleKind = .automatic
    package var toggleStyle: ToggleStyleKind = .automatic
    package var enabled = true
    package var window: WindowHost? = nil
    /// The NavigationStack a view is in.
    package var navigation: Navigator? = nil
    /// Whether a ForEach's views take its ids as their tags (they're a Picker's choices).
    package var tagging = false
    package var labelParts: LabelParts = .both

    public var isEnabled: Bool {
        get { enabled }
        set { enabled = newValue }
    }
    public var colorScheme: ColorScheme {
        get { .dark }
        set {}
    }
    public var scenePhase: ScenePhase {
        get { .active }
        set {}
    }
    public var multilineTextAlignment: TextAlignment {
        get { textAlignment }
        set { textAlignment = newValue }
    }
    public var openWindow: OpenWindowAction { OpenWindowAction() }
    public var dismissWindow: DismissWindowAction { DismissWindowAction(window: window) }
    public var dismiss: DismissAction { DismissAction(window: window) }
    public var openImmersiveSpace: OpenImmersiveSpaceAction { OpenImmersiveSpaceAction() }
    public var dismissImmersiveSpace: DismissImmersiveSpaceAction { DismissImmersiveSpaceAction() }
    public var openURL: OpenURLAction { OpenURLAction() }
}

public enum ColorScheme: Hashable, Sendable { case light, dark }
public enum ScenePhase: Hashable, Sendable { case background, inactive, active }
public enum TextAlignment: Hashable, Sendable { case leading, center, trailing }

@propertyWrapper public struct Environment<Value>: DynamicProperty {
    final class Box { var values = EnvironmentValues() }
    let box = Box()
    let read: (EnvironmentValues) -> Value
    public init(_ keyPath: KeyPath<EnvironmentValues, Value>) { read = { $0[keyPath: keyPath] } }
    public init(_ type: Value.Type) where Value: AnyObject & Observable {
        read = { env in
            guard let object = env.object(type) else {
                fatalError("No \(type) in the environment: give it with .environment(_:) on a view above this one")
            }
            return object
        }
    }
    public init<T: AnyObject & Observable>(_ type: T.Type) where Value == T? { read = { $0.object(type) } }
    public var wrappedValue: Value { read(box.values) }
}

extension Environment: DynamicPropertyBox {
    package func link(_ ctx: BuildContext, _ index: Int) { box.values = ctx.env }
}

extension View {
    /// Puts an @Observable object in the environment, for @Environment(Type.self) below.
    public func environment<T: AnyObject & Observable>(_ object: T?) -> some View {
        node(env: { $0.setObject(object) })
    }
    public func environment<V>(_ keyPath: WritableKeyPath<EnvironmentValues, V>, _ value: V) -> some View {
        node(env: { $0[keyPath: keyPath] = value })
    }
}

// MARK: actions

public struct OpenWindowAction {
    @MainActor public func callAsFunction(id: String) { AppRuntime.shared?.open(id: id) }
    @MainActor public func callAsFunction<D: Codable & Hashable>(id: String, value: D) { AppRuntime.shared?.open(id: id) }
    @MainActor public func callAsFunction<D: Codable & Hashable>(value: D) {}
}

public struct DismissWindowAction {
    weak var window: WindowHost?
    @MainActor public func callAsFunction() { window?.dismiss() }
    @MainActor public func callAsFunction(id: String) { AppRuntime.shared?.dismiss(id: id) }
}

public struct DismissAction {
    weak var window: WindowHost?
    @MainActor public func callAsFunction() { window?.dismiss() }
}

public struct OpenImmersiveSpaceAction {
    public enum Result: Sendable { case opened, userCancelled, error }
    @MainActor @discardableResult public func callAsFunction(id: String) async -> Result {
        AppRuntime.shared?.openImmersive(id: id) ?? .error
    }
    @MainActor @discardableResult public func callAsFunction<D: Codable & Hashable>(id: String, value: D) async -> Result {
        AppRuntime.shared?.openImmersive(id: id) ?? .error
    }
}

public struct DismissImmersiveSpaceAction {
    @MainActor public func callAsFunction() async { AppRuntime.shared?.dismissImmersive() }
}

public struct OpenURLAction {
    @MainActor public func callAsFunction(_ url: URL) {}
}
