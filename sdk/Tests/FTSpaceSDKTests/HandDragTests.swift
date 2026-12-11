// Drags with a hand: what starts one, what it's on, and how fast it goes.
import XCTest
@testable import RealityKit
@testable import SwiftUI

final class HandDragTests: XCTestCase {
    @MainActor private func started(by source: _GestureEvent.Source, _ g: some Gesture) -> Bool {
        var e = _GestureEvent(kind: .began, entity: nil, location3D: .zero, startLocation3D: .zero)
        e.source = source
        return _AnyGesture(g._recognizer()).handle(e)
    }

    func testAPinchOnlyDragLeavesPokesAlone() {
        MainActor.assumeIsolated {
            let any = DragGesture().onChanged { _ in }, pinch = DragGesture().handActivationBehavior(.pinch).onChanged { _ in }
            for source in [_GestureEvent.Source.ray, .touch, .pinch] {
                XCTAssertTrue(started(by: source, any))
                XCTAssertEqual(started(by: source, pinch), source != .touch)
            }
        }
    }

    func testAnEntityTakesTheInputItAllows() {
        MainActor.assumeIsolated {
            let host = RealityHost(window: nil)
            let parent = Entity(), child = Entity()
            parent.addChild(child)
            XCTAssertTrue(host.takes(child, direct: true))
            parent.components.set(InputTargetComponent(allowedInputTypes: .indirect))
            XCTAssertFalse(host.takes(child, direct: true))
            XCTAssertTrue(host.takes(child, direct: false))
        }
    }

    func testHowFastADragGoes() {
        var pace = DragPace()
        let ms: UInt64 = 1_000_000
        XCTAssertEqual(pace.at(.zero, time: 0), .zero)
        var v = Vector3D.zero
        for k in 1...20 { v = pace.at(Point3D(x: Double(k) * 10, y: 0, z: Double(k) * -5), time: UInt64(k) * 16 * ms) }
        XCTAssertEqual(v.x, 625, accuracy: 0.1, "10 points each 16 ms")
        XCTAssertEqual(v.z, -312.5, accuracy: 0.1)
        v = pace.at(Point3D(x: 200, y: 0, z: -100), time: 1000 * ms)
        XCTAssertEqual(v, .zero, "it had stopped")
        var value = DragGesture.Value(time: Date(), location: .zero, startLocation: .zero, location3D: Point3D(x: 10, y: 0, z: 0), startLocation3D: .zero)
        value.velocity3D = Vector3D(x: 100, y: -40, z: 0)
        XCTAssertEqual(value.velocity, CGSize(width: 100, height: -40))
        XCTAssertEqual(value.predictedEndLocation3D.x, 35, accuracy: 1e-9)
    }
}
