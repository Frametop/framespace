// A window or a volume on the shared space: one framespace scene, its views built, laid out and
// drawn on 2D layers (libftspace_ui) before each commit, its 3D content placed, and framespace's
// taps and drags turned into its gestures. AppRuntime opens and closes them; LiveLayer is one of
// its 2D layers.
import CFTSpace
import CFTSpaceUI
import FTSpaceRuntime
import Observation
import simd
#if canImport(Glibc)
import Glibc
#endif

/// The depth a window has for what stands out of it, metres.
package let windowDepth = 0.4
/// A window's corners, points (framespace draws its glass with the same: chrome.cpp).
let windowCorner = 40.0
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
    private var releasedDrag: UInt32?
    private var drags: [UInt32: Drag] = [:]
    /// Drags nothing took, as they began: a button's press whose ray moved (see `event`).
    private var strays: [UInt32: ft_ev_event] = [:]
    /// How far off what it pressed a stray may be let go and still tap it: points on a layer,
    /// metres on an entity.
    private static let straySlack = (layer: 15.0, entity: Float(0.04))

    /// The presses on controls drawn otherwise while they're pressed (ButtonStyle's isPressed), by
    /// gesture: several at once, a finger each. One let go stays, not down, for what it was to be told as.
    private var presses: [UInt32: (control: String, down: Bool)] = [:]

    private struct Drag {
        let handler: _AnyGesture
        let start: Point3D
        let entity: AnyObject?
        /// Where a later event is, nil once what it was on has gone (the drag ends there, with
        /// nothing more told). None for a layer's: it follows `start` by how far the event's `local`
        /// moved from the press's, since a view that grows while dragged makes its layer again
        /// under the drag. framespace reads `local` in the entity as it stood at the press, so this
        /// holds for an attachment's layer turned or scaled too, as the layer's own mapping does.
        let point: ((ft_ev_event) -> Point3D?)?
        let local: [Float]

        var startDevice: Pose3D?
        var pace = DragPace()

        func at(_ e: ft_ev_event) -> Point3D? {
            if let point { return point(e) }
            var e = e
            let l = withUnsafeBytes(of: &e.local) { Array($0.bindMemory(to: Float.self)) }
            // a layer's space is metres, y up; its points are y down (ftui_layer_point)
            return Point3D(x: start.x + Double(l[0] - local[0]) * pointsPerMeter, y: start.y - Double(l[1] - local[1]) * pointsPerMeter,
                           z: start.z + Double(l[2] - local[2]) * pointsPerMeter)
        }
    }

    package init(spec: SceneSpec, scene: UInt32) {
        self.spec = spec
        self.scene = scene
        size = spec.size
    }

    package var isVolume: Bool { spec.volumetric }
    package var isImmersive: Bool { spec.immersive }
    /// Its 2D size, points: none in an immersive space, whose views are laid out about its origin.
    var points: CGSize { isImmersive ? .zero : CGSize(width: size.width * pointsPerMeter, height: size.height * pointsPerMeter) }
    /// The depth of its first layer in its scene, metres (the scene's middle is its origin).
    var base: Double { isImmersive ? 0 : -size.depth / 2 + glassGap }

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

    /// Whether the control at `path` is pressed (its layer is told it's its `control`). Pressing it
    /// or letting it go builds the window again.
    func isPressed(_ path: String) -> Bool { presses.values.contains { $0.control == path && $0.down } }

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
        root.place(Alignment.center.place(root, root.size(Proposal(area)), in: whole))
        let c = Collector(root: whole, unbounded: isImmersive)
        if !isVolume, !isImmersive { c.corner = windowCorner }
        if isVolume { c.front = size.depth - 0.03 }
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

    /// The layers on framespace made to match what this build draws.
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
            layer.control = s.control
            live[s.path] = layer
        }
        for (_, old) in layers { old.gone() }
        layers = live
    }

    private var scheduled = false
    private func place(_ specs: [HostSpec]) {
        var moving = false
        let now = ProcessInfo.processInfo.systemUptime
        hosts = specs
        placements = [:]
        let area = points
        let depth = size.depth * pointsPerMeter
        for h in specs {
            let x = (Double(h.frame.midX) - Double(area.width) / 2) / pointsPerMeter
            let y = -(Double(h.frame.midY) - Double(area.height) / 2) / pointsPerMeter
            // in a window its content starts on the glass, or stands in the depth .frame(depth:) gave it
            var pose = h.pose
            for effect in h.pose.effects where effect(now, &pose) { moving = true }
            let own = pose.depth
            let z = isVolume || isImmersive ? h.z : -size.depth / 2 + h.z + (own ?? 0) / 2 / pointsPerMeter
            let p = HostPlacement(scene: scene, origin: SIMD3(Float(x), Float(y), Float(z + pose.shift / pointsPerMeter)),
                                  size: Size3D(width: Double(h.frame.width), height: Double(h.frame.height), depth: own ?? depth),
                                  zOrigin: (own ?? (isVolume ? depth : 0)) / 2, pose: pose)
            placements[ObjectIdentifier(h.host)] = p
            h.host.place(p)
        }
        if moving && !scheduled {
            scheduled = true
            DispatchQueue.main.asyncAfter(deadline: .now() + .milliseconds(11)) { [weak self] in
                guard let self, self.isOpen else { return }
                self.scheduled = false
                self.place(self.hosts)
            }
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
        // the server holds the id for what's still on its way into the scene until it hears this
        if let conn = Space.shared.conn { Space.shared.call(fts_scene_gone(conn, scene)) }
        AppRuntime.shared?.closed(self)
    }

    private func controller(_ event: ft_ev_event, point: ((ft_ev_event) -> Point3D?)?) -> Pose3D? {
        guard isImmersive, event.source == FT_SRC_CONTROLLER.rawValue, let point else { return nil }
        var event = event
        let m = withUnsafeBytes(of: &event.device) { Array($0.bindMemory(to: Float.self)) }
        guard m.allSatisfy({ $0.isFinite }), m[0]*m[0] + m[4]*m[4] + m[8]*m[8] > 0 else { return nil }
        event.point = (m[3], m[7], m[11])
        guard let position = point(event) else { return nil }
        // Reflect the device rotation through SwiftUI's downward Y axis.
        let q = simd_quatf(matrix34(m)).normalized
        return Pose3D(position: position, rotation: Rotation3D(simd_quatf(ix: -q.imag.x, iy: q.imag.y, iz: -q.imag.z, r: q.real)))
    }

    package func event(_ e: ft_ev_event) {
        var e = e
        let local = withUnsafeBytes(of: &e.local) { Array($0.bindMemory(to: Float.self)) }
        let source: _GestureEvent.Source = e.source == FT_SRC_TOUCH.rawValue ? .touch : e.source == FT_SRC_PINCH.rawValue ? .pinch : .ray
        switch Int(e.kind) {
        case Int(FT_PRESS.rawValue):
            presses = presses.filter { $0.value.down }
            releasedDrag = nil
            if let control = (Space.shared.object(e.entity) as? LiveLayer)?.control {
                presses[e.gesture] = (control, true)
                invalidate()
            }
        case Int(FT_RELEASE.rawValue):
            if presses[e.gesture] != nil {
                presses[e.gesture]?.down = false
                invalidate()
            }
            // Release precedes tap or drag-end, and on cancellation may arrive alone.
            guard drags[e.gesture]?.handler.immediate == true else { return }
            releasedDrag = e.gesture
            e.kind = FT_DRAG_END.rawValue
            fallthrough
        case Int(FT_DRAG_CHANGE.rawValue), Int(FT_DRAG_END.rawValue):
            let ended = Int(e.kind) == Int(FT_DRAG_END.rawValue)
            guard var d = drags[e.gesture] else {
                if ended, let began = strays.removeValue(forKey: e.gesture), stillOn(began, e) { tap(began) }
                return
            }
            guard let at = d.at(e) else { drags[e.gesture] = nil; return }
            var g = _GestureEvent(kind: ended ? .ended : .changed, entity: d.entity, location3D: at, startLocation3D: d.start)
            g.source = source
            g.device = controller(e, point: d.point)
            g.startDevice = d.startDevice
            g.velocity3D = d.pace.at(at)
            drags[e.gesture] = ended ? nil : d
            _ = d.handler.handle(g)
            return
        case Int(FT_DRAG_BEGIN.rawValue) where drags[e.gesture] != nil: return
        case Int(FT_TAP.rawValue) where releasedDrag == e.gesture: return
        default: break
        }
        let press = Int(e.kind) == Int(FT_PRESS.rawValue)
        let tap = Int(e.kind) == Int(FT_TAP.rawValue)
        let candidates: [(handler: _AnyGesture, at: (ft_ev_event) -> Point3D?, entity: AnyObject?, later: ((ft_ev_event) -> Point3D?)?)]
        // a control that changes size pressed is on a new layer by the time it's let go
        let object = Space.shared.object(e.entity) ?? presses[e.gesture].flatMap { p in layers.values.first { $0.control == p.control } }
        if let layer = object as? LiveLayer {
            guard let p = layer.point(local) else { return }
            let hit = layer.taps.enumerated().filter { $0.element.rect.contains(p) }
                .sorted { $0.element.depth != $1.element.depth ? $0.element.depth > $1.element.depth : $0.offset < $1.offset }
            candidates = hit.flatMap { t in
                t.element.handlers.map { h in
                    (h, { _ in Point3D(x: Double(p.x) - Double(t.element.rect.minX), y: Double(p.y) - Double(t.element.rect.minY), z: 0) },
                     nil as AnyObject?, nil)
                }
            }
        } else if let object, let h = hosts.first(where: { $0.host.owns(object) }), let p = placements[ObjectIdentifier(h.host)] {
            guard h.host.takes(object, direct: source != .ray) else { return }
            let at = { (ev: ft_ev_event) -> Point3D? in
                var ev = ev
                let s = withUnsafeBytes(of: &ev.point) { Array($0.bindMemory(to: Float.self)) }
                return p.local(scene: SIMD3(s[0], s[1], s[2]))
            }
            candidates = h.gestures.map { g in (g, at, object as AnyObject?, at) }
        } else {
            return
        }
        for c in candidates {
            if press && !c.handler.immediate { return }
            guard let at = c.at(e) else { continue }
            var g = _GestureEvent(kind: tap ? .tap : .began, entity: c.entity, location3D: at, startLocation3D: at)
            g.source = source
            g.device = controller(e, point: c.later)
            g.startDevice = g.device
            if c.handler.handle(g) {
                if !tap {
                    drags[e.gesture] = Drag(handler: c.handler, start: at, entity: c.entity, point: c.later, local: local, startDevice: g.device)
                    _ = drags[e.gesture]?.pace.at(at)
                }
                return
            }
        }
        if !tap && !press { strays[e.gesture] = e }
    }

    /// The press `began` was, as a tap: nothing on it drags, so a hand that moved as it pressed
    /// still meant what it pressed.
    private func tap(_ began: ft_ev_event) {
        var e = began
        e.kind = FT_TAP.rawValue
        event(e)
    }

    /// Whether a drag that ended at `end` is still on what it began on.
    private func stillOn(_ began: ft_ev_event, _ end: ft_ev_event) -> Bool {
        var (a, b) = (began, end)
        if let layer = Space.shared.object(began.entity) as? LiveLayer {
            guard let from = layer.point(withUnsafeBytes(of: &a.local) { Array($0.bindMemory(to: Float.self)) }),
                  let to = layer.point(withUnsafeBytes(of: &b.local) { Array($0.bindMemory(to: Float.self)) }) else { return false }
            let slack = -Self.straySlack.layer
            return layer.taps.contains { $0.rect.contains(from) && $0.rect.insetBy(dx: slack, dy: slack).contains(to) }
        }
        let t = withUnsafeBytes(of: &b.translation) { Array($0.bindMemory(to: Float.self)) }
        return simd_length(SIMD3(t[0], t[1], t[2])) < Self.straySlack.entity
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
        if isImmersive { Tracking.shared.lost() }
        for (_, l) in layers { l.gone() }
        layers = [:]
        for (_, v) in kept { (v as? SpatialHost)?.remove() }
        kept = [:]
        for (_, n) in appeared { n.disappear?() }
        appeared = [:]
        for (_, t) in tasks { t.cancel() }
        tasks = [:]
        drags = [:]
        strays = [:]
        presses = [:]
        hosts = []
        Space.shared.release(scene)
        Space.shared.needsCommit()
    }
}
