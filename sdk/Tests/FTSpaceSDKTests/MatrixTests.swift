import XCTest
import simd

final class MatrixTests: XCTestCase {
    func testInverseWithPivotingAndPerspective() {
        let m = simd_float4x4(rows: [
            [0, -2, 0, 3],
            [1, 0, 0, -5],
            [0, 1, 4, 2],
            [0, 0, 0.25, 1],
        ])
        for product in [m * m.inverse, m.inverse * m] {
            for i in 0..<4 {
                for j in 0..<4 {
                    XCTAssertEqual(product[i, j], i == j ? 1 : 0, accuracy: 1e-5)
                }
            }
        }
    }

    func testSingularMatrixHasZeroInverse() {
        var m = matrix_identity_float4x4
        m.columns.3 = m.columns.0
        XCTAssertEqual(m.inverse, simd_float4x4())
    }
}
