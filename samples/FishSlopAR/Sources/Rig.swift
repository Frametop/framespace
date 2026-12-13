import RealityKit
import Fishery

/// A fixed rest keeps both controls within reach when switching hands.
@MainActor final class Rig {
    let root = Entity(), sign = Entity()
    private let head = AnchorEntity(.head, trackingMode: .once)
    private let rest = Entity(), cork = Entity(), axle = Entity(), knob = Entity(), catchBox = Entity()
    private var shaft = Entity(), line = Entity(), float = Entity(), ripple = Entity()
    private var school: [(body: Entity, tail: Entity)] = []
    private var water = Fishery(pond: .garden)
    private var shadows: [Entity] = []
    private var crank = Crank()
    private var stroke = V.zero, previous = V.zero, hand = V.zero, released = V.zero
    private var angle: Float = 0, time: Float = 0
    private var castStart = V.zero
    private var castArmed = false
    private var lastPhase = Phase.ready
    private var lastDirection: Float = 0
    private let grip: V = [0.09, 0, 0]
    private let hub: V = [-0.102, -0.015, 0.025]
    private let radius: Float = 0.069

    private func target(_ e: Entity, _ parent: Entity, _ size: V) {
        parent.addChild(e)
        e.components.set(InputTargetComponent())
        e.components.set(CollisionComponent(shapes: [.generateBox(size: size)]))
        e.components.set(HoverEffectComponent())
    }

    func prepare(_ game: Game) {
        water = Fishery(pond: game.gear.pond)
        root.addChild(head)
        root.addChild(rest)
        root.addChild(sign)
        rest.position = [0, 1.15, -0.43]
        sign.orientation = simd_quatf(angle: -0.48, axis: [1, 0, 0])
        Garden.plant(root, game.gear.pond)
        school = water.fish.map { Garden.fish(root, $0) }
        shadows = school.map { _ in
            Garden.form(root, Garden.cylinder, .zero, .one, 0x062946, glow: true, alpha: 0.5)
        }
        target(cork, rest, [0.095, 0.145, 0.108])
        Garden.form(cork, Garden.cylinder, .zero, [0.042, 0.15, 0.042], 0xe9ab66)
        for y: Float in [-0.068, 0.068] {
            Garden.form(cork, Garden.cylinder, up * y, [0.047, 0.016, 0.047], 0x253c44)
        }
        shaft = Garden.form(rest, Garden.cylinder, .zero, [0.014, 1, 0.014], 0x1e5262)
        line = Garden.form(root, Garden.cylinder, .zero, [0.003, 1, 0.003], 0xe1fff8, glow: true)
        float = Garden.form(root, Garden.sphere, .zero, V(repeating: 0.059), game.gear.lure.color, glow: true)
        Garden.form(float, Garden.sphere, up * 0.32, [0.81, 0.68, 0.81], 0xfffae6)
        Garden.form(float, Garden.cylinder, up * 0.84, [0.14, 0.66, 0.14], 0xff492a)
        ripple = Garden.form(root, Garden.arc(inner: 0.96, sweep: .pi * 2), .zero, .one, 0xaaffee, glow: true)
        rest.addChild(axle)
        axle.position = hub
        let rim = [Reel.pine: 0xbc7745, .brass: 0xf9b94b, .tide: 0x55ebd8][game.gear.reel]!
        let housing = Garden.form(rest, Garden.cylinder, hub - forward * 0.026, [0.086, 0.046, 0.086], 0x194555)
        housing.orientation = simd_quatf(angle: .pi / 2, axis: [1, 0, 0])
        for z: Float in [-0.05, 0] {
            Garden.form(rest, Garden.cylinder, hub + forward * z, [0.094, 0.008, 0.094], rim).orientation = housing.orientation
        }
        Garden.form(rest, Garden.cylinder, hub + forward * 0.005, [0.078, 0.005, 0.078], 0x18384f).orientation = housing.orientation
        Garden.form(axle, Garden.sphere, forward * 0.012, V(repeating: 0.026), rim)
        Garden.form(rest, Garden.cube, [0, -0.016, -0.023], [0.195, 0.021, 0.022], 0x34586a)
        Garden.form(axle, Garden.cube, [radius / 2, 0, 0.01], [radius, 0.016, 0.014], 0xfab841)
        target(knob, axle, V(repeating: 0.082))
        knob.position = [radius, 0, 0.035]
        Garden.form(knob, Garden.sphere, .zero, [0.046, 0.046, 0.053], 0xffbd35, glow: true)
        target(catchBox, root, [0.32, 0.16, 0.15])
        catchBox.isEnabled = false
        game.describe(water)
    }

