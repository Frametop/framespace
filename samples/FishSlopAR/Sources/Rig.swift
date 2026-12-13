import RealityKit
import Fishery

/// The lake stays on the floor. Only the idle rod and landed catch follow seated height.
@MainActor final class Rig {
    let root = Entity()
    private let head = AnchorEntity(.head, trackingMode: .once)
    private let rod = FishingRod(), catchBox = Entity()
    private var rest: V = [0.09, 1.15, -0.43]
    private var float = Entity(), ripple = Entity(), foam = Entity()
    private var spray: [Entity] = []
    private var headings: [simd_quatf] = []
    private var school: [(body: Entity, tail: Entity)] = []
    private var water = Fishery(pond: .garden)
    private var shadows: [Entity] = []
    private var hand = V.zero, released = V.zero
    private var catchOffset: V?
    private var time: Float = 0
    private var castStart = V.zero, lureOffset = V.zero, previousTip = V.zero
    private var held = false, wound = false
    private var lastSlap = -1
    private var strainDelay: Float = 0
    private var lastPhase = Phase.ready
    private var lastDirection: Float = 0

    func prepare(_ game: Game) {
        water = Fishery(pond: game.gear.pond)
        root.addChild(head)
        rod.build(root, at: rest, reel: game.gear.reel)
        Garden.plant(root, game.gear.pond)
        school = water.fish.map { Garden.fish(root, $0) }
        shadows = school.map { _ in
            Garden.form(root, Garden.cylinder, .zero, .one, 0x062946, glow: true, alpha: 0.5)
        }
        headings = school.map { _ in simd_quatf(angle: 0, axis: up) }
        foam = Garden.form(root, Garden.arc(inner: 0.84, sweep: 2 * .pi), .zero, .one, 0xf6ffff, glow: true)
        spray = (0..<12).map { i in
            Garden.form(root, Garden.sphere, .zero, [0.047, 0.093, 0.047],
                        i % 2 == 0 ? 0xdfffff : 0x5be8ff, glow: true)
        }
        float = Garden.form(root, Garden.sphere, .zero, V(repeating: 0.059), game.gear.lure.color, glow: true)
        Garden.form(float, Garden.sphere, up * 0.32, [0.81, 0.68, 0.81], 0xfffae6)
        Garden.form(float, Garden.cylinder, up * 0.84, [0.14, 0.66, 0.14], 0xff492a)
        ripple = Garden.form(root, Garden.arc(inner: 0.96, sweep: .pi * 2), .zero, .one, 0xaaffee, glow: true)
        root.addChild(catchBox)
        catchBox.components.set(InputTargetComponent())
        catchBox.components.set(CollisionComponent(shapes: [.generateBox(size: [0.32, 0.16, 0.15])]))
        catchBox.components.set(HoverEffectComponent())
        catchBox.isEnabled = false
    }

    func stop() { rod.stop() }

    func drag(_ e: Entity, delta: V, point: V, device: V?, rotation: simd_quatf?) {
        if e === rod.grip || e === rod.lineTarget {
            rod.grab(e, point: point, delta: delta, device: device, rotation: rotation)
        } else if e === rod.knob {
            let turns = rod.wind(at: point, device: device)
            if turns > 0 { wound = true }
            water.wind(turns: turns)
        } else if e === catchBox {
            water.grab()
            if catchOffset == nil { catchOffset = catchBox.position - (device ?? point) }
            hand = (device ?? point) + catchOffset!
        }
    }

    func end(_ e: Entity, _ game: Game) {
        rod.letGo(e)
        if e === catchBox && water.phase == .held {
            released = hand
            catchOffset = nil
            water.release(into: &game.gear)
        }
    }

    private func location(_ p: Point) -> V {
        Garden.center + V(p.x * Fishery.metres, 0.104, p.y * Fishery.metres)
    }

