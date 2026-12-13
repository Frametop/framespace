// Scenes, events and systems. Each window or volume with RealityKit content is a Scene. A
// ticker runs at the Frame's 90 Hz while something wants frames (an Update subscriber, a
// registered System, or an animation), and each tick runs the systems and the Update handlers
// of every scene that shows; what they change goes out in that turn's commit. Physics runs first
// (Physics.swift), and tells of what collided.
import Dispatch
import Foundation
import FTSpaceRuntime

public protocol Event {}
public protocol EventSource {}
extension Entity: EventSource {}

/// A handler's registration: it stops when cancelled, or when its RealityView goes.
public final class EventSubscription: @unchecked Sendable {
    private var stop: (@MainActor () -> Void)?
    init(_ stop: @escaping @MainActor () -> Void) { self.stop = stop }
    @MainActor public func cancel() {
        stop?()
        stop = nil
    }
}

public enum SceneEvents {
    public struct Update: Event {
        public let scene: Scene
        public let deltaTime: TimeInterval
    }
    public struct DidAddEntity: Event { public let entity: Entity }
    public struct WillRemoveEntity: Event { public let entity: Entity }
    public struct DidActivateEntity: Event { public let entity: Entity }
    public struct WillDeactivateEntity: Event { public let entity: Entity }
    public struct AnchoredStateChanged: Event { public let anchor: HasAnchoring; public let isAnchored: Bool }
}

public enum CollisionEvents {
    public struct Began: Event { public let entityA: Entity; public let entityB: Entity; public let position: SIMD3<Float>; public let impulse: Float }
    public struct Updated: Event { public let entityA: Entity; public let entityB: Entity; public let position: SIMD3<Float>; public let impulse: Float }
    public struct Ended: Event { public let entityA: Entity; public let entityB: Entity }
}

public enum AnimationEvents {
    public struct PlaybackCompleted: Event { public let playbackController: AnimationPlaybackController }
    public struct PlaybackTerminated: Event { public let playbackController: AnimationPlaybackController }
}

/// The event handlers: SceneEvents.Update each tick, AnimationEvents when an animation ends.
@MainActor final class Events {
    static let shared = Events()
    private struct Handler {
        let token: Int
        weak var root: ContentRoot?
        let rooted: Bool
        let source: AnyObject?
        let run: (Any) -> Void
        let type: Any.Type
    }
    private var handlers: [Handler] = []
    private var next = 0

    var wantsFrames: Bool { handlers.contains { $0.type == SceneEvents.Update.self } }
    var wantsCollisions: Bool {
        handlers.contains { $0.type == CollisionEvents.Began.self || $0.type == CollisionEvents.Updated.self || $0.type == CollisionEvents.Ended.self }
    }

    func subscribe<E: Event>(_ type: E.Type, root: ContentRoot?, source: EventSource?, _ f: @escaping (E) -> Void) -> EventSubscription {
        next += 1
        let token = next
        handlers.append(Handler(token: token, root: root, rooted: root != nil, source: source as AnyObject?, run: { if let e = $0 as? E { f(e) } }, type: E.self))
        if E.self == SceneEvents.Update.self { Ticker.shared.wake() }
        if wantsCollisions { Physics.shared.use() }
        return EventSubscription { Events.shared.handlers.removeAll { $0.token == token } }
    }

    /// Runs the handlers for `e` in `scene` (nil: any), from `source` (nil: any).
    func send<E: Event>(_ e: E, scene: UInt32?, source: AnyObject? = nil) {
        for h in handlers(of: E.self, in: scene) {
            if let s = h.source, let source, s !== source { continue }
            h.run(e)
        }
    }

    private func handlers(of type: Any.Type, in scene: UInt32?) -> [Handler] {
        handlers.removeAll { $0.rooted && $0.root == nil }   // (its RealityView has gone)
        return handlers.filter { h in
            guard h.type == type else { return false }
            guard let scene, let r = h.root else { return true }
            return r.sceneId == scene
        }
    }
}

extension Events {
    /// Two entities' event, once to each handler: one on an entity has that entity first.
    func send<E: Event>(pair a: Entity, _ b: Entity, scene: UInt32, _ make: (Entity, Entity) -> E) {
        for h in handlers(of: E.self, in: scene) {
            if h.source === b { h.run(make(b, a)) } else if h.source == nil || h.source === a { h.run(make(a, b)) }
        }
    }
}

// MARK: scenes

@MainActor public final class Scene {
    package let id: UInt32
    public var name: String { "Scene \(id)" }
    private static var all: [UInt32: Scene] = [:]
    var systems: [any System] = []
    var systemTypes: Int = 0

    private init(_ id: UInt32) { self.id = id }
    package static func of(_ id: UInt32) -> Scene {
        if let s = all[id] { return s }
        let s = Scene(id)
        all[id] = s
        return s
    }

    /// The content roots showing in it.
    var roots: [ContentRoot] { RealitySync.shared.attached.filter { $0.sceneId == id } }

    public func findEntity(named name: String) -> Entity? {
        for r in roots { if let e = r.findEntity(named: name) { return e } }
        return nil
    }

