// The app and its scenes: `@main struct MyApp: App` with WindowGroups and Windows, some of them
// volumes (.windowStyle(.volumetric)). The first opens at launch; the rest open with
// openWindow(id:), or openImmersiveSpace(id:) for an ImmersiveSpace.
import Observation

@MainActor @preconcurrency public protocol App {
    associatedtype Body: Scene
    @SceneBuilder @MainActor @preconcurrency var body: Body { get }
    init()
}

extension App {
    @MainActor public static func main() { AppRuntime.run(Self.self) }
}

@MainActor @preconcurrency public protocol Scene {
    associatedtype Body: Scene
    @SceneBuilder @MainActor @preconcurrency var body: Body { get }
}

extension Never: Scene {}

extension Scene where Body == Never {
    public var body: Never { fatalError("\(Self.self) is a built-in scene, with no body") }
}

/// What a WindowGroup or a Window comes to, with its modifiers applied.
@MainActor package final class SceneSpec {
    package let id: String?
    package let title: String?
    package var volumetric = false
    package var immersive = false
    /// Its size as asked for, points.
    package var defaultSize: Size3D?
    package var contentSize = false
    package var env: [(inout EnvironmentValues) -> Void] = []
    package let make: @MainActor (BuildContext) -> Node

    init(id: String?, title: String?, make: @escaping @MainActor (BuildContext) -> Node) {
        self.id = id
        self.title = title
        self.make = make
    }

    /// Width, height and depth, metres: visionOS's defaults are a 1280 x 720 point window, and
    /// a volume a metre on each side.
    package var size: Size3D {
        let m = 1 / pointsPerMeter
        if immersive { return Size3D(width: 20, height: 20, depth: 20) }   // as far as framespace goes
        if volumetric {
            let s = defaultSize.map { Size3D(width: $0.width * m, height: $0.height * m, depth: ($0.depth > 0 ? $0.depth : $0.width) * m) }
            return s ?? Size3D(width: 1, height: 1, depth: 1)
        }
        let s = defaultSize ?? Size3D(width: 1280, height: 720, depth: 0)
        return Size3D(width: s.width * m, height: s.height * m, depth: windowDepth)
    }
}

/// A built-in scene: it says what it opens.
@MainActor package protocol PrimitiveScene {
    func specs() -> [SceneSpec]
}

@MainActor package func sceneSpecs<S: Scene>(_ s: S) -> [SceneSpec] {
    if let p = s as? PrimitiveScene { return p.specs() }
    return sceneSpecs(s.body)
}

@resultBuilder public enum SceneBuilder {
    public static func buildBlock<Content: Scene>(_ content: Content) -> Content { content }
    public static func buildBlock<each Content: Scene>(_ content: repeat each Content) -> _TupleScene<repeat each Content> {
        _TupleScene(repeat each content)
    }
    public static func buildExpression<Content: Scene>(_ content: Content) -> Content { content }
    public static func buildOptional<Content: Scene>(_ content: Content?) -> _OptionalScene<Content> { _OptionalScene(content: content) }
    public static func buildLimitedAvailability<Content: Scene>(_ content: Content) -> Content { content }
}

public struct _TupleScene<each Content: Scene>: Scene, PrimitiveScene {
    public typealias Body = Never
    let value: (repeat each Content)
    init(_ value: repeat each Content) { self.value = (repeat each value) }
    package func specs() -> [SceneSpec] {
        var out: [SceneSpec] = []
        for s in repeat each value { out += sceneSpecs(s) }
        return out
    }
}

public struct _OptionalScene<Content: Scene>: Scene, PrimitiveScene {
    public typealias Body = Never
    let content: Content?
    package func specs() -> [SceneSpec] { content.map { sceneSpecs($0) } ?? [] }
}

public struct WindowGroup<Content: View>: Scene, PrimitiveScene {
    public typealias Body = Never
    let id: String?
    let title: String?
    let content: Content

