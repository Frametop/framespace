// RealityView and Model3D: 3D content in a SwiftUI window or volume. Each keeps a content root,
// an entity the window places at its frame's middle (on the glass, or a volume's middle), and
// the app's entities go under it. Taps and drags on them come back through the window to the
// view's gestures (Gestures.swift).
import Foundation
import SwiftUI
import simd

/// The entity a RealityView's content hangs from: at the view's place in its scene.
@MainActor package final class ContentRoot: Entity {
    package weak var host: RealityHost?
    /// The scene it shows in: 0 while its view isn't laid out.
    package var sceneId: UInt32 = 0
    package required init() { super.init() }
}

/// A RealityView's or Model3D's 3D content, kept by its window between builds.
@MainActor package final class RealityHost: SpatialHost {
    package let root = ContentRoot()
    package private(set) var placement: HostPlacement?
    package weak var window: WindowHost?
    var started = false
    var made = false
    var update: (@MainActor (inout RealityViewContent, RealityViewAttachments) -> Void)?
    var attachments = RealityViewAttachments()
    var subscriptions: [EventSubscription] = []
    /// Runs after each placing (Model3D fits its model here).
    var onPlace: ((HostPlacement) -> Void)?
    private var shown = false

    init(window: WindowHost?) {
        self.window = window
        root.host = self
        root.name = "RealityView content"
    }

    package var scene: Scene? { placement.map { Scene.of($0.scene) } }

    package func place(_ p: HostPlacement) {
        placement = p
        if root.sceneId != p.scene {
            root.sceneId = p.scene
            RealitySync.touch()
        }
        if root.position != p.origin { root.position = p.origin }
        onPlace?(p)
        if !shown {
            shown = true
            RealitySync.shared.attach(root)
            Ticker.shared.wake()
        }
    }

    package func remove() {
        shown = false
        for s in subscriptions { s.cancel() }
        subscriptions = []
        RealitySync.shared.detach(root)
        root.sceneId = 0
    }

    package func owns(_ entity: AnyObject) -> Bool { (entity as? Entity)?.contentRoot === root }

    /// A point in the view's local space (points) in `entity`'s space (metres), and back.
    func toEntity(_ p: Point3D, _ entity: Entity?) -> SIMD3<Float> {
        let c = placement?.content(p) ?? SIMD3(Float(p.x / 1000), Float(-p.y / 1000), Float(p.z / 1000))
        guard let entity else { return c }
        return entity.convert(position: c, from: root)
    }
    func fromEntity(_ v: SIMD3<Float>, _ entity: Entity?) -> Point3D {
        let c = entity.map { root.convert(position: v, from: $0) } ?? v
        return placement?.local(c) ?? Point3D(x: Double(c.x) * 1000, y: -Double(c.y) * 1000, z: Double(c.z) * 1000)
    }
}

// MARK: RealityView

/// What a RealityView shows before its make closure has finished: nothing.
public struct RealityViewDefaultPlaceholder: View, PrimitiveView {
    public typealias Body = Never
    public init() {}
    package func makeNode(_ ctx: BuildContext) -> Node { Node() }
}

public struct RealityView<Placeholder: View>: View, PrimitiveView {
    public typealias Body = Never
    typealias Make = @MainActor @Sendable (inout RealityViewContent, RealityViewAttachments) async -> Void
    typealias Update = @MainActor (inout RealityViewContent, RealityViewAttachments) -> Void
    let make: Make
    let update: Update?
    let placeholder: Placeholder?
    let attachments: [AnyAttachment]

    public init(make: @escaping @MainActor @Sendable (inout RealityViewContent) async -> Void,
                update: (@MainActor (inout RealityViewContent) -> Void)? = nil) where Placeholder == RealityViewDefaultPlaceholder {
        self.make = { c, _ in await make(&c) }
        self.update = update.map { u in { c, _ in u(&c) } }
        placeholder = nil
        attachments = []
    }
    public init(make: @escaping @MainActor @Sendable (inout RealityViewContent) async -> Void,
                update: (@MainActor (inout RealityViewContent) -> Void)? = nil, @ViewBuilder placeholder: () -> Placeholder) {
        self.make = { c, _ in await make(&c) }
        self.update = update.map { u in { c, _ in u(&c) } }
        self.placeholder = placeholder()
        attachments = []
    }
    public init<A: AttachmentContent>(make: @escaping @MainActor @Sendable (inout RealityViewContent, RealityViewAttachments) async -> Void,
                                      update: (@MainActor (inout RealityViewContent, RealityViewAttachments) -> Void)? = nil,
                                      @AttachmentContentBuilder attachments: @escaping @MainActor () -> A) where Placeholder == RealityViewDefaultPlaceholder {
        self.make = make
        self.update = update
        placeholder = nil
        self.attachments = attachments()._attachments
    }
    public init<A: AttachmentContent>(make: @escaping @MainActor @Sendable (inout RealityViewContent, RealityViewAttachments) async -> Void,
                                      update: (@MainActor (inout RealityViewContent, RealityViewAttachments) -> Void)? = nil,
                                      @ViewBuilder placeholder: () -> Placeholder,
                                      @AttachmentContentBuilder attachments: @escaping @MainActor () -> A) {
        self.make = make
        self.update = update
        self.placeholder = placeholder()
        self.attachments = attachments()._attachments
    }

