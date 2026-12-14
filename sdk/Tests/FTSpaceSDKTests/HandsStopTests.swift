// FrameSpace.handsStopAtThings: an app's word on whether the drawn hands stop at its things
// (FT_HANDS_STOP), said on connecting when it's off and whenever it changes, and not at all to a
// server that doesn't know the word.
import CFTSpace
import XCTest
@testable import FTSpaceRuntime
@testable import SwiftUI

final class HandsStopTests: XCTestCase {
    override func tearDown() {
        MainActor.assumeIsolated { Space.shared.reset() }
    }

    @MainActor private func said(_ sent: [Message]) -> [UInt32] {
        sent.filter { $0.is(FT_HANDS_STOP) }.map { $0.read(ft_hands_stop.self).on }
    }

    func testOnSaysNothingAndChangesAreSaid() {
        MainActor.assumeIsolated {
            let fake = FakeSpace(capabilities: UInt16(FT_CAP_HANDS_STOP))
            XCTAssertEqual(said(fake.take()), [])   // on, the server's default: nothing to say
            FrameSpace.handsStopAtThings = false
            FrameSpace.handsStopAtThings = false    // no change: said once
            FrameSpace.handsStopAtThings = true
            XCTAssertEqual(said(fake.take()), [0, 1])
            XCTAssertTrue(FrameSpace.handsStopAtThings)
        }
    }

    func testOffBeforeConnectingIsSaidOnConnecting() {
        MainActor.assumeIsolated {
            FrameSpace.handsStopAtThings = false
            let fake = FakeSpace(capabilities: UInt16(FT_CAP_HANDS_STOP))
            XCTAssertEqual(said(fake.take()), [0])
        }
    }

    func testAnOlderServerHearsNothing() {
        MainActor.assumeIsolated {
            let fake = FakeSpace(capabilities: 0)
            FrameSpace.handsStopAtThings = false
            XCTAssertEqual(said(fake.take()), [])
        }
    }
}
