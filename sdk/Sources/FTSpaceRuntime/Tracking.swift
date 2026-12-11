// Where the viewer's head and hands are, as framespace tells an app that asks (FT_TRACK), in its
// immersive space. ARKit's providers and RealityKit's anchors each ask for what they need; it's
// asked for while any of them does. framespace tells nothing while no immersive space is open.
import CFTSpace
import simd

package struct TrackingWants: OptionSet, Sendable {
    package let rawValue: UInt32
    package init(rawValue: UInt32) { self.rawValue = rawValue }
    package static let head = TrackingWants(rawValue: FT_TRACK_HEAD.rawValue)
    package static let hands = TrackingWants(rawValue: FT_TRACK_HANDS.rawValue)
}

/// Where the headset was, at a time (CLOCK_MONOTONIC, nanoseconds).
package struct TrackedHead: Sendable {
    package let ns: UInt64
    package let pose: simd_float4x4
}

/// The hands as the cameras saw them at a time; a hand that isn't seen is nil.
package struct TrackedHands: Sendable {
    package let ns: UInt64
    /// How old the hands the viewer sees are, as they see them, in seconds: nothing for drawn
    /// ones, but a picture of the viewer's own is as old as the cameras took to show it.
    package let late: Double
    package let left: TrackedHand?
    package let right: TrackedHand?
}

@MainActor package final class Tracking {
    package static let shared = Tracking()

    package private(set) var head: TrackedHead?
    package private(set) var hands: TrackedHands?

    private struct Listener {
        weak var who: AnyObject?
        let run: @MainActor () -> Void
    }
    private var asks: [ObjectIdentifier: (who: Weak, wants: TrackingWants)] = [:]
    private var listeners: [Listener] = []
    private var told: TrackingWants = []

    private struct Weak { weak var it: AnyObject? }

    private init() {}

    /// `who` wants `wants` from now on (nothing: it's done). `heard` runs after each time
    /// framespace tells something, or stops telling, until `who` goes.
    package func ask(_ who: AnyObject, _ wants: TrackingWants, heard: (@MainActor () -> Void)? = nil) {
        asks[ObjectIdentifier(who)] = wants.isEmpty ? nil : (Weak(it: who), wants)
        listeners.removeAll { $0.who == nil || $0.who === who }
        if !wants.isEmpty, let heard { listeners.append(Listener(who: who, run: heard)) }
        tell()
    }

    private func tell() {
        asks = asks.filter { $0.value.who.it != nil }
        let wants = asks.values.reduce(into: TrackingWants()) { $0.formUnion($1.wants) }
        guard wants != told, let c = Space.shared.conn else { return }
        told = wants
        Space.shared.call(fts_track(c, wants.rawValue))
        if !wants.contains(.hands) { hands = nil }
        if !wants.contains(.head) { head = nil }
    }

    /// From framespace.
    func heard(_ e: ft_ev_tracked) {
        var e = e
        if e.flags & FT_TRACK_HEAD.rawValue != 0 {
            head = TrackedHead(ns: e.head_ns, pose: matrix34(withUnsafeBytes(of: &e.head) { Array($0.bindMemory(to: Float.self)) }))
        }
        if e.flags & FT_TRACK_HANDS.rawValue != 0 {
            hands = TrackedHands(ns: e.hands_ns, late: Double(e.hands_late_ns) / 1e9, left: TrackedHand(e.hand.0, right: false), right: TrackedHand(e.hand.1, right: true))
        }
        run()
    }

    /// The immersive space closed: nothing is told until another opens.
    package func lost() {
        guard head != nil || hands != nil else { return }
        head = nil
        hands = nil
        run()
    }

    private func run() {
        for l in listeners where l.who != nil { l.run() }
        tell()   // (whoever went without saying)
    }

    /// Forgets everyone (the tests, with Space.reset).
    package func reset() {
        head = nil
        hands = nil
        asks = [:]
        listeners = []
        told = []
    }
}