    package func makeNode(_ ctx: BuildContext) -> Node {
        let host = ctx.window.keep(ctx.path + "#reality") { RealityHost(window: ctx.window) }
        host.update = update
        host.attachments.update(attachments, ctx)
        if !host.started {
            host.started = true
            let make = self.make, atts = host.attachments
            Task { @MainActor in
                var content = RealityViewContent(host: host)
                await make(&content, atts)
                host.made = true
                host.window?.invalidate()
            }
        } else if host.made, let update {
            var content = RealityViewContent(host: host)
            update(&content, host.attachments)
        }
        if !host.made, let placeholder { return ctx.build(placeholder, "placeholder") }
        return HostNode(host)
    }
}

/// What a RealityView's make and update closures add their entities to.
public struct RealityViewContent {
    package let host: RealityHost

    public struct Entities: RandomAccessCollection {
        let root: Entity
        public var startIndex: Int { 0 }
        public var endIndex: Int { MainActor.assumeIsolated { root.kids.count } }
        public subscript(i: Int) -> Entity { MainActor.assumeIsolated { root.kids[i] } }
        @MainActor public func append(_ e: Entity) { root.addChild(e) }
        @MainActor public func append<S: Sequence>(contentsOf s: S) where S.Element: Entity { for e in s { root.addChild(e) } }
        @MainActor public func remove(_ e: Entity) { root.removeChild(e) }
        @MainActor public func removeAll() { for e in root.kids { root.removeChild(e) } }
        @MainActor public func removeAll(where p: (Entity) -> Bool) { for e in root.kids where p(e) { root.removeChild(e) } }
        @MainActor public func contains(_ e: Entity) -> Bool { e.parent === root }
    }

    @MainActor public var entities: Entities {
        get { Entities(root: host.root) }
        nonmutating set {}
    }
    @MainActor public func add(_ entity: Entity) { host.root.addChild(entity) }
    @MainActor public func remove(_ entity: Entity) { host.root.removeChild(entity) }

    /// Runs `handler` for each `E` that happens in this content's scene.
    @MainActor @discardableResult
    public func subscribe<E: Event>(to event: E.Type, on source: EventSource? = nil, componentType: Component.Type? = nil,
                                    _ handler: @escaping (E) -> Void) -> EventSubscription {
        let s = Events.shared.subscribe(event, root: host.root, source: source, handler)
        host.subscriptions.append(s)
        return s
    }

    @MainActor public func convert<S: CoordinateSpace3D>(_ point: Point3D, from space: S, to entity: Entity?) -> SIMD3<Float> {
        host.toEntity(point, entity)
    }
    @MainActor public func convert<S: CoordinateSpace3D>(_ point: SIMD3<Float>, from entity: Entity?, to space: S) -> Point3D {
        host.fromEntity(point, entity)
    }
    @MainActor public func convert<S: CoordinateSpace3D>(_ rect: Rect3D, from space: S, to entity: Entity?) -> BoundingBox {
        BoundingBox().union(host.toEntity(rect.min, entity)).union(host.toEntity(rect.max, entity))
    }
    @MainActor public func convert<S: CoordinateSpace3D>(_ box: BoundingBox, from entity: Entity?, to space: S) -> Rect3D {
        let a = host.fromEntity(box.min, entity), b = host.fromEntity(box.max, entity)
        let lo = Point3D(x: Swift.min(a.x, b.x), y: Swift.min(a.y, b.y), z: Swift.min(a.z, b.z))
        let hi = Point3D(x: Swift.max(a.x, b.x), y: Swift.max(a.y, b.y), z: Swift.max(a.z, b.z))
        return Rect3D(origin: lo, size: Size3D(width: hi.x - lo.x, height: hi.y - lo.y, depth: hi.z - lo.z))
    }
}

// MARK: Model3D

