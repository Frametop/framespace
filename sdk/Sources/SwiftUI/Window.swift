// A window or a volume on the shared space: one ft-space scene, its views built, laid out and
// drawn on 2D layers (libftspace_ui) before each commit, its 3D content placed, and ft-space's
// taps and drags turned into its gestures. AppRuntime opens and closes them.
import CFTSpace
import CFTSpaceUI
import FTSpaceRuntime
import Observation
import simd
#if canImport(Glibc)
import Glibc
#endif

/// The depth a window has for what stands out of it, metres.
package let windowDepth = 0.12
/// How far a window's first layer stands in front of the back of its box (its glass), metres.
let glassGap = 0.002

@MainActor package final class WindowHost: SceneHost {
    package let spec: SceneSpec
    package let scene: UInt32
    /// Width, height and depth, metres.
    package private(set) var size: Size3D
    package private(set) var pose: simd_float4x4?
    private(set) var isOpen = true
    private var dirty = true

    private var kept: [String: Any] = [:]
    private var touched: Set<String> = []
    private var layers: [String: LiveLayer] = [:]
    private var hosts: [HostSpec] = []
    private var placements: [ObjectIdentifier: HostPlacement] = [:]
    private var appeared: [String: LifecycleNode] = [:]
    private var tasks: [String: Task<Void, Never>] = [:]
    private var after: [@MainActor () -> Void] = []
    private var drags: [UInt32: Drag] = [:]

    private struct Drag {
        let handler: _AnyGesture
        let start: Point3D
        let entity: AnyObject?
        let at: (ft_ev_event) -> Point3D
    }

    package init(spec: SceneSpec, scene: UInt32) {
        self.spec = spec
        self.scene = scene
        size = spec.size
    }

    package var isVolume: Bool { spec.volumetric }
    /// Its 2D size, points.
    var points: CGSize { CGSize(width: size.width * pointsPerMeter, height: size.height * pointsPerMeter) }
    /// The depth of its first layer in its scene, metres (the scene's middle is its origin).
    var base: Double { -size.depth / 2 + glassGap }

    // MARK: kept between builds

    /// What's kept under `key` (made by `make` the first time), for as long as builds ask for it.
    package func keep<T>(_ key: String, _ make: () -> T) -> T {
        touched.insert(key)
        if let v = kept[key] as? T { return v }
        let v = make()
        if let old = kept[key] as? SpatialHost { old.remove() }
        kept[key] = v
        return v
    }

    /// Runs `f` once this build is drawn (.onChange's actions).
    package func afterBuild(_ f: @escaping @MainActor () -> Void) { after.append(f) }

    /// Something it shows changed: build it again before the next commit.
    package func invalidate() {
        guard isOpen else { return }
        dirty = true
        Space.shared.needsCommit()
    }

    // MARK: building and drawing

    func render() {
        guard isOpen, dirty, Space.shared.conn != nil else { return }
        dirty = false
        touched = []
        var env = AppRuntime.shared?.environment ?? EnvironmentValues()
        env.window = self
        for f in spec.env { f(&env) }
        let ctx = BuildContext(window: self, path: "w", env: env)
        let c = withObservationTracking {
            build(ctx)
        } onChange: { [scene] in
            DispatchQueue.main.async {
                MainActor.assumeIsolated { AppRuntime.shared?.windows.first { $0.scene == scene }?.invalidate() }
            }
        }
        sync(c.layers)
        place(c.hosts)
        for key in kept.keys where !touched.contains(key) {
            if let h = kept[key] as? SpatialHost { h.remove() }
            kept[key] = nil
        }
        lifecycle(c.lifecycles)
        let run = after
        after = []
        for f in run { f() }
    }

    private func build(_ ctx: BuildContext) -> Collector {
        let root = spec.make(ctx)
        var area = points
        if spec.contentSize {
            let want = root.size(.ideal)
            let fit = CGSize(width: max(Double(want.width), 100).rounded(.up), height: max(Double(want.height), 60).rounded(.up))
            if fit != area { resize(to: fit) }
            area = fit
        }
        let whole = CGRect(origin: .zero, size: area)
        root.place(Alignment.center.place(root.size(Proposal(area)), in: whole))
        let c = Collector(root: whole)
        root.collect(c)
        c.finish()
        return c
    }

    private func resize(to p: CGSize) {
        size = Size3D(width: Double(p.width) / pointsPerMeter, height: Double(p.height) / pointsPerMeter, depth: size.depth)
        guard let conn = Space.shared.conn else { return }
        var s: [Float] = [Float(size.width), Float(size.height), Float(size.depth)]
        Space.shared.call(fts_scene_size(conn, scene, &s))
    }

    /// The layers on ft-space made to match what this build draws.
    private func sync(_ specs: [LayerSpec]) {
        guard let conn = Space.shared.conn else { return }
        var live: [String: LiveLayer] = [:]
        let area = points
        for s in specs {
            let w = Int(Double(s.frame.width).rounded(.up)), h = Int(Double(s.frame.height).rounded(.up))
            var l = layers.removeValue(forKey: s.path)
            if let old = l, old.w != w || old.h != h {
                old.gone()
                l = nil
            }
            if l == nil {
                l = LiveLayer(conn: conn, scene: scene, w: w, h: h)
                if l == nil { continue }
            }
            let layer = l!
            let x = (Double(s.frame.minX) + Double(w) / 2 - Double(area.width) / 2) / pointsPerMeter
            let y = -(Double(s.frame.minY) + Double(h) / 2 - Double(area.height) / 2) / pointsPerMeter
            layer.update(at: SIMD3(Float(x), Float(y), Float(base + s.z)), hover: s.hover, taps: s.taps, ops: s.ops)
            live[s.path] = layer
        }
        for (_, old) in layers { old.gone() }
        layers = live
    }

    private func place(_ specs: [HostSpec]) {
        hosts = specs
        placements = [:]
        let area = points
        let depth = size.depth * pointsPerMeter
        for h in specs {
            let x = (Double(h.frame.midX) - Double(area.width) / 2) / pointsPerMeter
            let y = -(Double(h.frame.midY) - Double(area.height) / 2) / pointsPerMeter
            let z = isVolume ? h.z : -size.depth / 2 + h.z
            let p = HostPlacement(scene: scene, origin: SIMD3(Float(x), Float(y), Float(z)),
                                  size: Size3D(width: Double(h.frame.width), height: Double(h.frame.height), depth: depth),
                                  zOrigin: isVolume ? depth / 2 : 0)
            placements[ObjectIdentifier(h.host)] = p
            h.host.place(p)
        }
    }

    private func lifecycle(_ nodes: [LifecycleNode]) {
        var now: [String: LifecycleNode] = [:]
        for n in nodes { now[n.key] = n }
        for (key, n) in appeared where now[key] == nil {
            tasks.removeValue(forKey: key)?.cancel()
            n.disappear?()
        }
        for (key, n) in now where appeared[key] == nil {
            n.appear?()
            if let t = n.task { tasks[key] = Task { @MainActor in await t() } }
        }
        appeared = now
    }

    // MARK: SceneHost

    package func placed(_ p: ft_ev_placed) {
        var pose = p.pose
        self.pose = matrix34(withUnsafeBytes(of: &pose) { Array($0.bindMemory(to: Float.self)) })
    }

    package func closed() {
        tearDown()
        AppRuntime.shared?.closed(self)
    }

    package func event(_ e: ft_ev_event) {
        var e = e
        let local = withUnsafeBytes(of: &e.local) { Array($0.bindMemory(to: Float.self)) }
        switch Int(e.kind) {
        case Int(FT_DRAG_CHANGE.rawValue), Int(FT_DRAG_END.rawValue):
            guard let d = drags[e.gesture] else { return }
            let ended = Int(e.kind) == Int(FT_DRAG_END.rawValue)
            if ended { drags[e.gesture] = nil }
            _ = d.handler.handle(_GestureEvent(kind: ended ? .ended : .changed, entity: d.entity, location3D: d.at(e), startLocation3D: d.start))
            return
        default: break
        }
        let tap = Int(e.kind) == Int(FT_TAP.rawValue)
        let candidates: [(handler: _AnyGesture, at: (ft_ev_event) -> Point3D, entity: AnyObject?)]
        let object = Space.shared.object(e.entity)
        if let layer = object as? LiveLayer {
            var x: Float = 0, y: Float = 0
            _ = ftui_layer_point(layer.layer, local, &x, &y)
            let p = CGPoint(x: Double(x), y: Double(y))
            let hit = layer.taps.enumerated().filter { $0.element.rect.contains(p) }
                .sorted { $0.element.depth != $1.element.depth ? $0.element.depth > $1.element.depth : $0.offset < $1.offset }
            candidates = hit.flatMap { t in
                t.element.handlers.map { h in
                    (h, { (ev: ft_ev_event) -> Point3D in
                        var ev = ev
                        let l = withUnsafeBytes(of: &ev.local) { Array($0.bindMemory(to: Float.self)) }
                        var x: Float = 0, y: Float = 0
                        _ = ftui_layer_point(layer.layer, l, &x, &y)
                        return Point3D(x: Double(x) - Double(t.element.rect.minX), y: Double(y) - Double(t.element.rect.minY), z: 0)
                    }, nil as AnyObject?)
                }
            }
        } else if let object, let h = hosts.first(where: { $0.host.owns(object) }), let p = placements[ObjectIdentifier(h.host)] {
            candidates = h.gestures.map { g in
                (g, { (ev: ft_ev_event) -> Point3D in
                    var ev = ev
                    let s = withUnsafeBytes(of: &ev.point) { Array($0.bindMemory(to: Float.self)) }
                    return p.local(scene: SIMD3(s[0], s[1], s[2]))
                }, object as AnyObject?)
            }
        } else {
            return
        }
        for c in candidates {
            let at = c.at(e)
            if c.handler.handle(_GestureEvent(kind: tap ? .tap : .began, entity: c.entity, location3D: at, startLocation3D: at)) {
                if !tap { drags[e.gesture] = Drag(handler: c.handler, start: at, entity: c.entity, at: c.at) }
                return
            }
        }
    }

    // MARK: going

    /// Closes it from the app (dismissWindow).
    package func dismiss() {
        guard isOpen else { return }
        tearDown()
        if let conn = Space.shared.conn { Space.shared.call(fts_scene_gone(conn, scene)) }
        Space.shared.scene(scene, host: nil)
        AppRuntime.shared?.closed(self)
    }

    /// Everything it made, taken out (the scene itself stays for the caller).
    private func tearDown() {
        isOpen = false
        for (_, l) in layers { l.gone() }
        layers = [:]
        for (_, v) in kept { (v as? SpatialHost)?.remove() }
        kept = [:]
        for (_, n) in appeared { n.disappear?() }
        appeared = [:]
        for (_, t) in tasks { t.cancel() }
        tasks = [:]
        drags = [:]
        hosts = []
        Space.shared.release(scene)
        Space.shared.needsCommit()
    }
}

