// RealityView: 3D content in a SwiftUI window or volume (Model3D.swift and Attachments.swift
// have the rest). Each keeps a content root, an entity the window places at its frame's middle
// (on the glass, or a volume's middle), and the app's entities go under it. Taps and drags on
// them come back through the window to the view's gestures (Gestures.swift).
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
        let t = Transform(scale: SIMD3(repeating: p.pose.scale), rotation: p.pose.rotation, translation: p.origin)
        if root.transform != t { root.transform = t }
        let seen = p.pose.opacity > 0.001
        if root.isEnabled != seen { root.isEnabled = seen }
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
    /// As the input target it is, or is under, says.
    package func takes(_ entity: AnyObject, direct: Bool) -> Bool {
        var e = entity as? Entity
        while let c = e {
            if let t = c.components[InputTargetComponent.self] { return t.allowedInputTypes.contains(direct ? .direct : .indirect) }
            e = c.parent
        }
        return true
    }

    /// A point in the view's local space (points) in `entity`'s space (metres), and back.
    func toEntity(_ p: Point3D, _ entity: Entity?) -> SIMD3<Float> {
        let c = placement?.content(p) ?? SIMD3(Float(p.x / 1000), Float(-p.y / 1000), Float(p.z / 1000))
        // through the scene, where the view's local space doesn't turn or scale with its content
        guard let entity else { return root.convert(position: c + (placement?.origin ?? .zero), from: nil) }
        return entity.convert(position: c + (placement?.origin ?? .zero), from: nil)
    }
    func fromEntity(_ v: SIMD3<Float>, _ entity: Entity?) -> Point3D {
        let at = (entity ?? root).convert(position: v, to: nil)
        let c = at - (placement?.origin ?? .zero)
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
