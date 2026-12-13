import Foundation

package enum Phase: Equatable {
    case ready, casting, approach, watching, biting, spooked, fighting, tired, lifting, reachable, held, released, escaped
}

package typealias Point = SIMD2<Float>

/// Lake coordinates. One unit spans three metres. The origin is the middle of the water and positive y is toward the player.
package struct Fishery {
    package static let metres: Float = 3
    package private(set) var phase = Phase.ready
    package private(set) var age: Float = 0
    package private(set) var fish: [Fish] = []
    package private(set) var positions: [Point] = []
    package private(set) var target = 0
    package private(set) var splash = Point.zero
    package private(set) var direction: Float = 1
    package private(set) var tension: Float = 0
    package private(set) var fatigue: Float = 0
    package private(set) var remaining: Float = 0
    package private(set) var initial: Float = 0
    package private(set) var tiredTime: Float = 0
    package var hooked: Fish { fish[target] }
    package var progress: Float { initial == 0 ? 0 : 1 - remaining / initial }

    private var interest: Float = 0
    private var swimTime: Float = 0
    private var wary = false
    private var approachStop = Point.zero
    private var start = Point.zero
    private var duration: Float = 0
    private var turnIn: Float = 0
    private var grace: Float = 0
    private var pond: Pond
    private var reel = Reel.pine

    package init(pond: Pond, cautious: Bool? = nil) {
        wary = cautious ?? (Int.random(in: 0..<10) < 3 + pond.level)
        self.pond = pond
        let stock = pond.stock
        for i in [0, 1, 0, 2, 1, 0, 1, 2, 0] {
            fish.append(Fish(species: stock[i], cm: .random(in: stock[i].lengths)))
            positions.append(.zero)
        }
        positions = fish.indices.map { swim($0) }
    }

    private func swim(_ index: Int) -> Point {
        let angle = Float(index) * 2 * .pi / Float(fish.count) + swimTime * 0.33
        let radius = 0.60 + 0.27 * sin(angle * 3 + Float(index) * 2.1)
        return Point(cos(angle) * radius, sin(angle) * (0.28 + radius * 0.4))
    }

    private mutating func enter(_ phase: Phase) {
        self.phase = phase
        age = 0
    }

    /// A forward or downward flick while the handle stays in hand.
    /// The sideways component aims and the stroke length sets the range.
    package mutating func cast(_ stroke: SIMD3<Float>, gear: Creel) {
        let reach = max(-stroke.z, -stroke.y)
        guard phase == .ready, reach >= 0.045 else { return }
        splash = Point(max(-0.78, min(0.78, stroke.x * 5)), max(-0.55, 0.78 - reach * 6))
        let r = hypot(splash.x / 0.88, splash.y / 0.62)
        splash /= max(1, r)
        reel = gear.reel
        let weights = fish.indices.map { i -> Float in
            let delta = positions[i] - splash
            let species = fish[i].species
            let attraction: Float = species.favorite == gear.lure ? 6 : 1
            return attraction / (Float(species.rarity.multiplier) * (0.12 + delta.x * delta.x + delta.y * delta.y))
        }
        var roll = Float.random(in: 0..<weights.reduce(0, +))
        target = weights.indices.first { i in roll -= weights[i]; return roll <= 0 } ?? 0
        initial = hypot(splash.x, 0.76 - splash.y) * Self.metres + Float(hooked.cm) * 0.012
        remaining = initial
        enter(.casting)
    }

    private mutating func turn() {
        direction *= -1
        let level = Float(pond.level)
        turnIn = Float.random(in: 1.45...2.25) - 0.22 * level
        grace = 0.47 - 0.04 * level
    }

    private mutating func fight() {
        enter(.fighting)
        fatigue = 0
        direction = Bool.random() ? 1 : -1
        turn()
        grace = 1.25   // time to move back from the crank
    }

    /// Count movement over the entire inspection, including the final approach.
    /// A round trip of a few centimetres or a quarter turn is enough.
    package mutating func tease(metres: Float) {
        guard phase == .watching || phase == .biting, metres > 0 else { return }
        interest += metres
        if interest > 0.24 { enter(.spooked) }
        else if phase == .watching && interest >= 0.035 {
            start = positions[target]
            enter(.biting)
        }
    }

    package mutating func wind(turns: Float) {
        if phase == .watching || phase == .biting {
            let pull = turns * 0.32
            splash.y = min(0.64, splash.y + pull / Self.metres)
            initial = max(0.5, initial - pull)
            remaining = initial
            tease(metres: pull)
            return
        }
        guard phase == .tired, turns > 0 else { return }
        remaining = max(0, remaining - turns * reel.takeUp)
        if remaining == 0 { enter(.lifting) }
    }

    package mutating func grab() {
        if phase == .reachable { enter(.held) }
    }

    package mutating func release(into creel: inout Creel) {
        guard phase == .held else { return }
        creel.land(hooked)
        enter(.released)
    }

    package mutating func update(_ dt: Float, rod: Float) {
        age += dt
        swimTime += dt
        for i in fish.indices where i != target || phase == .ready || phase == .casting {
            positions[i] = swim(i)
        }
        switch phase {
        case .ready: break
        case .casting:
            if age >= 0.65 {
                start = positions[target]
                let toFish = start - splash
                let distance = hypot(toFish.x, toFish.y)
                // Keep a cautious fish short of the float even on a cast to dead centre.
                let gap = min(0.19, distance * 0.8)
                approachStop = wary ? splash + toFish * (gap / max(distance, 0.001)) : splash
                duration = 0.85 + distance * 1.6
                enter(.approach)
            }
        case .approach:
            let t = min(1, age / duration)
            positions[target] = start + (approachStop - start) * (t * t * (3 - 2 * t))
            if t == 1 {
                if wary { enter(.watching) } else { fight() }
            }
        case .watching:
            if age > 8 { enter(.spooked) }
        case .biting:
            let t = min(1, age / 1.1)
            positions[target] = start + (splash - start) * t
            if t == 1 { fight() }
        case .spooked:
            positions[target] += (swim(target) - positions[target]) * min(1, dt * 3)
            if age >= 1.8 { self = Fishery(pond: pond) }
        case .fighting:
            turnIn -= dt
            grace -= dt
            if turnIn <= 0 { turn() }
            let level = Float(pond.level)
            let speed = 0.32 + 0.08 * level
            let edge = 0.92 * sqrt(max(0.12, 1 - pow(positions[target].y / 0.76, 2)))
            if abs(positions[target].x) >= edge && positions[target].x * direction > 0 { turn() }
            positions[target].x += direction * dt * speed
            if rod * direction > 0.10 {
                tension = max(0, tension - dt * 0.31)
                fatigue += dt / (2.2 + level * 0.48 + Float(hooked.cm) * 0.017)
                if fatigue >= 1 {
                    tiredTime = 4.6 - level * 0.45
                    enter(.tired)
                }
            } else if grace <= 0 {
                tension += dt * (0.18 + 0.06 * level) * (1 - Float(reel.relief) / 100)
                if tension >= 1 { enter(.escaped) }
            }
        case .tired:
            positions[target].y += (splash.y + (0.65 - splash.y) * progress - positions[target].y) * min(1, dt * 6)
            positions[target].x *= max(0, 1 - dt * 0.75)
            if age >= tiredTime { fight() }
        case .lifting:
            if age >= 0.8 { enter(.reachable) }
        case .held, .reachable: break
        case .released, .escaped:
            if age >= 2.2 { self = Fishery(pond: pond) }
        }
    }
}