/// One 2D layer on ft-space, kept while its view draws on it.
@MainActor final class LiveLayer {
    let id: UInt32
    let layer: OpaquePointer
    let w: Int, h: Int
    private var ops: [DrawOp]?
    private var at: SIMD3<Float>?
    private var flags: UInt32?
    private(set) var taps: [(rect: CGRect, depth: Int, handlers: [_AnyGesture])] = []

    init?(conn: OpaquePointer, scene: UInt32, parent: UInt32 = 0, w: Int, h: Int) {
        let id = Space.shared.newId()
        let scale = Float(min(Double(FTUI_SCALE), 4096 / Double(max(w, h, 1))))
        guard let l = ftui_layer_new(conn, id, scene, parent, Float(w), Float(h), scale) else {
            fputs("\(Space.shared.appName): a \(w) x \(h) layer: \(String(cString: strerror(errno)))\n", stderr)
            Space.shared.release(id)
            return nil
        }
        self.id = id
        layer = l
        self.w = w
        self.h = h
        Space.shared.markSent()
        Space.shared.register(id, self)
    }

    func update(at p: SIMD3<Float>, hover: Bool, taps: [(rect: CGRect, depth: Int, handlers: [_AnyGesture])], ops: [DrawOp]) {
        self.taps = taps
        if at != p {
            at = p
            Space.shared.call(ftui_layer_place(layer, p.x, p.y, p.z))
        }
        let f: UInt32 = hover ? FT_IN_TARGET.rawValue | FT_IN_HOVER.rawValue | FT_IN_COLLISION.rawValue
            : taps.isEmpty ? 0 : FT_IN_TARGET.rawValue | FT_IN_COLLISION.rawValue
        if flags != f {
            flags = f
            Space.shared.call(ftui_layer_input(layer, f))
        }
        if self.ops != ops {
            self.ops = ops
            guard let cr = ftui_layer_draw(layer) else { return }
            draw(ops, on: cr)
            Space.shared.call(ftui_layer_show(layer, cr))
        }
    }

