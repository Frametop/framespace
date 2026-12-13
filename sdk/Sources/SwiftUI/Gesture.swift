// Gestures. framespace recognises taps and drags itself (a press let go near where it was taps,
// past that it drags: input.cpp's kDragStart and kDragTurn) and sends the app only those; a gesture here turns them into its value.
// Two-handed gestures (magnify, rotate) and long presses don't come yet: their types are here so
// apps build, and they never fire.

/// A tap or a drag from framespace, in the local space of the view it landed on: points, x
/// right, y down, z towards the viewer from the view's back.
public struct _GestureEvent {
    package enum Kind { case tap, began, changed, ended }
    /// From afar (a laser), a fingertip on it, or a pinch at it.
    package enum Source { case ray, touch, pinch }
    package var kind: Kind
    /// The RealityKit entity it landed on, or nil on a 2D view.
    package var entity: AnyObject?
    package var location3D: Point3D
    package var startLocation3D: Point3D
    package var time = Date()
    package var source = Source.ray
    package var device: Pose3D?
    package var startDevice: Pose3D?
    /// How fast a drag is going: points a second.
    package var velocity3D = Vector3D.zero
    package init(kind: Kind, entity: AnyObject?, location3D: Point3D, startLocation3D: Point3D) {
        self.kind = kind
        self.entity = entity
        self.location3D = location3D
        self.startLocation3D = startLocation3D
    }
    package var translation3D: Vector3D { location3D - startLocation3D }
}

/// What a gesture does with framespace's events: which it takes, its value from one, and what to
/// run with that value.
public struct _Recognizer<Value> {
    package var taps: Bool
    package var drags: Bool
    /// Only on RealityKit entities (.targetedToAnyEntity and the like): a view it's on takes no
    /// taps for it, so a volume's RealityView leaves the content behind it to be hit.
    package var entityOnly = false
    package var value: (_GestureEvent) -> Value?
    package var changed: [(Value) -> Void] = []
    package var ended: [(Value) -> Void] = []
    package var inner: [(_GestureEvent) -> Void] = []

    package init(taps: Bool, drags: Bool, value: @escaping (_GestureEvent) -> Value?) {
        self.taps = taps
        self.drags = drags
        self.value = value
    }

    /// Runs what it has for `e`; false when `e` isn't for it.
    @discardableResult package func handle(_ e: _GestureEvent) -> Bool {
        let tap = e.kind == .tap
        guard tap ? taps : drags, let v = value(e) else { return false }
        for f in inner { f(e) }
        if tap && drags {
            // a drag that may start at no distance: a tap is its whole life
            for f in changed { f(v) }
            for f in ended { f(v) }
        } else if tap || e.kind == .ended {
            for f in ended { f(v) }
        } else {
            for f in changed { f(v) }
        }
        return true
    }

    /// A recognizer of another value that also runs this one's handlers.
    package func mapped<T>(_ f: @escaping (_GestureEvent, Value) -> T?) -> _Recognizer<T> {
        let me = self
        var r = _Recognizer<T>(taps: taps, drags: drags) { e in me.value(e).flatMap { f(e, $0) } }
        r.entityOnly = entityOnly
        r.inner = [{ e in
            guard let v = me.value(e) else { return }
            for g in me.inner { g(e) }
            let tap = e.kind == .tap
            if tap && me.drags { for h in me.changed { h(v) } }
            if tap || e.kind == .ended { for h in me.ended { h(v) } } else { for h in me.changed { h(v) } }
        }]
        return r
    }
}

@MainActor @preconcurrency public protocol Gesture<Value> {
    associatedtype Value
    func _recognizer() -> _Recognizer<Value>
}

/// A gesture with handlers added (.onEnded, .onChanged, .updating, .targetedToAnyEntity).
public struct _HandledGesture<Value>: Gesture {
    let r: _Recognizer<Value>
    package init(_ r: _Recognizer<Value>) { self.r = r }
    public func _recognizer() -> _Recognizer<Value> { r }
}

extension Gesture {
    public func onEnded(_ action: @escaping (Value) -> Void) -> _HandledGesture<Value> {
        var r = _recognizer()
        r.ended.append(action)
        return _HandledGesture(r)
    }
    public func onChanged(_ action: @escaping (Value) -> Void) -> _HandledGesture<Value> {
        var r = _recognizer()
        r.changed.append(action)
        return _HandledGesture(r)
    }
    public func updating<S>(_ state: GestureState<S>, body: @escaping (Value, inout S, inout Transaction) -> Void) -> _HandledGesture<Value> {
        var r = _recognizer()
        r.changed.append { v in
            var s = state.storage.value
            var t = Transaction()
            body(v, &s, &t)
            state.storage.set(s)
        }
        r.ended.append { _ in state.storage.set(state.storage.initial) }
        return _HandledGesture(r)
    }
    /// A gesture value of another type, from this one's.
    public func map<T>(_ body: @escaping (Value) -> T) -> _HandledGesture<T> {
        _HandledGesture(_recognizer().mapped { _, v in body(v) })
    }
}