    func drag(_ e: Entity, delta: V, point: V) {
        if e === cork {
            if water.phase == .ready { castArmed = true }
            if length(delta - previous) > 0.006 {
                water.tease(metres: length(delta - previous))
                previous = delta
            }
            stroke = delta
        } else if e === knob {
            let d = point - rest.position - hub
            water.wind(turns: crank.turn(x: d.x, y: d.y))
            if hypot(d.x, d.y) > 0.023 { angle = atan2(d.y, d.x) }
        } else if e === catchBox {
            water.grab()
            hand = point
        }
    }

    func end(_ e: Entity, _ game: Game) {
        if e === cork {
            if castArmed {
                castStart = float.position
                water.cast(stroke, gear: game.gear)
            }
            castArmed = false
            stroke = .zero
            previous = .zero
        } else if e === knob {
            crank = Crank()
        } else if e === catchBox && water.phase == .held {
            released = hand
            water.release(into: &game.gear)
        }
    }

    private func location(_ p: Point) -> V { Garden.center + V(p.x, 0.104, p.y) }

    func step(_ seconds: Float, _ game: Game) {
        let dt = min(seconds, 0.08)
        time += dt
        if head.isAnchored && head.position.y > 0.6 {
            rest.position.y = max(0.48, head.position.y - 0.43)
        }
        sign.position = [0, max(0.39, rest.position.y - 0.4), -1.27]
        water.update(dt, rod: stroke.x)
        if water.phase != lastPhase {
            lastDirection = 0
            lastPhase = water.phase
            print("FishSlop AR: \(water.phase)")
        }
        if water.phase == .fighting && water.direction != lastDirection {
            lastDirection = water.direction
            print(water.direction < 0 ? "FishSlop AR: left" : "FishSlop AR: right")
        }
        game.describe(water)
        let lateral = max(-0.125, min(0.125, stroke.x))
        let drop = max(-0.10, min(0.10, min(stroke.y, stroke.z)))
        cork.position = grip + V(lateral * 0.65, drop, 0)
        let tip = grip + V(lateral * 3.6, 0.185 + drop * 2, -0.79)
        Garden.span(shaft, cork.position + up * 0.061, tip)
        axle.orientation = simd_quatf(angle: angle, axis: forward)
        let end = rest.position + tip
        let landing = rest.position + V(0, 0.155, 0.068)
        let index = water.target
        for i in school.indices {
            let (body, tail) = school[i]
            let old = body.position
            var p = location(water.positions[i])
            var size = min(0.36, Float(water.fish[i].cm) / 100)
            var inWater = true
            if i == index {
                switch water.phase {
                case .lifting, .reachable, .held, .released:
                    let t = min(1, water.age / 0.8)
                    let s = t * t * (3 - 2 * t)
                    inWater = false
                    size = Float(water.hooked.cm) / 100
                    body.orientation = simd_quatf(angle: 0, axis: up)
                    switch water.phase {
                    case .lifting: p += (landing - p) * s
                    case .reachable: p = landing
                    case .held: p = hand
                    default: p = released + (p - released) * s + up * (0.7 * s * (1 - s))
                    }
                default: break
                }
                catchBox.isEnabled = water.phase == .reachable || water.phase == .held
                catchBox.position = p
            }
            let movement = p - old
            if inWater && hypot(movement.x, movement.z) > 0.0001 {
                let facing = simd_quatf(angle: atan2(-movement.z, movement.x), axis: up)
                body.orientation = simd_slerp(body.orientation, facing, min(1, dt * 12))
            }
            let shadow = shadows[i]
            shadow.isEnabled = p.y < 0.23
            shadow.position = [p.x + 0.02, 0.045, p.z + 0.018]
            shadow.orientation = body.orientation
            shadow.scale = [size * 0.85, 0.001, size * 0.34]
            body.position = p
            body.scale = V(repeating: size)
            tail.orientation = simd_quatf(angle: sin(time * 9 + Float(i)) * 0.52, axis: up)
        }
        var bob = location(water.splash) + up * 0.056
        switch water.phase {
        case .ready, .escaped, .spooked, .released, .held: bob = end - up * 0.27
        case .casting:
            let t = water.age / 0.65
            bob = castStart + (bob - castStart) * t + up * (1.7 * t * (1 - t))
        case .approach, .watching, .biting:
            bob += V(lateral, 0.008 * sin(time * 5) - drop * 0.4, 0)
        default: bob = school[index].body.position + up * 0.048
        }
        float.position = bob
        Garden.span(line, end, bob)
        ripple.isEnabled = bob.y < 0.25
        ripple.position = [bob.x, 0.161, bob.z]
        ripple.scale = V(repeating: 0.055 + 0.12 * time.truncatingRemainder(dividingBy: 1))
    }
}
