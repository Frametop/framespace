import XCTest
@testable import Fishery

final class FisheryTests: XCTestCase {
    func tick(_ game: inout Fishery, _ seconds: Float, match: Bool = false) {
        for _ in 0..<Int(seconds * 100) {
            game.update(0.01, rod: match ? game.direction * 0.05 : 0)
        }
    }

    func cast(wary: Bool) -> Fishery {
        var water = Fishery(pond: .garden, cautious: wary)
        water.cast([0, 0, -0.15], gear: Creel())
        tick(&water, 4)
        return water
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