/// How far a Model3D's loading has got.
public enum Model3DPhase {
    case empty
    case success(ResolvedModel3D)
    case failure(Error)
    public var model: ResolvedModel3D? {
        if case .success(let m) = self { return m }
        return nil
    }
    public var error: Error? {
        if case .failure(let e) = self { return e }
        return nil
    }
}

/// Loads a Model3D's model once, kept by its window.
@MainActor final class ModelLoader {
    var phase: Model3DPhase = .empty
    init(_ load: @escaping @MainActor () async throws -> Entity, window: WindowHost) {
        Task { @MainActor [weak self, weak window] in
            do {
                let e = try await load()
                self?.phase = .success(ResolvedModel3D(entity: e))
            } catch {
                fputs("Model3D: \(error)\n", stderr)
                self?.phase = .failure(error)
            }
            window?.invalidate()
        }
    }
}

/// A loaded model, as a view: as big as the model (1 m is 1000 points), or fitted to the space
/// it's offered once resizable.
public struct ResolvedModel3D: View, PrimitiveView {
    public typealias Body = Never
    let entity: Entity
    var isResizable = false
    init(entity: Entity) { self.entity = entity }

    public func resizable(_ resizable: Bool = true) -> ResolvedModel3D {
        var r = self
        r.isResizable = resizable
        return r
    }

    package func makeNode(_ ctx: BuildContext) -> Node {
        let host = ctx.window.keep(ctx.path + "#model3d") { RealityHost(window: ctx.window) }
        // the model under an entity of its own that fits it to the frame
        if entity.parent?.parent !== host.root {
            host.root.children.removeAll()
            let fit = Entity()
            fit.name = "Model3D fit"
            fit.addChild(entity)
            host.root.addChild(fit)
        }
        guard let fit = entity.parent else { return Node() }
        let bounds = entity.visualBounds(relativeTo: fit)
        let resizable = isResizable
        host.onPlace = { p in
            guard !bounds.isEmpty else { return }
            let e = bounds.extents
            var s: Float = 1
            if resizable {
                // to the frame's width and height, as scaledToFit() has it: a deep model stands out of a window
                let w = Float(p.size.width / 1000), h = Float(p.size.height / 1000)
                s = min(e.x > 0 ? w / e.x : .infinity, e.y > 0 ? h / e.y : .infinity)
                if !s.isFinite { s = 1 }
            }
            let c = bounds.center
            // centred in the frame; in a window its back on the glass, in a volume its middle in the middle
            let z = p.zOrigin == 0 ? -bounds.min.z : -c.z
            let t = Transform(scale: SIMD3(repeating: s), translation: SIMD3(-c.x, -c.y, z) * s)
            if fit.transform != t { fit.transform = t }
        }
        let natural = CGSize(width: Double(bounds.extents.x) * 1000, height: Double(bounds.extents.y) * 1000)
        return HostNode(host, ideal: { bounds.isEmpty ? nil : natural })
    }
}

public struct Model3D<Content: View>: View, PrimitiveView {
    public typealias Body = Never
    let key: String
    let load: @MainActor () async throws -> Entity
    let content: (Model3DPhase) -> Content

    public init(named name: String, bundle: Bundle? = nil) where Content == _Model3DDefault {
        key = "named:\(name)"
        load = { try await Entity(named: name, in: bundle) }
        content = { _Model3DDefault(phase: $0) }
    }
    public init(url: URL) where Content == _Model3DDefault {
        key = "url:\(url.absoluteString)"
        load = { try await Entity(contentsOf: url) }
        content = { _Model3DDefault(phase: $0) }
    }
    public init<M: View, P: View>(named name: String, bundle: Bundle? = nil, @ViewBuilder content: @escaping (ResolvedModel3D) -> M,
                                  @ViewBuilder placeholder: @escaping () -> P) where Content == _ConditionalContent<M, P> {
        key = "named:\(name)"
        load = { try await Entity(named: name, in: bundle) }
        self.content = { phase in phase.model.map { ViewBuilder.buildEither(first: content($0)) } ?? ViewBuilder.buildEither(second: placeholder()) }
    }
    public init<M: View, P: View>(url: URL, @ViewBuilder content: @escaping (ResolvedModel3D) -> M,
                                  @ViewBuilder placeholder: @escaping () -> P) where Content == _ConditionalContent<M, P> {
        key = "url:\(url.absoluteString)"
        load = { try await Entity(contentsOf: url) }
        self.content = { phase in phase.model.map { ViewBuilder.buildEither(first: content($0)) } ?? ViewBuilder.buildEither(second: placeholder()) }
    }
    public init(named name: String, bundle: Bundle? = nil, transaction: Transaction = Transaction(),
                @ViewBuilder content: @escaping (Model3DPhase) -> Content) {
        key = "named:\(name)"
        load = { try await Entity(named: name, in: bundle) }
        self.content = content
    }
    public init(url: URL, transaction: Transaction = Transaction(), @ViewBuilder content: @escaping (Model3DPhase) -> Content) {
        key = "url:\(url.absoluteString)"
        load = { try await Entity(contentsOf: url) }
        self.content = content
    }