    public init(id: String, @ViewBuilder content: () -> Content) { self.init(nil, id, content()) }
    public init(@ViewBuilder content: () -> Content) { self.init(nil, nil, content()) }
    public init(_ title: Text, id: String, @ViewBuilder content: () -> Content) { self.init(title.string, id, content()) }
    public init(_ title: Text, @ViewBuilder content: () -> Content) { self.init(title.string, nil, content()) }
    public init(_ titleKey: LocalizedStringKey, id: String, @ViewBuilder content: () -> Content) { self.init(titleKey.string, id, content()) }
    public init(_ titleKey: LocalizedStringKey, @ViewBuilder content: () -> Content) { self.init(titleKey.string, nil, content()) }
    public init<S: StringProtocol>(_ title: S, id: String, @ViewBuilder content: () -> Content) { self.init(String(title), id, content()) }
    public init<S: StringProtocol>(_ title: S, @ViewBuilder content: () -> Content) { self.init(String(title), nil, content()) }

    init(_ title: String?, _ id: String?, _ content: Content) {
        self.title = title
        self.id = id
        self.content = content
    }

    package func specs() -> [SceneSpec] {
        let content = self.content
        return [SceneSpec(id: id, title: title) { $0.build(content) }]
    }
}

/// A window group for values (`WindowGroup(for: Item.ID.self) { $id in ... }`): opened without a
/// value here, so the binding starts nil.
public struct PresentedWindowContent<Data: Codable & Hashable, Content: View>: View, PrimitiveView {
    public typealias Body = Never
    let content: (Binding<Data?>) -> Content
    package func makeNode(_ ctx: BuildContext) -> Node {
        let box = ctx.window.keep(ctx.path + "$value") { StateStorage<Data?>(nil) }
        box.window = ctx.window
        let binding = Binding<Data?>(get: { box.value }, set: { v in
            box.value = v
            MainActor.assumeIsolated { box.window?.invalidate() }
        })
        return ctx.build(content(binding), "v")
    }
}

extension WindowGroup {
    public init<D: Codable & Hashable, C: View>(for type: D.Type, @ViewBuilder content: @escaping (Binding<D?>) -> C)
    where Content == PresentedWindowContent<D, C> {
        self.init(nil, nil, PresentedWindowContent(content: content))
    }
    public init<D: Codable & Hashable, C: View>(id: String, for type: D.Type, @ViewBuilder content: @escaping (Binding<D?>) -> C)
    where Content == PresentedWindowContent<D, C> {
        self.init(nil, id, PresentedWindowContent(content: content))
    }
}

/// One window of its kind.
public struct Window<Content: View>: Scene, PrimitiveScene {
    public typealias Body = Never
    let group: WindowGroup<Content>
    public init(_ title: Text, id: String, @ViewBuilder content: () -> Content) { group = WindowGroup(title.string, id, content()) }
    public init(_ titleKey: LocalizedStringKey, id: String, @ViewBuilder content: () -> Content) { group = WindowGroup(titleKey.string, id, content()) }
    public init<S: StringProtocol>(_ title: S, id: String, @ViewBuilder content: () -> Content) { group = WindowGroup(String(title), id, content()) }
    package func specs() -> [SceneSpec] { group.specs() }
}

/// Content in the room round the viewer, its origin on the floor beneath them as it opens. Every
/// style opens as .mixed here, with the room and the other apps still there: hiding those is a
/// Full Space's, which on the Frame is a SteamVR game's job.
public struct ImmersiveSpace<Content: View>: Scene, PrimitiveScene {
    public typealias Body = Never
    let id: String?
    let make: @MainActor (BuildContext) -> Node
    public init(id: String, @ViewBuilder content: @escaping @MainActor () -> Content) { self.init(id, content) }
    public init(@ViewBuilder content: @escaping @MainActor () -> Content) { self.init(nil, content) }
    public init<D: Codable & Hashable, C: View>(id: String, for type: D.Type, @ViewBuilder content: @escaping (Binding<D?>) -> C)
    where Content == PresentedWindowContent<D, C> {
        self.init(id) { PresentedWindowContent(content: content) }
    }
    init(_ id: String?, _ content: @escaping @MainActor () -> Content) {
        self.id = id
        // The scene spec lives for the whole app. Its root view (including
        // reference-valued @State) belongs to just one presentation.
        make = { ctx in
            let root = ctx.window.keep(ctx.path + "#immersive", content)
            return ctx.build(root)
        }
    }
    package func specs() -> [SceneSpec] {
        let s = SceneSpec(id: id, title: nil, make: make)
        s.immersive = true
        return [s]
    }
}

