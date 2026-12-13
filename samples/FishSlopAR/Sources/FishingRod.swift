import RealityKit
import FrameSpaceHands
import Fishery

/// Rod space runs down the shaft along -Z. The spool and crank share the
/// transverse X axis, so the crank plane follows the player's wrist.
@MainActor final class FishingRod {
    let grip = Entity(), knob = Entity(), lineTarget = Entity()
    private let axle = Entity()
    private let right: V = [1, 0, 0]
    private let cork = HoldableComponent(size: [0.043, 0.043, 0.225], powerGrip: true)
    private let hands = PlayHands(group: CollisionGroup(rawValue: 1 << 8), meets: [])
    private let parked = simd_quatf(angle: 0.31, axis: [1, 0, 0])
    private var activeTarget: Entity?
    private var laserOffset: simd_quatf?
    private var origin = V.zero
    private var crankStart: V?
    private var winding = Crank()
    private var line: [Entity] = []
    private var motion = RodMotion()
    private var wasHeld = false
    var held: Bool { laserOffset != nil || hands.holds(grip) }
    var steer: Float { held ? motion.steering : 0 }
    var twitch: Float { held ? motion.twitch : 0 }
    var tip: V { grip.position + grip.orientation.act([0, 0.015, -1.24]) }

    private func target(_ e: Entity, _ size: V) {
        e.components.set(InputTargetComponent())
        e.components.set(CollisionComponent(shapes: [.generateBox(size: size)]))
        // Lighting the entire rod on press washes out the reel and cork.
        if e === knob { e.components.set(HoverEffectComponent()) }
    }

    func build(_ root: Entity, at rest: V, reel: Reel) {
        root.addChild(grip)
        grip.position = rest
        grip.orientation = parked
        grip.components.set(cork)
        hands.add(to: root)
        target(grip, [0.112, 0.112, 0.255])
        root.addChild(lineTarget)
        target(lineTarget, [0.085, 1, 0.085])
        let brass = [Reel.pine: 0xc98542, .brass: 0xf9b94b, .tide: 0x55ebd8][reel]!
        let graphite = 0x183442
        func tube(_ z: Float, _ length: Float, _ diameter: Float, _ color: Int) {
            let piece = Garden.form(grip, Garden.cylinder, forward * z, [diameter, length, diameter], color)
            piece.orientation = simd_quatf(angle: .pi / 2, axis: right)
        }
        tube(0, 0.23, 0.043, 0xe8ad6e)
        tube(0.124, 0.022, 0.048, graphite)
        for z: Float in [-0.11, -0.098, 0.09, 0.108] { tube(z, 0.005, 0.045, brass) }
        tube(-0.17, 0.115, 0.034, graphite)
        tube(-0.25, 0.058, 0.033, 0xd49151)
        tube(-0.284, 0.012, 0.032, brass)

        // Raised baitcasting spool, side plates, drive shaft and offset handle.
        let hub: V = [0, 0.052, -0.166]
        Garden.form(grip, Garden.cube, [0, 0.019, hub.z], [0.062, 0.028, 0.076], graphite)
        func spindle(_ x: Float, _ width: Float, _ diameter: Float, _ color: Int) {
            let piece = Garden.form(grip, Garden.cylinder, hub + right * x, [diameter, width, diameter], color)
            piece.orientation = simd_quatf(angle: .pi / 2, axis: forward)
        }
        spindle(0, 0.068, 0.065, 0x79cfc9)
        for x: Float in [-0.035, 0.035] {
            spindle(x, 0.011, 0.092, brass)
            spindle(x * 1.2, 0.009, 0.077, graphite)
        }
        spindle(-0.054, 0.024, 0.022, brass)
        grip.addChild(axle)
        axle.position = hub - right * 0.067
        Garden.form(axle, Garden.cube, [0, 0, 0.022], [0.011, 0.016, 0.091], brass)
        Garden.form(axle, Garden.sphere, [0, 0, -0.022], V(repeating: 0.024), graphite)
        axle.addChild(knob)
        knob.position = [-0.029, 0, 0.067]
        target(knob, V(repeating: 0.078))
        Garden.form(knob, Garden.sphere, .zero, [0.061, 0.038, 0.038], 0xffbd35, glow: true)

        let guide = Garden.arc(inner: 0.78, sweep: 2 * .pi)
        var through = hub + up * 0.032
        var from: Float = 0.29
        for (i, z) in [Float(0.52), 0.76, 0.96, 1.12, 1.24].enumerated() {
            let width = 0.017 - Float(i) * 0.0026
            tube(-(from + z) / 2, z - from, width, graphite)
            tube(-z, 0.014, width + 0.004, brass)
            let eye = V(0, width + 0.008, -z)
            let ring = Garden.form(grip, guide, eye, V(repeating: width + 0.004), brass)
            ring.orientation = simd_quatf(angle: .pi / 2, axis: right)
            let thread = Garden.form(grip, Garden.cylinder, .zero, [0.002, 1, 0.002], 0xdffffa, glow: true)
            Garden.span(thread, through, eye)
            through = eye
            from = z
        }
        line = (0..<9).map { _ in
            Garden.form(root, Garden.cylinder, .zero, [0.003, 1, 0.003], 0xe1fff8, glow: true)
        }
    }