    package func makeNode(_ ctx: BuildContext) -> Node {
        let load = self.load
        let loader = ctx.window.keep(ctx.path + "#load:" + key) { ModelLoader(load, window: ctx.window) }
        return ctx.build(content(loader.phase), "content")
    }
}

/// A Model3D with no content closure: the model at its own size once loaded.
public struct _Model3DDefault: View, PrimitiveView {
    public typealias Body = Never
    let phase: Model3DPhase
    package func makeNode(_ ctx: BuildContext) -> Node {
        if let m = phase.model { return ctx.build(m, "model") }
        return Node()
    }
}

// MARK: attachments

/// SwiftUI views a RealityView shows as entities. Each is built and drawn by the window as a 2D
/// layer under its ViewAttachmentEntity, wherever the app puts that.
public protocol AttachmentContent {
    @MainActor var _attachments: [AnyAttachment] { get }
}

public struct AnyAttachment {
    let id: AnyHashable
    let view: AnyView
}

public struct Attachment<Content: View>: AttachmentContent {
    let id: AnyHashable
    let content: Content
    public init<ID: Hashable>(id: ID, @ViewBuilder content: () -> Content) {
        self.id = AnyHashable(id)
        self.content = content()
    }
    @MainActor public var _attachments: [AnyAttachment] { [AnyAttachment(id: id, view: AnyView(content))] }
}

public struct _AttachmentGroup: AttachmentContent {
    let items: [AnyAttachment]
    public var _attachments: [AnyAttachment] { items }
}

extension Optional: AttachmentContent where Wrapped: AttachmentContent {
    @MainActor public var _attachments: [AnyAttachment] { self?._attachments ?? [] }
}

extension ForEach: AttachmentContent where Content: AttachmentContent {
    @MainActor public var _attachments: [AnyAttachment] { data.flatMap { content($0)._attachments } }
}

@resultBuilder public enum AttachmentContentBuilder {
    @MainActor public static func buildBlock(_ parts: AttachmentContent...) -> _AttachmentGroup {
        _AttachmentGroup(items: parts.flatMap { $0._attachments })
    }
    @MainActor public static func buildOptional(_ c: _AttachmentGroup?) -> _AttachmentGroup { c ?? _AttachmentGroup(items: []) }
    public static func buildEither(first c: _AttachmentGroup) -> _AttachmentGroup { c }
    public static func buildEither(second c: _AttachmentGroup) -> _AttachmentGroup { c }
    @MainActor public static func buildArray(_ cs: [_AttachmentGroup]) -> _AttachmentGroup { _AttachmentGroup(items: cs.flatMap(\.items)) }
    @MainActor public static func buildExpression<C: AttachmentContent>(_ c: C) -> _AttachmentGroup { _AttachmentGroup(items: c._attachments) }
    public static func buildLimitedAvailability(_ c: _AttachmentGroup) -> _AttachmentGroup { c }
}

/// A RealityView's attachments, by id.
public struct RealityViewAttachments {
    final class Store {
        var entities: [AnyHashable: ViewAttachmentEntity] = [:]
    }
    let store = Store()

    @MainActor public func entity<ID: Hashable>(for id: ID) -> ViewAttachmentEntity? { store.entities[AnyHashable(id)] }

    /// Makes an entity for each attachment and draws its view into it.
    @MainActor func update(_ items: [AnyAttachment], _ ctx: BuildContext) {
        var now: [AnyHashable: ViewAttachmentEntity] = [:]
        for a in items {
            let e = store.entities[a.id] ?? ViewAttachmentEntity()
            now[a.id] = e
            let d = ctx.child("attachment/\(a.id.hashValue)").draw(a.view)
            if !d.looksLike(e.drawing) {
                let w = Float(d.size.width / 1000), h = Float(d.size.height / 1000)
                e.attachmentBounds = BoundingBox(min: SIMD3(-w / 2, -h / 2, -0.001), max: SIMD3(w / 2, h / 2, 0.001))
                RealitySync.touch()
            }
            e.drawing = d
        }
        for (id, e) in store.entities where now[id] == nil { e.removeFromParent() }
        store.entities = now
    }
}
