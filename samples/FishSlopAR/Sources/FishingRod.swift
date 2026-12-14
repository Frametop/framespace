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
    private var lastLine: (V, V, Float, Float, Bool)?
    private var motion = RodMotion()
    private var wasHeld = false
    var held: Bool { laserOffset != nil || hands.holds(grip) }
    var steer: Float { held ? motion.steering : 0 }
    var twitch: Float { held ? motion.twitch : 0 }
    var tip: V { grip.position + grip.orientation.act([0, 0.015, -1.24]) }

    private static let rodMesh: MeshResource = {
        let right: V = [1, 0, 0]
        let rotX = simd_quatf(angle: .pi / 2, axis: right)
        let rotZ = simd_quatf(angle: .pi / 2, axis: forward)
        var corkMesh = GardenMesh(), foreMesh = GardenMesh(), graphite = GardenMesh()
        var brass = GardenMesh(), spool = GardenMesh(), thread = GardenMesh()
        func tube(_ target: inout GardenMesh, _ z: Float, _ length: Float, _ diameter: Float, sides: Int = 10) {
            target.cylinder(forward * z, [diameter, length, diameter], rotX, sides: sides)
        }
        tube(&corkMesh, 0, 0.23, 0.043, sides: 12)
        tube(&graphite, 0.124, 0.022, 0.048, sides: 12)
        for z: Float in [-0.11, -0.098, 0.09, 0.108] { tube(&brass, z, 0.005, 0.045, sides: 12) }
        tube(&graphite, -0.17, 0.115, 0.034, sides: 10)
        tube(&foreMesh, -0.25, 0.058, 0.033, sides: 10)
        tube(&brass, -0.284, 0.012, 0.032, sides: 10)

        // Raised baitcasting spool, side plates, drive shaft and offset handle.
        let hub: V = [0, 0.052, -0.166]
        graphite.box([0, 0.019, hub.z], [0.062, 0.028, 0.076])
        func spindle(_ target: inout GardenMesh, _ x: Float, _ width: Float, _ diameter: Float, sides: Int = 12) {
            target.cylinder(hub + right * x, [diameter, width, diameter], rotZ, sides: sides)
        }
        spindle(&spool, 0, 0.068, 0.065, sides: 12)
        for x: Float in [-0.035, 0.035] {
            spindle(&brass, x, 0.011, 0.092, sides: 14)
            spindle(&graphite, x * 1.2, 0.009, 0.077, sides: 14)
        }
        spindle(&brass, -0.054, 0.024, 0.022, sides: 10)

        var through = hub + up * 0.032
        var from: Float = 0.29
        for (i, z) in [Float(0.52), 0.76, 0.96, 1.12, 1.24].enumerated() {
            let width = 0.017 - Float(i) * 0.0026
            tube(&graphite, -(from + z) / 2, z - from, width, sides: 8)
            tube(&brass, -z, 0.014, width + 0.004, sides: 8)
            let eye = V(0, width + 0.008, -z)
            brass.arc(eye, inner: 0.78, sweep: 2 * .pi, V(repeating: width + 0.004), rotX, segments: 12)
            thread.span(through, eye, diameter: 0.002, sides: 6, capped: false)
            through = eye
            from = z
        }
        return GardenMesh.combine([corkMesh, foreMesh, graphite, brass, spool, thread])
    }()

    private static let axleMesh: MeshResource = {
        var arm = GardenMesh(), counter = GardenMesh()
        arm.box([0, 0, 0.022], [0.011, 0.016, 0.091])
        counter.oval([0, 0, -0.022], V(repeating: 0.024), sides: 8)
        return GardenMesh.combine([arm, counter])
    }()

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
        let brassColor = [Reel.pine: 0xc98542, .brass: 0xf9b94b, .tide: 0x55ebd8][reel]!
        let graphiteColor = 0x183442
        let brassMat = Garden.material(brassColor)
        let graphiteMat = Garden.material(graphiteColor)
        let rodModel = ModelEntity(mesh: Self.rodMesh,
                                   materials: [Garden.material(0xe8ad6e), Garden.material(0xd49151),
                                               graphiteMat, brassMat, Garden.material(0x79cfc9),
                                               Garden.material(0xdffffa, glow: true)])
        grip.addChild(rodModel)

        let hub: V = [0, 0.052, -0.166]
        grip.addChild(axle)
        axle.position = hub - right * 0.067
        axle.addChild(ModelEntity(mesh: Self.axleMesh, materials: [brassMat, graphiteMat]))
        axle.addChild(knob)
        knob.position = [-0.029, 0, 0.067]
        target(knob, V(repeating: 0.078))
        Garden.form(knob, Garden.knobMesh, .zero, .one, 0xffbd35, glow: true)

        let lineMat = Garden.material(0xe1fff8, glow: true)
        line = (0..<9).map { _ in
            let seg = ModelEntity(mesh: Garden.lineTube, materials: [lineMat])
            root.addChild(seg)
            return seg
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
                let d = rest - grip.position
                if length_squared(d) > 1e-7 {
                    let t = min(1, dt * 12)
                    grip.position = length_squared(d) < 1e-6 ? rest : grip.position + d * t
                } else if grip.position != rest {
                    grip.position = rest
                }
                let align = abs(simd_dot(grip.orientation.vector, parked.vector))
                if align < 0.999999 {
                    let t = min(1, dt * 12)
                    grip.orientation = align > 0.99999 ? parked : simd_slerp(grip.orientation, parked, t)
                } else if grip.orientation != parked {
                    grip.orientation = parked
                }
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
        let targetOn = !held || activeTarget === lineTarget
        lineTarget.isEnabled = targetOn
        if let last = lastLine, last.0 == start && last.1 == bob && last.2 == slack && last.3 == pull && last.4 == targetOn {
            return
        }
        lastLine = (start, bob, slack, pull, targetOn)
        if targetOn { Garden.span(lineTarget, start, bob) }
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