    func grab(_ target: Entity, point: V, delta: V, device: V?, rotation: simd_quatf?) {
        guard !hands.holds(grip), activeTarget == nil || activeTarget === target else { return }
        if laserOffset == nil {
            if target === grip && device == nil && hands.pinch(grip, at: point) { return }
            activeTarget = target
            grip.components.remove(HoldableComponent.self)
            origin = grip.position
            laserOffset = rotation.map { $0.inverse * grip.orientation } ?? grip.orientation
        }
        grip.position = device ?? origin + delta
        let turn = rotation ?? simd_quatf(angle: -delta.x * 3, axis: up)
        grip.orientation = turn * laserOffset!
    }

    func wind(at point: V, device: V?) -> Float {
        if crankStart == nil { crankStart = knob.position(relativeTo: grip.parent) - (device ?? point) }
        let hand = (device ?? point) + crankStart!
        let d = grip.convert(position: hand, from: grip.parent) - axle.position
        if (0.023...0.19).contains(hypot(d.y, d.z)) {
            axle.orientation = simd_quatf(angle: atan2(-d.y, d.z), axis: right)
        }
        return winding.turn(x: d.z, y: -d.y)
    }

    func letGo(_ e: Entity) {
        if e === activeTarget {
            activeTarget = nil
            laserOffset = nil
            grip.components.set(cork)
            hands.letGo(grip)
        } else if e === knob {
            winding = Crank()
            crankStart = nil
        }
    }

    func stop() { hands.empty() }

    func update(_ dt: Float, rest: V) -> V? {
        hands.update(Double(dt))
        if held && laserOffset == nil && !hands.tracks(grip) {
            // Freeze during occlusion. A tracking correction is not a cast.
            motion = RodMotion()
            return nil
        }
        if held != wasHeld {
            motion = RodMotion()
            wasHeld = held
        }
        if !held {
            // Holding the crank alone braces the rod where it was released.
            if crankStart == nil {
                let t = min(1, dt * 12)
                grip.position += (rest - grip.position) * t
                grip.orientation = simd_slerp(grip.orientation, parked, t)
            }
            return nil
        }
        return motion.move(dt: dt, grip: grip.position, aim: grip.orientation.act(-forward),
                           top: grip.orientation.act(up))
    }

    func drawLine(to bob: V, slack: Float, pull: Float) {
        let start = tip
        // One continuous target along the paid-out line. The other hand
        // remains free to grab the crank or the catch while the rod is held.
        lineTarget.isEnabled = !held || activeTarget === lineTarget
        if lineTarget.isEnabled { Garden.span(lineTarget, start, bob) }
        var a = start
        for (i, segment) in line.enumerated() {
            let t = Float(i + 1) / Float(line.count)
            let sag = min(slack * 4 * t * (1 - t), max(0, (start.y - 0.17) * (1 - t)))
            let b = start + (bob - start) * t - up * sag + right * (pull * t * (1 - t))
            Garden.span(segment, a, b)
            a = b
        }
    }
}