public struct Transaction {
    public init() {}
}

/// State that holds while a gesture goes on, and goes back to its first value when it ends.
@propertyWrapper public struct GestureState<Value>: DynamicProperty {
    final class Storage {
        let initial: Value
        var value: Value
        weak var window: WindowHost?
        init(_ v: Value) { initial = v; value = v }
        func set(_ v: Value) {
            value = v
            MainActor.assumeIsolated { window?.invalidate() }
        }
    }
    let storage: Storage
    public init(wrappedValue: Value) { storage = Storage(wrappedValue) }
    public init(initialValue: Value) { storage = Storage(initialValue) }
    public var wrappedValue: Value { storage.value }
    public var projectedValue: GestureState<Value> { self }
}

extension GestureState: DynamicPropertyBox {
    package func link(_ ctx: BuildContext, _ index: Int) {
        // gesture state is short-lived: it lives in each copy, pointed at the window to redraw
        storage.window = ctx.window
    }
}

// MARK: the gestures

public struct TapGesture: Gesture {
    public typealias Value = Void
    public var count: Int
    public init(count: Int = 1) { self.count = count }
    public func _recognizer() -> _Recognizer<Void> { _Recognizer(taps: true, drags: false) { _ in () } }
}

public struct SpatialTapGesture: Gesture {
    public struct Value: Equatable, @unchecked Sendable {
        public var location: CGPoint
        public var location3D: Point3D
    }
    public var count: Int
    public init(count: Int = 1) { self.count = count }
    public init<C: CoordinateSpaceProtocol>(count: Int = 1, coordinateSpace: C) { self.count = count }
    public func _recognizer() -> _Recognizer<Value> {
        _Recognizer(taps: true, drags: false) { e in Value(location: CGPoint(x: e.location3D.x, y: e.location3D.y), location3D: e.location3D) }
    }
}

public struct DragGesture: Gesture {
    public struct Value: Equatable, @unchecked Sendable {
        public var time: Date
        public var location: CGPoint
        public var startLocation: CGPoint
        public var location3D: Point3D
        public var startLocation3D: Point3D
        public private(set) var inputDevicePose3D: Pose3D?
        public private(set) var startInputDevicePose3D: Pose3D?
        public var translation: CGSize { CGSize(width: location.x - startLocation.x, height: location.y - startLocation.y) }
        public var translation3D: Vector3D { location3D - startLocation3D }
        package var velocity3D = Vector3D.zero
        /// How fast it's going, points a second.
        public var velocity: CGSize { CGSize(width: velocity3D.x, height: velocity3D.y) }
        /// Where it would end, let go now: a quarter of a second on.
        public var predictedEndLocation3D: Point3D { location3D + velocity3D * 0.25 }
        public var predictedEndTranslation3D: Vector3D { predictedEndLocation3D - startLocation3D }
        public var predictedEndLocation: CGPoint { CGPoint(x: predictedEndLocation3D.x, y: predictedEndLocation3D.y) }
        public var predictedEndTranslation: CGSize { CGSize(width: predictedEndTranslation3D.x, height: predictedEndTranslation3D.y) }
    }
    public var minimumDistance: Double
    public init(minimumDistance: Double = 10) { self.minimumDistance = minimumDistance }
    public init<C: CoordinateSpaceProtocol>(minimumDistance: Double = 10, coordinateSpace: C) { self.minimumDistance = minimumDistance }
    private var behavior = HandActivationBehavior.automatic
    /// What a hand starts it with: automatically, a fingertip on it or a pinch at it; or only a pinch.
    public func handActivationBehavior(_ behavior: HandActivationBehavior) -> DragGesture {
        var g = self
        g.behavior = behavior
        return g
    }
    public struct HandActivationBehavior: Hashable, Sendable {
        let kind: Int
        public static let automatic = HandActivationBehavior(kind: 0), pinch = HandActivationBehavior(kind: 1)
    }
    public func _recognizer() -> _Recognizer<Value> {
        // framespace starts a drag a centimetre out; one that may start sooner takes taps too
        let pinches = behavior == .pinch
        return _Recognizer<Value>(taps: minimumDistance < 1, drags: true) { e in
            if pinches && e.source == .touch { return nil }
            return Value(time: e.time, location: CGPoint(x: e.location3D.x, y: e.location3D.y),
                         startLocation: CGPoint(x: e.startLocation3D.x, y: e.startLocation3D.y), location3D: e.location3D,
                         startLocation3D: e.startLocation3D, inputDevicePose3D: e.device,
                         startInputDevicePose3D: e.startDevice, velocity3D: e.velocity3D)
        }
    }
}