public protocol ImmersionStyle {}
public struct MixedImmersionStyle: ImmersionStyle { public init() {} }
public struct FullImmersionStyle: ImmersionStyle { public init() {} }
public struct ProgressiveImmersionStyle: ImmersionStyle { public init() {} }
public struct AutomaticImmersionStyle: ImmersionStyle { public init() {} }
extension ImmersionStyle where Self == MixedImmersionStyle { public static var mixed: MixedImmersionStyle { .init() } }
extension ImmersionStyle where Self == FullImmersionStyle { public static var full: FullImmersionStyle { .init() } }
extension ImmersionStyle where Self == ProgressiveImmersionStyle { public static var progressive: ProgressiveImmersionStyle { .init() } }
extension ImmersionStyle where Self == AutomaticImmersionStyle { public static var automatic: AutomaticImmersionStyle { .init() } }

// MARK: scene modifiers

public protocol WindowStyle {}
public struct DefaultWindowStyle: WindowStyle { public init() {} }
public struct PlainWindowStyle: WindowStyle { public init() {} }
public struct VolumetricWindowStyle: WindowStyle { public init() {} }
extension WindowStyle where Self == DefaultWindowStyle { public static var automatic: DefaultWindowStyle { .init() } }
extension WindowStyle where Self == PlainWindowStyle { public static var plain: PlainWindowStyle { .init() } }
extension WindowStyle where Self == VolumetricWindowStyle { public static var volumetric: VolumetricWindowStyle { .init() } }

public struct WindowResizability: Sendable {
    let content: Bool
    public static let automatic = WindowResizability(content: false)
    public static let contentSize = WindowResizability(content: true)
    public static let contentMinSize = WindowResizability(content: false)
}

/// A scene with its specs changed.
public struct _ModifiedScene<Content: Scene>: Scene, PrimitiveScene {
    public typealias Body = Never
    let content: Content
    let change: @MainActor (SceneSpec) -> Void
    package func specs() -> [SceneSpec] {
        let s = sceneSpecs(content)
        for spec in s { change(spec) }
        return s
    }
}

extension Scene {
    func changed(_ f: @escaping @MainActor (SceneSpec) -> Void) -> _ModifiedScene<Self> { _ModifiedScene(content: self, change: f) }

    public func windowStyle<S: WindowStyle>(_ style: S) -> some Scene { changed { $0.volumetric = style is VolumetricWindowStyle } }

    public func defaultSize(width: CGFloat, height: CGFloat) -> some Scene {
        changed { $0.defaultSize = Size3D(width: Double(width), height: Double(height), depth: 0) }
    }
    public func defaultSize(_ size: CGSize) -> some Scene { defaultSize(width: size.width, height: size.height) }
    public func defaultSize(width: CGFloat, height: CGFloat, depth: CGFloat) -> some Scene {
        changed { $0.defaultSize = Size3D(width: Double(width), height: Double(height), depth: Double(depth)) }
    }
    public func defaultSize(_ size: Size3D) -> some Scene { defaultSize(width: size.width, height: size.height, depth: size.depth) }
    public func defaultSize(width: CGFloat, height: CGFloat, depth: CGFloat, in unit: UnitLength) -> some Scene {
        changed {
            $0.defaultSize = Size3D(width: unit.points(Double(width)), height: unit.points(Double(height)), depth: unit.points(Double(depth)))
        }
    }
    public func defaultSize(_ size: Size3D, in unit: UnitLength) -> some Scene {
        defaultSize(width: size.width, height: size.height, depth: size.depth, in: unit)
    }

    public func windowResizability(_ r: WindowResizability) -> some Scene { changed { $0.contentSize = r.content } }

    public func environment<T: AnyObject & Observable>(_ object: T?) -> some Scene {
        changed { $0.env.insert({ $0.setObject(object) }, at: 0) }
    }
    public func environment<V>(_ keyPath: WritableKeyPath<EnvironmentValues, V>, _ value: V) -> some Scene {
        changed { $0.env.insert({ $0[keyPath: keyPath] = value }, at: 0) }
    }

    public func immersionStyle<S: ImmersionStyle>(selection: Binding<any ImmersionStyle>, in styles: S...) -> some Scene { self }
    public func upperLimbVisibility(_ v: Visibility) -> some Scene { self }
    public func persistentSystemOverlays(_ v: Visibility) -> some Scene { self }
    public func commands<C>(@CommandsBuilder content: () -> C) -> some Scene { self }
}

public enum Visibility: Hashable, Sendable { case automatic, visible, hidden }

@resultBuilder public enum CommandsBuilder {
    public static func buildBlock<each C>(_ c: repeat each C) -> Void {}
}
