// What an app's own numbers and views lay out as: a stack's spacer gives way to what's beside it,
// and a mesh with a vertex that isn't a number keeps its other triangles.
import XCTest
@testable import FTSpaceRuntime
@testable import RealityKit
@testable import SwiftUI

/// As wide as it's offered, up to `most`, as a line of text is.
private final class Line: Node {
    let most: Double
    init(_ most: Double) { self.most = most; super.init() }
    override func measure(_ p: Proposal) -> CGSize { CGSize(width: min(most, p.width ?? most), height: 20) }
}

final class LayoutTests: XCTestCase {
    func testASpacerGivesWayToWhatsBesideIt() {
        MainActor.assumeIsolated {
            let line = Line(250)
            let stack = StackNode(axis: .horizontal, alignment: 0.5, spacing: 0, [line, SpacerNode(axis: .horizontal, minLength: 0)])
            stack.place(CGRect(x: 0, y: 0, width: 300, height: 20))
            XCTAssertEqual(line.frame.width, 250, "the line has all it wants, not half the stack")
            XCTAssertEqual(stack.children[1].frame.width, 50)
        }
    }

    func testAVertexThatIsntANumberClosesItsTriangles() {
        let mesh = MeshResource(positions: [0, 0, 0, 1, 0, 0, 0, 1, 0, .nan, 0, 0], normals: [], uvs: [], indices: [0, 1, 2, 1, 2, 3])
        XCTAssertTrue(mesh.positions.allSatisfy(\.isFinite))
        XCTAssertTrue(mesh.normals.allSatisfy(\.isFinite))
        XCTAssertEqual(mesh.indices, [0, 1, 2, 1, 1, 1])
        XCTAssertEqual(mesh.bounds.max, SIMD3<Float>(1, 1, 0))
    }
}
