import XCTest
@testable import FrameSpaceHands

final class PowerGripTests: XCTestCase {
    func testCurlAndReach() {
        XCTAssertEqual(PowerGrip.shape([0.99, 0.5, 0.7, 0.6], apart: 0.08), .closed)
        XCTAssertEqual(PowerGrip.shape([0.99, 0.99, 0.6, 0.8], apart: 0.08), .uncertain)
        XCTAssertEqual(PowerGrip.shape([1, 1, 1, 1], apart: 0.03), .uncertain)
        XCTAssertEqual(PowerGrip.shape([1, 1, 1, 0.5], apart: 0.09), .open)
        let size = SIMD3<Float>(0.043, 0.043, 0.225)
        XCTAssertTrue(PowerGrip.near([0.05, 0, -0.10], box: size))
        XCTAssertFalse(PowerGrip.near([0.15, 0, 0], box: size))
    }

    func testBriefOpeningAndOcclusionDoNotDropATool() {
        var hold = PowerGrip()
        XCTAssertFalse(hold.release(.open, dt: 0.5))
        XCTAssertFalse(hold.release(.open, dt: 0.07))
        XCTAssertFalse(hold.release(nil, dt: 1.3))
        XCTAssertFalse(hold.release(.uncertain, dt: 1))
        XCTAssertFalse(hold.release(.closed, dt: 0.1))
        for _ in 0..<4 { XCTAssertFalse(hold.release(.open, dt: 0.05)) }
        XCTAssertTrue(hold.release(.open, dt: 0.05))
    }

    func testLossExpiresOnlyAfterOneContinuousGap() {
        var hold = PowerGrip()
        XCTAssertFalse(hold.release(nil, dt: 1.5))
        XCTAssertFalse(hold.release(.closed, dt: 0.02))
        XCTAssertFalse(hold.release(nil, dt: 1.5))
        XCTAssertTrue(hold.release(nil, dt: 0.6))
    }
}
