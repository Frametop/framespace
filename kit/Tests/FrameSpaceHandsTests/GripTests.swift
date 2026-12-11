// The rules of holding (Grip.swift), on their own: where fingertips are on a thing's box, how
// wide it is between them, and when they've let it go.
import RealityKit
import XCTest
@testable import FrameSpaceHands

final class GripTests: XCTestCase {
    /// A block as Blocks has them, and a book lying flat.
    private let cube = SIMD3<Float>(repeating: 0.045)
    private let book = SIMD3<Float>(0.15, 0.03, 0.21)

    func testAFingertipIsOnASideWhenItsMiddleIsNear() {
        XCTAssertTrue(Grip.on([0.0225, 0, 0], box: cube), "at the side")
        XCTAssertTrue(Grip.on([0.035, 0, 0], box: cube), "its middle 12 mm off it")
        XCTAssertFalse(Grip.on([0.045, 0, 0], box: cube), "22 mm off it")
        XCTAssertTrue(Grip.on([0.015, 0.01, 0], box: cube), "sunk into it")
        XCTAssertFalse(Grip.on([0.002, 0, 0], box: cube), "at its very middle it's on no side")
        XCTAssertTrue(Grip.on([0.03, 0.03, 0], box: cube), "by an edge")
        XCTAssertFalse(Grip.on([0.04, 0.04, 0], box: cube), "too far from the edge, though near each side's plane")
    }

    func testABoxIsMeasuredAlongEachOfItsAxes() {
        XCTAssertTrue(Grip.on([0, 0, 0.11], box: book), "at the book's long end")
        XCTAssertFalse(Grip.on([0, 0.05, 0], box: book), "35 mm over its cover")
        XCTAssertFalse(Grip.on([0, 0, 0.11], box: cube), "where the book's end is, a block isn't")
    }

    func testAThumbAndAFingerHoldFromEitherSide() {
        XCTAssertTrue(Grip.holds(thumb: [-0.025, 0, 0], tip: [0.025, 0, 0], box: cube), "one on each of two sides")
        XCTAssertTrue(Grip.holds(thumb: [-0.025, -0.01, 0], tip: [0.025, 0.012, 0.005], box: cube), "not quite opposite")
        XCTAssertFalse(Grip.holds(thumb: [0.025, -0.01, 0], tip: [0.025, 0.01, 0], box: cube), "both on one side")
        XCTAssertFalse(Grip.holds(thumb: [-0.025, 0, 0], tip: [0, 0.025, 0], box: cube), "round a corner")
        XCTAssertFalse(Grip.holds(thumb: [-0.025, 0, 0], tip: [0.06, 0, 0], box: cube), "the finger not there yet")
        XCTAssertTrue(Grip.holds(thumb: [0.01, -0.02, 0.05], tip: [-0.01, 0.02, 0.05], box: book), "a book by its covers, away from its middle")
        XCTAssertTrue(Grip.holds(thumb: [0, -0.02, 0.1], tip: [0, 0.02, 0.1], box: book), "and by its covers at its end")
        XCTAssertFalse(Grip.holds(thumb: [0, -0.02, 0.08], tip: [0, 0, 0.11], box: book), "a cover and the end aren't two sides that face apart")
        XCTAssertFalse(Grip.holds(thumb: [0.03, 0.02, 0], tip: [-0.03, 0.02, 0.05], box: book), "both on one cover")
    }

    func testAThingIsAsWideAsTheSidesTheyHold() {
        XCTAssertEqual(Grip.width(thumb: [-0.025, 0, 0], tip: [0.025, 0.01, 0], box: cube), 0.045)
        XCTAssertEqual(Grip.width(thumb: [0.01, -0.02, 0.05], tip: [-0.01, 0.02, 0.05], box: book), 0.03, "by its covers")
        XCTAssertEqual(Grip.width(thumb: [0, -0.02, 0], tip: [0, 0.02, 0.08], box: book), 0.03, "by its covers still, the finger farther along it")
        XCTAssertEqual(Grip.width(thumb: [-0.08, 0, 0.02], tip: [0.08, 0.01, 0], box: book), 0.15, "across it")
        XCTAssertEqual(Grip.width(thumb: [0, 0, -0.11], tip: [0.01, 0, 0.11], box: book), 0.21, "end to end")
    }

    func testFingersLetGoOnceTheyOpenPastItsSides() {
        // closed to a centimetre on a block 45 mm wide, as fingers with nothing to stop them do
        XCTAssertFalse(Grip.opened(apart: 0.02, least: 0.01, width: 0.045), "they wander")
        XCTAssertFalse(Grip.opened(apart: 0.04, least: 0.01, width: 0.045), "open, but still within its sides")
        XCTAssertTrue(Grip.opened(apart: 0.05, least: 0.01, width: 0.045), "off its sides")
        // held at its full width
        XCTAssertFalse(Grip.opened(apart: 0.055, least: 0.046, width: 0.045), "off its sides, but hardly farther apart than they were")
        XCTAssertTrue(Grip.opened(apart: 0.061, least: 0.046, width: 0.045))
    }

    func testAPinchBeginsCloserThanItEnds() {
        XCTAssertFalse(Grip.pinches(apart: 0.04, before: false))
        XCTAssertTrue(Grip.pinches(apart: 0.03, before: false))
        XCTAssertTrue(Grip.pinches(apart: 0.04, before: true), "it holds till they're farther apart")
        XCTAssertFalse(Grip.pinches(apart: 0.05, before: true))
    }
}