    public func performQuery(_ query: EntityQuery) -> QueryResult<Entity> {
        var out: [Entity] = []
        func walk(_ e: Entity) {
            if !(e is ContentRoot), query.predicate.test(e) { out.append(e) }
            for k in e.kids { walk(k) }
        }
        for r in roots { walk(r) }
        return QueryResult(items: out)
    }

    @discardableResult
    public func subscribe<E: Event>(to event: E.Type, on source: EventSource? = nil, _ handler: @escaping (E) -> Void) -> EventSubscription {
        Events.shared.subscribe(event, root: roots.first, source: source, handler)
    }
}

// MARK: queries

public struct QueryPredicate<Value> {
    let test: (Value) -> Bool
    public static func && (a: QueryPredicate, b: QueryPredicate) -> QueryPredicate { QueryPredicate { a.test($0) && b.test($0) } }
    public static func || (a: QueryPredicate, b: QueryPredicate) -> QueryPredicate { QueryPredicate { a.test($0) || b.test($0) } }
    public static prefix func ! (a: QueryPredicate) -> QueryPredicate { QueryPredicate { !a.test($0) } }
}

extension QueryPredicate where Value == Entity {
    public static func has<T: Component>(_ type: T.Type) -> QueryPredicate<Entity> {
        QueryPredicate { e in MainActor.assumeIsolated { e.components.has(type) } }
    }
}

public struct EntityQuery {
    let predicate: QueryPredicate<Entity>
    public init(where predicate: QueryPredicate<Entity>) { self.predicate = predicate }
    public init() { predicate = QueryPredicate { _ in true } }
}

public struct QueryResult<Element>: Sequence {
    let items: [Element]
    public func makeIterator() -> IndexingIterator<[Element]> { items.makeIterator() }
}

// MARK: systems

public enum SystemDependency {
    case before(any System.Type)
    case after(any System.Type)
}

public struct SystemUpdateCondition: OptionSet, Sendable {
    public let rawValue: Int
    public init(rawValue: Int) { self.rawValue = rawValue }
    public static let rendering = SystemUpdateCondition(rawValue: 1)
    public static let simulating = SystemUpdateCondition(rawValue: 2)
}

@MainActor @preconcurrency public protocol System {
    init(scene: Scene)
    func update(context: SceneUpdateContext)
    static var dependencies: [SystemDependency] { get }
}

extension System {
    public static var dependencies: [SystemDependency] { [] }
    public func update(context: SceneUpdateContext) {}
    /// Makes one of it for every scene, run each frame.
    public static func registerSystem() {
        guard !Systems.types.contains(where: { $0 == Self.self }) else { return }
        Systems.types.append(Self.self)
        Ticker.shared.wake()
    }
}

@MainActor enum Systems {
    static var types: [any System.Type] = []
}

public struct SceneUpdateContext {
    public let scene: Scene
    public let deltaTime: TimeInterval
    @MainActor public func entities(matching query: EntityQuery, updatingSystemWhen condition: SystemUpdateCondition) -> QueryResult<Entity> {
        scene.performQuery(query)
    }
    @MainActor public func entities(matching query: EntityQuery, when condition: SystemUpdateCondition) -> QueryResult<Entity> {
        scene.performQuery(query)
    }
}

// MARK: the ticker

@MainActor final class Ticker {
    static let shared = Ticker()
    private var timer: DispatchSourceTimer?
    private var last: DispatchTime?

    private init() {
        Space.shared.activityChanged = { [weak self] in
            guard let self else { return }
            timer?.cancel()
            timer = nil
            last = nil
            wake()
        }
    }

    private var wanted: Bool {
        Space.shared.active && !RealitySync.shared.attached.isEmpty && (Events.shared.wantsFrames || !Systems.types.isEmpty || Animator.shared.running || Physics.shared.wanted)
    }

    /// Starts ticking if anything wants frames.
    func wake() {
        guard timer == nil, wanted else { return }
        let t = DispatchSource.makeTimerSource(queue: .main)
        t.schedule(deadline: .now(), repeating: .nanoseconds(1_000_000_000 / 90), leeway: .milliseconds(1))
        t.setEventHandler { MainActor.assumeIsolated { Ticker.shared.tick() } }
        t.resume()
        timer = t
        last = nil
    }

    func tick() {
        let now = DispatchTime.now()
        let dt = last.map { Double(now.uptimeNanoseconds - $0.uptimeNanoseconds) / 1e9 } ?? 1.0 / 90
        last = now
        guard wanted else {
            timer?.cancel()
            timer = nil
            return
        }
        Animator.shared.step(dt)
        Physics.shared.tick(dt)
        var scenes: [UInt32] = []
        for r in RealitySync.shared.attached where r.sceneId != 0 && !scenes.contains(r.sceneId) { scenes.append(r.sceneId) }
        for id in scenes {
            let scene = Scene.of(id)
            if scene.systemTypes != Systems.types.count {
                for t in Systems.types.dropFirst(scene.systemTypes) { scene.systems.append(t.init(scene: scene)) }
                scene.systemTypes = Systems.types.count
            }
            let context = SceneUpdateContext(scene: scene, deltaTime: dt)
            for i in scene.systems.indices { scene.systems[i].update(context: context) }
            Events.shared.send(SceneEvents.Update(scene: scene, deltaTime: dt), scene: id)
        }
    }
}
