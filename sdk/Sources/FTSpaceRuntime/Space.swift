// The app's one connection to framespace, shared by the SDK's SwiftUI and RealityKit (not for
// apps: everything here is `package`). It runs on the main dispatch queue, which is the main
// actor's: framespace's messages arrive through a read source on it, and changes go out together
// in one commit at the end of each turn of the queue, so a picture never shows half an update.
import CFTSpace
import Dispatch
import simd
#if canImport(Glibc)
import Glibc
#endif

/// A scene's owner: a window or a volume. It hears where the scene stands, when someone closes
/// it, and the taps and drags on its entities.
@MainActor package protocol SceneHost: AnyObject {
    func placed(_ p: ft_ev_placed)
    func closed()
    func event(_ e: ft_ev_event)
}

@MainActor package final class Space {
    package static let shared = Space()

    /// The connection (fts_conn *), nil until connect or adopt.
    package private(set) var conn: OpaquePointer?
    package private(set) var appName = "App"

    package private(set) var active = true
    package var audioActivityChanged: (@MainActor (Bool) -> Void)?
    package var activityChanged: (@MainActor () -> Void)?
    /// The wearer's drawn hands stop at this app's things (FT_HANDS_STOP): sent when it changes, and
    /// on connecting when it's off.
    package var handsStop = true {
        didSet { if handsStop != oldValue, let c = conn { call(fts_hands_stop(c, handsStop ? 1 : 0)) } }
    }
    private var source: DispatchSourceRead?
    private var nextId: UInt32 = 1
    private var freeIds: [UInt32] = []
    private var freedThisCommit: [UInt32] = []
    private var hosts: [UInt32: SceneHost] = [:]
    private var objects: [UInt32: Weak] = [:]
    private var flushers: [(order: Int, run: @MainActor () -> Void)] = []
    private var scheduled = false
    private var flushing = false
    /// Something went out since the last commit.
    private var sent = false
    /// Called with framespace's reason when it hangs up; the default prints it and exits.
    package var onHangUp: @MainActor (String) -> Void = { why in
        fputs("\(Space.shared.appName): \(why)\n", stderr)
        exit(1)
    }

    private struct Weak { weak var object: AnyObject? }

    private init() {}

    /// Connects as `app` to framespace ($FRAMESPACE_SOCKET, or its usual socket).
    package func connect(app: String) {
        guard conn == nil else { return }
        appName = app
        var err = [CChar](repeating: 0, count: 256)
        guard let c = fts_connect(app, nil, &err, err.count) else {
            onHangUp(String(cString: err))
            return
        }
        start(c)
    }

    /// The same over a socket already connected (the tests' socket pair). False when framespace's
    /// welcome didn't come.
    @discardableResult package func adopt(fd: Int32, app: String) -> Bool {
        appName = app
        var err = [CChar](repeating: 0, count: 256)
        guard let c = fts_adopt(fd, app, &err, err.count) else { return false }
        start(c)
        return true
    }

    private func start(_ c: OpaquePointer) {
        conn = c
        guard fts_watch_activity(c) == 0, fts_drag_poses(c) == 0, handsStop || fts_hands_stop(c, 0) == 0 else { return hungUp() }
        let s = DispatchSource.makeReadSource(fileDescriptor: fts_fd(c), queue: .main)
        s.setEventHandler { MainActor.assumeIsolated { Space.shared.pump() } }
        s.resume()
        source = s
    }

    /// Forgets the connection and everything on it (the tests, between cases).
    package func reset() {
        drop()
        nextId = 1
        freeIds = []
        freedThisCommit = []
        hosts = [:]
        objects = [:]
        flushers = []
        scheduled = false
        sent = false
        active = true
        handsStop = true
        Tracking.shared.reset()
    }

    // MARK: ids

    /// A fresh id, the same in every kind (entity, mesh, texture, material), so a 2D layer can
    /// take one number for all of them (ftspace_ui.h).
    package func newId() -> UInt32 {
        if let id = freeIds.popLast() { return id }
        defer { nextId += 1 }
        return nextId
    }

    /// `id` can be used again once what freed it has been committed.
    package func release(_ id: UInt32) {
        guard id != 0 else { return }
        objects[id] = nil
        freedThisCommit.append(id)
    }

    /// Which object an entity id belongs to, for events (an Entity, or a 2D layer).
    package func register(_ id: UInt32, _ object: AnyObject) { objects[id] = Weak(object: object) }
    package func object(_ id: UInt32) -> AnyObject? { objects[id]?.object }

    // MARK: sending

    /// Checks what an fts_ call returned. framespace closed the connection when it's not 0.
    package func call(_ result: Int32) {
        if result != 0 {
            hungUp()
        } else {
            sent = true
        }
    }

    /// Something was sent behind the SDK's back (by libftspace_ui), so a commit is due.
    package func markSent() { sent = true }

    package func scene(_ id: UInt32, host: SceneHost?) { hosts[id] = host }

    // MARK: committing

    /// Runs `run` before every commit, after those of a lower `order`: SwiftUI lays out windows
    /// first (0), and RealityKit sends its entities after (10).
    package func addFlusher(order: Int, _ run: @escaping @MainActor () -> Void) {
        flushers.append((order, run))
        flushers.sort { $0.order < $1.order }
    }

    /// Something changed: flush and commit at the end of this turn of the main queue.
    package func needsCommit() {
        guard conn != nil, !scheduled else { return }
        scheduled = true
        DispatchQueue.main.async { MainActor.assumeIsolated { Space.shared.flush() } }
    }

    /// Runs the flushers and commits what they sent, now.
    package func flush() {
        scheduled = false
        guard let c = conn, !flushing else { return }
        flushing = true
        for f in flushers { f.run() }
        flushing = false
        guard conn != nil else { return }
        if sent {
            sent = false
            call(fts_commit(c))
            sent = false
            freeIds.append(contentsOf: freedThisCommit)
            freedThisCommit = []
        }
    }

    // MARK: receiving

    /// Reads every message waiting.
    package func pump() {
        while let c = conn {
            var msg = fts_message()
            let got = fts_next(c, &msg, 0)
            if got < 0 { return hungUp() }
            if got == 0 { return }
            handle(msg)
        }
    }

    /// Waits up to `ms` for a message and handles it (the tests, which don't run the main queue).
    @discardableResult package func waitOne(ms: Int32) -> Bool {
        guard let c = conn else { return false }
        var msg = fts_message()
        let got = fts_next(c, &msg, ms)
        if got < 0 { hungUp(); return false }
        if got == 0 { return false }
        handle(msg)
        return true
    }

    private func handle(_ msg: fts_message) {
        switch Int(msg.type) {
        case Int(FT_EV_ACTIVITY.rawValue):
            let next = msg.u.activity.active != 0
            if next != active {
                active = next
                audioActivityChanged?(next)
                activityChanged?()
                if !active { Tracking.shared.lost() }
            }
        case Int(FT_EV_PLACED.rawValue): hosts[msg.u.placed.scene]?.placed(msg.u.placed)
        case Int(FT_EV_CLOSED.rawValue):
            if let h = hosts.removeValue(forKey: msg.u.closed.id) { h.closed() }
        case Int(FT_EV_EVENT.rawValue): hosts[msg.u.event.scene]?.event(msg.u.event)
        case Int(FT_EV_TRACKED.rawValue): Tracking.shared.heard(msg.u.tracked)
        case Int(FT_EV_ERROR.rawValue):
            var e = msg.u.error
            let text = withUnsafeBytes(of: &e.text) { String(cString: $0.bindMemory(to: CChar.self).baseAddress!) }
            failed(text)
        default: break
        }
    }

    private func hungUp() { failed("the shared space hung up") }

    private func failed(_ why: String) {
        drop()
        onHangUp(why)
    }

    /// Ends the connection. Its socket closes once the read source is cancelled: libdispatch
    /// needs the descriptor until then, or a socket opened meanwhile, given the same number,
    /// never hears from its own source.
    private func drop() {
        guard let c = conn else { return }
        conn = nil
        if let s = source {
            s.setCancelHandler { fts_disconnect(c) }
            s.cancel()
        } else {
            fts_disconnect(c)
        }
        source = nil
    }
}

// MARK: transforms on the wire

/// A column-major 4x4 as the protocol's 3x4 row-major [rotation*scale | translation].
package func rows34(_ m: simd_float4x4) -> [Float] {
    [m.columns.0.x, m.columns.1.x, m.columns.2.x, m.columns.3.x,
     m.columns.0.y, m.columns.1.y, m.columns.2.y, m.columns.3.y,
     m.columns.0.z, m.columns.1.z, m.columns.2.z, m.columns.3.z]
}

/// The protocol's 3x4 row-major as a column-major 4x4.
package func matrix34(_ r: [Float]) -> simd_float4x4 {
    simd_float4x4(SIMD4(r[0], r[4], r[8], 0), SIMD4(r[1], r[5], r[9], 0), SIMD4(r[2], r[6], r[10], 0), SIMD4(r[3], r[7], r[11], 1))
}
