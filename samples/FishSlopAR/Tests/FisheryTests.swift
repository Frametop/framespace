import XCTest
@testable import Fishery

final class FisheryTests: XCTestCase {
    func tick(_ game: inout Fishery, _ seconds: Float, match: Bool = false) {
        for _ in 0..<Int(seconds * 100) {
            game.update(0.01, rod: match ? game.direction * 0.25 : 0)
        }
    }

    func cast(wary: Bool) -> Fishery {
        var water = Fishery(pond: .garden, cautious: wary)
        water.cast([0, 0, -0.15], gear: Creel())
        tick(&water, 4)
        return water
    }

    func testCastNeedsAFlick() throws {
        var motion = RodMotion()
        for i in 0..<40 {
            let grip = SIMD3<Float>(0, 1, -Float(i) * 0.002)
            XCTAssertNil(motion.move(dt: 0.02, grip: grip, aim: [0, 0, -1], top: [0, 1, 0]))
        }
        // Flick from the wrist with the hand staying in place.
        let flick = try XCTUnwrap(motion.move(dt: 0.02, grip: [0, 1, -0.078],
                                              aim: [0.12, -0.32, -0.94], top: [0, 0.95, -0.32]))
        XCTAssertLessThan(flick.z, -0.07)
        XCTAssertGreaterThan(flick.x, 0)
    }

    func testCastDistanceDependsOnSpeedAfterThePause() {
        func cast(_ speed: Float) -> Fishery {
            var motion = RodMotion()
            var water = Fishery(pond: .garden)
            for step in 0...60 {
                let z = -Float(max(0, step - 35)) * speed * 0.01
                if let flick = motion.move(dt: 0.01, grip: [0, 1, z], aim: [0, 0, -1], top: [0, 1, 0]) {
                    water.cast(flick, gear: Creel())
                    break
                }
            }
            XCTAssertEqual(water.phase, .casting)
            return water
        }
        let gentle = cast(0.45)
        let hard = cast(1.65)
        XCTAssertGreaterThan((gentle.splash.y - hard.splash.y) * Fishery.metres, 1.5)
    }

    func testFightUsesWristInsteadOfHandPosition() {
        for sign: Float in [-1, 1] {
            var motion = RodMotion()
            let grip = SIMD3<Float>(-sign * 0.5, 1, 0)
            _ = motion.move(dt: 0.05, grip: grip, aim: [0, 0, -1], top: [0, 1, 0])
            XCTAssertEqual(motion.steering, 0)
            _ = motion.move(dt: 0.05, grip: grip, aim: [sign * 0.25, 0, -0.97], top: [0, 1, 0])
            XCTAssertGreaterThan(sign * motion.steering, 0.1)
            _ = motion.move(dt: 0.05, grip: grip, aim: [0, 0, -1], top: [sign * 0.25, 0.97, 0])
            XCTAssertGreaterThan(sign * motion.steering, 0.1)
        }
    }

    func testCautiousBite() {
        var water = cast(wary: true)
        XCTAssertEqual(water.phase, .watching)
        var still = water, twitch = water, winding = water
        tick(&still, 9)
        XCTAssertNotEqual(still.phase, .fighting)
        twitch.tease(metres: 0.05)
        tick(&twitch, 1.2)
        XCTAssertEqual(twitch.phase, .fighting)
        winding.wind(turns: 0.25)
        tick(&winding, 1.2)
        XCTAssertEqual(winding.phase, .fighting)
        water.wind(turns: 0.25)
        water.tease(metres: 0.18)
        XCTAssertEqual(water.phase, .spooked)
    }

    func testTensionAndEscape() {
        var water = cast(wary: false)
        XCTAssertEqual(water.phase, .fighting)
        tick(&water, 2)
        let strain = water.tension
        XCTAssertGreaterThan(strain, 0)
        tick(&water, 0.5, match: true)
        XCTAssertLessThan(water.tension, strain)
        for _ in 0..<2000 where water.phase == .fighting { tick(&water, 0.01) }
        XCTAssertEqual(water.phase, .escaped)
    }

    func testLandingAndPayout() throws {
        var water = cast(wary: false)
        var bag = Creel()
        water.wind(turns: 20)
        XCTAssertEqual(water.progress, 0)
        tick(&water, 4, match: true)
        XCTAssertEqual(water.phase, .tired)
        water.wind(turns: 1)
        XCTAssertGreaterThan(water.progress, 0)
        tick(&water, 4)
        XCTAssertEqual(water.phase, .fighting)
        tick(&water, 4, match: true)
        water.wind(turns: 8)
        tick(&water, 1)
        XCTAssertEqual(water.phase, .reachable)
        water.grab()
        XCTAssertEqual(bag.gold, 0)
        water.release(into: &bag)
        water.release(into: &bag)
        XCTAssertEqual(bag.gold, water.hooked.value)
        XCTAssertEqual(bag.records[water.hooked.species.name], water.hooked.cm)
        XCTAssertEqual(try JSONDecoder().decode(Creel.self, from: JSONEncoder().encode(bag)), bag)
    }

    func testPermanentPurchases() {
        var bag = Creel()
        bag.choose(Pond.brook)
        XCTAssertEqual(bag.pond, .garden)
        let koi = Fish(species: Pond.moon.stock[2], cm: 60)
        bag.land(koi)
        bag.land(koi)
        bag.choose(Pond.brook)
        bag.choose(Pond.garden)
        bag.choose(Pond.brook)
        bag.choose(Reel.brass)
        bag.choose(Lure.fly)
        XCTAssertEqual(bag.gold, 480 - 140 - 85 - 45)
        XCTAssertEqual(bag.pond, .brook)
    }

    func testCrankNeedsCircularMotion() {
        for sign: Float in [1, -1] {
            var crank = Crank()
            var turns: Float = 0
            for i in -10...10 { turns += crank.turn(x: Float(i) / 100, y: 0) }
            XCTAssertEqual(turns, 0)
            crank = Crank()
            for i in 0...65 {
                let a = sign * Float(i) * .pi / 32
                turns += crank.turn(x: 0.07 * cos(a), y: 0.07 * sin(a))
            }
            XCTAssertEqual(turns, 1)
        }
    }
}