    func gone() {
        if ftui_layer_gone(layer) != 0 { Space.shared.call(-1) } else { Space.shared.markSent() }
        Space.shared.release(id)
    }
}

// MARK: the app

/// The app's scenes, and the windows open from them.
@MainActor package final class AppRuntime {
    package static var shared: AppRuntime?
    package let specs: [SceneSpec]
    package private(set) var windows: [WindowHost] = []
    package var environment = EnvironmentValues()
    private let app: Any

    init(app: Any, specs: [SceneSpec]) {
        self.app = app
        self.specs = specs
    }

    /// Connects, opens the first scene, and runs the main queue for good.
    package static func run<A: App>(_ type: A.Type) -> Never {
        let app = A()
        let rt = AppRuntime(app: app, specs: sceneSpecs(app.body))
        shared = rt
        Space.shared.connect(app: appName())
        Space.shared.addFlusher(order: 0) { AppRuntime.shared?.flush() }
        guard let first = rt.specs.first else {
            fputs("\(appName()): no window or volume to open\n", stderr)
            exit(1)
        }
        rt.open(first)
        dispatchMain()
    }

    static func appName() -> String {
        let name = ProcessInfo.processInfo.processName
        return name.isEmpty ? "App" : name
    }

    func flush() {
        for w in windows { w.render() }
    }

    @discardableResult package func open(_ spec: SceneSpec) -> WindowHost? {
        if let w = windows.first(where: { $0.spec === spec }) { return w }
        guard let conn = Space.shared.conn else { return nil }
        let id = Space.shared.newId()
        let w = WindowHost(spec: spec, scene: id)
        var size: [Float] = [Float(w.size.width), Float(w.size.height), Float(w.size.depth)]
        Space.shared.call(fts_scene(conn, id, spec.volumetric ? FT_VOLUME.rawValue : FT_WINDOW.rawValue, &size, spec.title ?? AppRuntime.appName()))
        Space.shared.scene(id, host: w)
        windows.append(w)
        w.invalidate()
        return w
    }

    package func open(id: String) {
        guard let spec = specs.first(where: { $0.id == id }) else {
            fputs("\(AppRuntime.appName()): no window \"\(id)\" to open\n", stderr)
            return
        }
        open(spec)
    }

    package func dismiss(id: String) {
        for w in windows where w.spec.id == id { w.dismiss() }
    }

    /// `w` closed, by the viewer or the app. The app ends with its last window, as on visionOS.
    func closed(_ w: WindowHost) {
        windows.removeAll { $0 === w }
        if windows.isEmpty {
            DispatchQueue.main.async {
                MainActor.assumeIsolated {
                    Space.shared.flush()
                    exit(0)
                }
            }
        }
    }
}