public struct LongPressGesture: Gesture {
    public typealias Value = Bool
    public init(minimumDuration: Double = 0.5, maximumDistance: Double = 10) {}
    public func _recognizer() -> _Recognizer<Bool> { _Recognizer(taps: false, drags: false) { _ in true } }
}

public struct MagnifyGesture: Gesture {
    public struct Value: Equatable, @unchecked Sendable {
        public var magnification: Double
        public var startLocation3D: Point3D
    }
    public init(minimumScaleDelta: Double = 0.01) {}
    public func _recognizer() -> _Recognizer<Value> { _Recognizer(taps: false, drags: false) { _ in nil } }
}

public struct RotateGesture3D: Gesture {
    public struct Value: @unchecked Sendable {
        public var startLocation3D: Point3D
    }
    public init(constrainedToAxis: Vector3D? = nil, minimumAngleDelta: Angle = .degrees(1)) {}
    public func _recognizer() -> _Recognizer<Value> { _Recognizer(taps: false, drags: false) { _ in nil } }
}

// MARK: coordinate spaces

public protocol CoordinateSpaceProtocol {}
/// 3D spaces that gestures' values convert between.
public protocol CoordinateSpace3D {}
public struct LocalCoordinateSpace: CoordinateSpaceProtocol, CoordinateSpace3D { public init() {} }
public struct GlobalCoordinateSpace: CoordinateSpaceProtocol, CoordinateSpace3D { public init() {} }
public struct NamedCoordinateSpace: CoordinateSpaceProtocol, CoordinateSpace3D {
    public static func named(_ name: some Hashable) -> NamedCoordinateSpace { NamedCoordinateSpace() }
}
public enum CoordinateSpace: CoordinateSpaceProtocol, Hashable {
    case global, local
    case named(AnyHashable)
}
extension CoordinateSpaceProtocol where Self == LocalCoordinateSpace { public static var local: LocalCoordinateSpace { LocalCoordinateSpace() } }
extension CoordinateSpaceProtocol where Self == GlobalCoordinateSpace { public static var global: GlobalCoordinateSpace { GlobalCoordinateSpace() } }
extension CoordinateSpace3D where Self == LocalCoordinateSpace { public static var local: LocalCoordinateSpace { LocalCoordinateSpace() } }
extension CoordinateSpace3D where Self == GlobalCoordinateSpace { public static var global: GlobalCoordinateSpace { GlobalCoordinateSpace() } }

// MARK: on views

/// A gesture without its value's type, as a view keeps it.
package final class _AnyGesture {
    package let handle: (_GestureEvent) -> Bool
    package let entityOnly: Bool
    let immediate: Bool
    package init<V>(_ r: _Recognizer<V>) {
        handle = { r.handle($0) }
        entityOnly = r.entityOnly
        immediate = r.taps && r.drags
    }
}

public struct GestureMask: OptionSet, Sendable {
    public let rawValue: Int
    public init(rawValue: Int) { self.rawValue = rawValue }
    public static let none = GestureMask([]), gesture = GestureMask(rawValue: 1), subviews = GestureMask(rawValue: 2), all = GestureMask(rawValue: 3)
}

extension View {
    public func gesture<G: Gesture>(_ gesture: G, including mask: GestureMask = .all) -> some View {
        let g = _AnyGesture(gesture._recognizer())
        return node(wrap: { n, _ in GestureNode([g], n) })
    }
    public func simultaneousGesture<G: Gesture>(_ gesture: G, including mask: GestureMask = .all) -> some View { self.gesture(gesture) }
    public func highPriorityGesture<G: Gesture>(_ gesture: G, including mask: GestureMask = .all) -> some View { self.gesture(gesture) }
    public func onTapGesture(count: Int = 1, perform action: @escaping () -> Void) -> some View {
        gesture(TapGesture(count: count).onEnded { action() })
    }
    public func onTapGesture<C: CoordinateSpaceProtocol>(count: Int = 1, coordinateSpace: C = .local, perform action: @escaping (CGPoint) -> Void) -> some View {
        gesture(SpatialTapGesture(count: count).onEnded { action($0.location) })
    }
    public func onLongPressGesture(minimumDuration: Double = 0.5, perform action: @escaping () -> Void) -> some View { self }
}