    func step(_ seconds: Float, _ game: Game) {
        let dt = min(seconds, 0.08)
        time += dt
        if head.isAnchored && head.position.y > 0.6 {
            rest.y = max(0.48, head.position.y - 0.43)
        }
        if let flick = rod.update(dt, rest: rest), water.phase == .ready {
            castStart = rod.tip - up * 0.27
            water.cast(flick, gear: game.gear)
        }
        lureOffset *= max(0, 1 - dt * 6)
        if rod.held && (water.phase == .watching || water.phase == .biting) {
            water.tease(metres: rod.twitch)
            let shift = rod.tip - previousTip
            if length(shift) < 0.3 { lureOffset += shift * 0.26 }
        }
        previousTip = rod.tip
        water.update(dt, rod: rod.steer)
        let sound = game.audio
        if rod.held && !held { sound.play(.grip) }
        held = rod.held
        if wound { sound.play(.crank, pan: -0.16); wound = false }
        sound.duck(water.phase == .fighting || water.phase == .tired, dt: dt)
        if water.phase != lastPhase {
            sound.change(to: water.phase, from: lastPhase, water: water)
            lastSlap = -1
            strainDelay = 0
            lastDirection = 0
            lastPhase = water.phase
            if water.phase == .held || water.phase == .released {
                let fish = water.hooked
                game.catchInfo = "\(fish.species.name) · \(fish.cm) cm · \(fish.species.rarity.rawValue) · \(fish.value) gold"
            } else if game.catchInfo != nil {
                game.catchInfo = nil
            }
            print("FishSlop AR: \(water.phase)")
        }
        if water.phase == .fighting && water.direction != lastDirection {
            lastDirection = water.direction
            sound.play(.dart, pan: water.direction * 0.77)
            print(water.direction < 0 ? "FishSlop AR: left" : "FishSlop AR: right")
        }
        strainDelay -= dt
        if water.phase == .fighting && water.tension > 0.6 && strainDelay <= 0 {
            sound.play(.strain, gain: water.tension)
            strainDelay = 1.32 - 0.86 * water.tension
        }
        let landing = rest + V(-0.09, 0.155, 0.068)
        let tired = water.phase == .tired
        let cycle = water.age * 2.2
        let beat = cycle.truncatingRemainder(dividingBy: 1)
        if tired && Int(cycle) != lastSlap {
            lastSlap = Int(cycle)
            sound.play(lastSlap.isMultiple(of: 2) ? .slap : .flick, pan: water.positions[water.target].x)
        }
        let flop: Float = tired ? min(1, water.age * 6, max(0, water.tiredTime - water.age) * 6) : 0
        let index = water.target
        for i in school.indices {
            let (body, tail) = school[i]
            let old = body.position
            var p = location(water.positions[i])
            var size = min(0.52, max(0.22, Float(water.fish[i].cm) / 78))
            var inWater = true
            if i == index {
                switch water.phase {
                case .lifting, .reachable, .held, .released:
                    let t = min(1, water.age / 0.8)
                    let s = t * t * (3 - 2 * t)
                    inWater = false
                    size = Float(water.hooked.cm) / 100
                    headings[i] = simd_quatf(angle: 0, axis: up)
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
            if i == index && water.phase == .fighting {
                // The hooked fish gives a little when the line pulls sideways.
                p.x += rod.steer * 0.11
            }
            let movement = p - old
            if inWater && hypot(movement.x, movement.z) > 0.0001 {
                let facing = simd_quatf(angle: atan2(-movement.z, movement.x), axis: up)
                headings[i] = simd_slerp(headings[i], facing, min(1, dt * 12))
            }
            let roll = i == index ? flop : 0
            let slap = sin(beat * 2 * .pi) * roll
            p.y += roll * (0.05 + 0.15 * sin(beat * .pi))
            let side = simd_quatf(angle: 1.25 * roll + 0.51 * slap, axis: [1, 0, 0])
            let arch = simd_quatf(angle: 0.44 * slap, axis: forward)
            body.orientation = headings[i] * arch * side
            let shadow = shadows[i]
            shadow.isEnabled = p.y < 0.23
            shadow.position = [p.x + 0.02, 0.045, p.z + 0.018]
            shadow.orientation = headings[i]
            shadow.scale = [size * 0.85, 0.001, size * 0.34]
            body.position = p
            body.scale = V(repeating: size)
            tail.orientation = simd_quatf(angle: sin(time * 9 + Float(i)) * 0.52 * (1 - roll) + slap * 0.97, axis: up)
        }
        var bob = location(water.splash) + up * 0.056
        switch water.phase {
        case .ready, .escaped, .spooked, .released, .held: bob = rod.tip - up * 0.27
        case .casting:
            let t = water.age / 0.65
            bob = castStart + (bob - castStart) * t + up * (1.7 * t * (1 - t))
        case .approach, .watching, .biting:
            bob += lureOffset + up * (0.008 * sin(time * 5))
        default: bob = school[index].body.position + up * 0.048
        }
        float.position = bob
        let slack: Float = water.phase == .casting ? 0.19 : (water.phase == .fighting ? 0.018 : 0.065)
        rod.drawLine(to: bob, slack: slack, pull: water.phase == .fighting ? rod.steer * 0.32 : 0)
        splash(at: bob, tired: tired, beat: beat)
    }

    private func splash(at bob: V, tired: Bool, beat: Float) {
        let impact = water.phase == .approach && water.age < 0.45
        let pulse = tired ? beat : water.age / 0.45
        let active = tired || impact
        let strength: Float = tired ? 1 : 0.65
        // A second, lower fan follows each tail slap. Staggering the drops
        // keeps the splash readable from the far shore between impacts.
        for (i, drop) in spray.enumerated() {
            let delay: Float = i % 2 == 0 ? 0 : 0.22
            drop.isEnabled = active && pulse >= delay
            guard drop.isEnabled else { continue }
            let t = (pulse - delay) / (1 - delay)
            let a = Float(i) * 2.4
            let radius = (0.09 + t * 0.33) * strength
            let height = (1.0 + Float(i % 3) * 0.30 - delay) * t * (1 - t) * strength
            let outward = V(cos(a), 0, sin(a))
            drop.position = V(bob.x, 0.14 + height, bob.z) + outward * radius
            drop.orientation = simd_quatf(from: up, to: normalize(outward * 0.38 + up * (1 - 2 * t)))
        }
        foam.isEnabled = active
        foam.position = [bob.x, 0.165, bob.z]
        foam.scale = V(repeating: (0.12 + pulse * 0.24) * strength)
        ripple.isEnabled = active || bob.y < 0.25
        ripple.position = [bob.x, 0.161, bob.z]
        let radius = active ? (0.28 + pulse * 0.30) * strength : 0.055 + 0.12 * time.truncatingRemainder(dividingBy: 1)
        ripple.scale = V(repeating: radius)
    }
}
