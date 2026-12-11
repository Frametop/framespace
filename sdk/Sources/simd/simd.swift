// The part of Apple's simd module that RealityKit apps use: the vector type names, quaternions,
// 4x4 and 3x3 matrices and the functions on them. Swift's own SIMD2/3/4 are the vectors, as they
// are on Apple's platforms. Written from the public documentation.
#if canImport(Glibc)
import Glibc
#endif

public typealias simd_float2 = SIMD2<Float>
public typealias simd_float3 = SIMD3<Float>
public typealias simd_float4 = SIMD4<Float>
public typealias simd_double2 = SIMD2<Double>
public typealias simd_double3 = SIMD3<Double>
public typealias simd_double4 = SIMD4<Double>
public typealias simd_int2 = SIMD2<Int32>
public typealias simd_int3 = SIMD3<Int32>
public typealias simd_int4 = SIMD4<Int32>
public typealias simd_uint2 = SIMD2<UInt32>
public typealias simd_uint3 = SIMD3<UInt32>
public typealias simd_uint4 = SIMD4<UInt32>
public typealias float2 = SIMD2<Float>
public typealias float3 = SIMD3<Float>
public typealias float4 = SIMD4<Float>
public typealias double2 = SIMD2<Double>
public typealias double3 = SIMD3<Double>
public typealias double4 = SIMD4<Double>

// MARK: functions on vectors

@inlinable public func dot<V: SIMD>(_ a: V, _ b: V) -> V.Scalar where V.Scalar: FloatingPoint { (a * b).sum() }
@inlinable public func length<V: SIMD>(_ v: V) -> V.Scalar where V.Scalar: FloatingPoint { dot(v, v).squareRoot() }
@inlinable public func length_squared<V: SIMD>(_ v: V) -> V.Scalar where V.Scalar: FloatingPoint { dot(v, v) }
@inlinable public func distance<V: SIMD>(_ a: V, _ b: V) -> V.Scalar where V.Scalar: FloatingPoint { length(a - b) }
@inlinable public func distance_squared<V: SIMD>(_ a: V, _ b: V) -> V.Scalar where V.Scalar: FloatingPoint { length_squared(a - b) }
@inlinable public func normalize<V: SIMD>(_ v: V) -> V where V.Scalar: FloatingPoint { v / V(repeating: length(v)) }
@inlinable public func cross<T: FloatingPoint & SIMDScalar>(_ a: SIMD3<T>, _ b: SIMD3<T>) -> SIMD3<T> {
    SIMD3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x)
}
@inlinable public func mix<V: SIMD>(_ a: V, _ b: V, t: V.Scalar) -> V where V.Scalar: FloatingPoint { a + (b - a) * V(repeating: t) }
@inlinable public func abs<V: SIMD>(_ v: V) -> V where V.Scalar: FloatingPoint { v.replacing(with: -v, where: v .< 0) }
@inlinable public func min<V: SIMD>(_ a: V, _ b: V) -> V where V.Scalar: Comparable { pointwiseMin(a, b) }
@inlinable public func max<V: SIMD>(_ a: V, _ b: V) -> V where V.Scalar: Comparable { pointwiseMax(a, b) }
@inlinable public func clamp<V: SIMD>(_ v: V, min lo: V, max hi: V) -> V where V.Scalar: Comparable { pointwiseMin(pointwiseMax(v, lo), hi) }
@inlinable public func clamp<V: SIMD>(_ v: V, min lo: V.Scalar, max hi: V.Scalar) -> V where V.Scalar: Comparable {
    clamp(v, min: V(repeating: lo), max: V(repeating: hi))
}
@inlinable public func reduce_add<V: SIMD>(_ v: V) -> V.Scalar where V.Scalar: FloatingPoint { v.sum() }
@inlinable public func reduce_min<V: SIMD>(_ v: V) -> V.Scalar where V.Scalar: Comparable { v.min() }
@inlinable public func reduce_max<V: SIMD>(_ v: V) -> V.Scalar where V.Scalar: Comparable { v.max() }

@inlinable public func simd_dot<V: SIMD>(_ a: V, _ b: V) -> V.Scalar where V.Scalar: FloatingPoint { dot(a, b) }
@inlinable public func simd_length<V: SIMD>(_ v: V) -> V.Scalar where V.Scalar: FloatingPoint { length(v) }
@inlinable public func simd_length_squared<V: SIMD>(_ v: V) -> V.Scalar where V.Scalar: FloatingPoint { length_squared(v) }
@inlinable public func simd_distance<V: SIMD>(_ a: V, _ b: V) -> V.Scalar where V.Scalar: FloatingPoint { distance(a, b) }
@inlinable public func simd_normalize<V: SIMD>(_ v: V) -> V where V.Scalar: FloatingPoint { normalize(v) }
@inlinable public func simd_cross<T: FloatingPoint & SIMDScalar>(_ a: SIMD3<T>, _ b: SIMD3<T>) -> SIMD3<T> { cross(a, b) }
@inlinable public func simd_mix<V: SIMD>(_ a: V, _ b: V, _ t: V) -> V where V.Scalar: FloatingPoint { a + (b - a) * t }
@inlinable public func simd_clamp<V: SIMD>(_ v: V, _ lo: V, _ hi: V) -> V where V.Scalar: Comparable { clamp(v, min: lo, max: hi) }
@inlinable public func simd_abs<V: SIMD>(_ v: V) -> V where V.Scalar: FloatingPoint { abs(v) }
@inlinable public func simd_min<V: SIMD>(_ a: V, _ b: V) -> V where V.Scalar: Comparable { pointwiseMin(a, b) }
@inlinable public func simd_max<V: SIMD>(_ a: V, _ b: V) -> V where V.Scalar: Comparable { pointwiseMax(a, b) }
@inlinable public func simd_make_float3(_ v: SIMD4<Float>) -> SIMD3<Float> { SIMD3(v.x, v.y, v.z) }
@inlinable public func simd_make_float3(_ x: Float, _ y: Float, _ z: Float) -> SIMD3<Float> { SIMD3(x, y, z) }
@inlinable public func simd_make_float4(_ v: SIMD3<Float>, _ w: Float) -> SIMD4<Float> { SIMD4(v.x, v.y, v.z, w) }
@inlinable public func simd_make_float4(_ x: Float, _ y: Float, _ z: Float, _ w: Float) -> SIMD4<Float> { SIMD4(x, y, z, w) }

extension SIMD4 {
    /// The first three lanes.
    @inlinable public var xyz: SIMD3<Scalar> {
        get { SIMD3(x, y, z) }
        set { x = newValue.x; y = newValue.y; z = newValue.z }
    }
}

// MARK: quaternions

/// A single-precision quaternion: `vector` is (ix, iy, iz, r).
public struct simd_quatf: Hashable, Sendable, CustomStringConvertible {
    public var vector: SIMD4<Float>

    @inlinable public init() { vector = SIMD4(0, 0, 0, 1) }
    @inlinable public init(vector: SIMD4<Float>) { self.vector = vector }
    @inlinable public init(ix: Float, iy: Float, iz: Float, r: Float) { vector = SIMD4(ix, iy, iz, r) }
    @inlinable public init(real: Float, imag: SIMD3<Float>) { vector = SIMD4(imag.x, imag.y, imag.z, real) }
    /// A turn of `angle` radians about `axis`, which needn't be of unit length.
    @inlinable public init(angle: Float, axis: SIMD3<Float>) {
        let n = simd.length(axis) > 0 ? normalize(axis) : SIMD3<Float>(0, 1, 0)
        let s = sinf(angle / 2)
        vector = SIMD4(n.x * s, n.y * s, n.z * s, cosf(angle / 2))
    }
    /// The shortest turn that takes direction `from` to direction `to`.
    public init(from: SIMD3<Float>, to: SIMD3<Float>) {
        let a = normalize(from), b = normalize(to)
        let d = dot(a, b)
        if d < -0.999999 {
            var axis = cross(SIMD3<Float>(1, 0, 0), a)
            if simd.length(axis) < 1e-6 { axis = cross(SIMD3<Float>(0, 1, 0), a) }
            self.init(angle: .pi, axis: axis)
        } else {
            let c = cross(a, b)
            self.init(vector: normalize(SIMD4(c.x, c.y, c.z, 1 + d)))
        }
    }
    /// The rotation in the upper left 3x3 of `m`.
    public init(_ m: simd_float4x4) { self.init(simd_float3x3(m)) }
    public init(_ m: simd_float3x3) {
        let c0 = m.columns.0, c1 = m.columns.1, c2 = m.columns.2
        let t = c0.x + c1.y + c2.z
        if t > 0 {
            let s = (t + 1).squareRoot() * 2
            vector = SIMD4((c1.z - c2.y) / s, (c2.x - c0.z) / s, (c0.y - c1.x) / s, s / 4)
        } else if c0.x > c1.y && c0.x > c2.z {
            let s = (1 + c0.x - c1.y - c2.z).squareRoot() * 2
            vector = SIMD4(s / 4, (c1.x + c0.y) / s, (c2.x + c0.z) / s, (c1.z - c2.y) / s)
        } else if c1.y > c2.z {
            let s = (1 + c1.y - c0.x - c2.z).squareRoot() * 2
            vector = SIMD4((c1.x + c0.y) / s, s / 4, (c2.y + c1.z) / s, (c2.x - c0.z) / s)
        } else {
            let s = (1 + c2.z - c0.x - c1.y).squareRoot() * 2
            vector = SIMD4((c2.x + c0.z) / s, (c2.y + c1.z) / s, s / 4, (c0.y - c1.x) / s)
        }
        vector = normalize(vector)
    }

    @inlinable public var real: Float {
        get { vector.w }
        set { vector.w = newValue }
    }
    @inlinable public var imag: SIMD3<Float> {
        get { SIMD3(vector.x, vector.y, vector.z) }
        set { vector = SIMD4(newValue.x, newValue.y, newValue.z, vector.w) }
    }
    public var angle: Float { 2 * atan2f(simd.length(imag), real) }
    public var axis: SIMD3<Float> {
        let l = simd.length(imag)
        return l > 1e-9 ? imag / l : SIMD3(1, 0, 0)
    }
    @inlinable public var length: Float { simd.length(vector) }
    @inlinable public var normalized: simd_quatf { simd_quatf(vector: normalize(vector)) }
    @inlinable public var conjugate: simd_quatf { simd_quatf(vector: SIMD4(-vector.x, -vector.y, -vector.z, vector.w)) }
    @inlinable public var inverse: simd_quatf { simd_quatf(vector: conjugate.vector / dot(vector, vector)) }

    /// `v` turned by this quaternion.
    @inlinable public func act(_ v: SIMD3<Float>) -> SIMD3<Float> {
        let u = imag, s = real
        return 2 * dot(u, v) * u + (s * s - dot(u, u)) * v + 2 * s * cross(u, v)
    }

    @inlinable public static func * (a: simd_quatf, b: simd_quatf) -> simd_quatf {
        simd_quatf(real: a.real * b.real - dot(a.imag, b.imag), imag: a.real * b.imag + b.real * a.imag + cross(a.imag, b.imag))
    }
    @inlinable public static func *= (a: inout simd_quatf, b: simd_quatf) { a = a * b }
    @inlinable public static func * (a: simd_quatf, s: Float) -> simd_quatf { simd_quatf(vector: a.vector * s) }
    @inlinable public static func + (a: simd_quatf, b: simd_quatf) -> simd_quatf { simd_quatf(vector: a.vector + b.vector) }
    @inlinable public static func - (a: simd_quatf, b: simd_quatf) -> simd_quatf { simd_quatf(vector: a.vector - b.vector) }
    @inlinable public static prefix func - (a: simd_quatf) -> simd_quatf { simd_quatf(vector: -a.vector) }

    public var description: String { "simd_quatf(real: \(real), imag: \(imag))" }
}

public typealias quatf = simd_quatf

@inlinable public func simd_quaternion(_ angle: Float, _ axis: SIMD3<Float>) -> simd_quatf { simd_quatf(angle: angle, axis: axis) }
@inlinable public func simd_quaternion(_ ix: Float, _ iy: Float, _ iz: Float, _ r: Float) -> simd_quatf { simd_quatf(ix: ix, iy: iy, iz: iz, r: r) }
@inlinable public func simd_quaternion(_ from: SIMD3<Float>, _ to: SIMD3<Float>) -> simd_quatf { simd_quatf(from: from, to: to) }
@inlinable public func simd_quaternion(_ m: simd_float4x4) -> simd_quatf { simd_quatf(m) }
@inlinable public func simd_act(_ q: simd_quatf, _ v: SIMD3<Float>) -> SIMD3<Float> { q.act(v) }
@inlinable public func simd_mul(_ a: simd_quatf, _ b: simd_quatf) -> simd_quatf { a * b }
@inlinable public func simd_inverse(_ q: simd_quatf) -> simd_quatf { q.inverse }
@inlinable public func simd_normalize(_ q: simd_quatf) -> simd_quatf { q.normalized }
@inlinable public func simd_angle(_ q: simd_quatf) -> Float { q.angle }
@inlinable public func simd_axis(_ q: simd_quatf) -> SIMD3<Float> { q.axis }
@inlinable public func dot(_ a: simd_quatf, _ b: simd_quatf) -> Float { dot(a.vector, b.vector) }
@inlinable public func length(_ q: simd_quatf) -> Float { q.length }
@inlinable public func normalize(_ q: simd_quatf) -> simd_quatf { q.normalized }

/// The spherical blend from `a` to `b`, `t` of the way, the short way round.
public func simd_slerp(_ a: simd_quatf, _ b: simd_quatf, _ t: Float) -> simd_quatf {
    var b = b
    var d = dot(a.vector, b.vector)
    if d < 0 { b = -b; d = -d }
    if d > 0.9995 { return simd_quatf(vector: normalize(a.vector + (b.vector - a.vector) * t)) }
    let theta = acosf(d), s = sinf(theta)
    return simd_quatf(vector: a.vector * (sinf((1 - t) * theta) / s) + b.vector * (sinf(t * theta) / s))
}
public func simd_slerp_longest(_ a: simd_quatf, _ b: simd_quatf, _ t: Float) -> simd_quatf { simd_slerp(a, -b, t) }

// MARK: matrices

/// A 3x3 matrix of columns.
public struct simd_float3x3: Equatable, Sendable {
    public var columns: (SIMD3<Float>, SIMD3<Float>, SIMD3<Float>)

    public init() { columns = (.zero, .zero, .zero) }
    public init(_ c0: SIMD3<Float>, _ c1: SIMD3<Float>, _ c2: SIMD3<Float>) { columns = (c0, c1, c2) }
    public init(columns: (SIMD3<Float>, SIMD3<Float>, SIMD3<Float>)) { self.columns = columns }
    public init(diagonal d: SIMD3<Float>) { columns = (SIMD3(d.x, 0, 0), SIMD3(0, d.y, 0), SIMD3(0, 0, d.z)) }
    public init(_ q: simd_quatf) {
        self.init(q.act(SIMD3(1, 0, 0)), q.act(SIMD3(0, 1, 0)), q.act(SIMD3(0, 0, 1)))
    }
    public init(_ m: simd_float4x4) { columns = (m.columns.0.xyz, m.columns.1.xyz, m.columns.2.xyz) }

    public subscript(column: Int) -> SIMD3<Float> {
        get { [columns.0, columns.1, columns.2][column] }
        set {
            switch column {
            case 0: columns.0 = newValue
            case 1: columns.1 = newValue
            default: columns.2 = newValue
            }
        }
    }
    public subscript(column: Int, row: Int) -> Float {
        get { self[column][row] }
        set { self[column][row] = newValue }
    }
    public var transpose: simd_float3x3 {
        simd_float3x3(SIMD3(columns.0.x, columns.1.x, columns.2.x), SIMD3(columns.0.y, columns.1.y, columns.2.y), SIMD3(columns.0.z, columns.1.z, columns.2.z))
    }
    public var determinant: Float { dot(columns.0, cross(columns.1, columns.2)) }
    public var inverse: simd_float3x3 {
        let a = columns.0, b = columns.1, c = columns.2
        let r0 = cross(b, c), r1 = cross(c, a), r2 = cross(a, b)
        return simd_float3x3(r0, r1, r2).transpose * (1 / dot(a, r0))
    }
    public static func == (a: simd_float3x3, b: simd_float3x3) -> Bool {
        a.columns.0 == b.columns.0 && a.columns.1 == b.columns.1 && a.columns.2 == b.columns.2
    }
    public static func * (m: simd_float3x3, v: SIMD3<Float>) -> SIMD3<Float> { m.columns.0 * v.x + m.columns.1 * v.y + m.columns.2 * v.z }
    public static func * (a: simd_float3x3, b: simd_float3x3) -> simd_float3x3 { simd_float3x3(a * b.columns.0, a * b.columns.1, a * b.columns.2) }
    public static func * (m: simd_float3x3, s: Float) -> simd_float3x3 { simd_float3x3(m.columns.0 * s, m.columns.1 * s, m.columns.2 * s) }
}

/// A 4x4 matrix of columns: a transform's rotation and scale in the first three, its
/// translation in the fourth.
public struct simd_float4x4: Equatable, Sendable, CustomStringConvertible {
    public var columns: (SIMD4<Float>, SIMD4<Float>, SIMD4<Float>, SIMD4<Float>)

    public init() { columns = (.zero, .zero, .zero, .zero) }
    public init(_ c0: SIMD4<Float>, _ c1: SIMD4<Float>, _ c2: SIMD4<Float>, _ c3: SIMD4<Float>) { columns = (c0, c1, c2, c3) }
    public init(columns: (SIMD4<Float>, SIMD4<Float>, SIMD4<Float>, SIMD4<Float>)) { self.columns = columns }
    public init(diagonal d: SIMD4<Float>) {
        columns = (SIMD4(d.x, 0, 0, 0), SIMD4(0, d.y, 0, 0), SIMD4(0, 0, d.z, 0), SIMD4(0, 0, 0, d.w))
    }
    public init(_ q: simd_quatf) {
        let m = simd_float3x3(q)
        self.init(SIMD4(m.columns.0, 0), SIMD4(m.columns.1, 0), SIMD4(m.columns.2, 0), SIMD4(0, 0, 0, 1))
    }
    public init(rows: [SIMD4<Float>]) {
        self.init(SIMD4(rows[0].x, rows[1].x, rows[2].x, rows[3].x), SIMD4(rows[0].y, rows[1].y, rows[2].y, rows[3].y),
                  SIMD4(rows[0].z, rows[1].z, rows[2].z, rows[3].z), SIMD4(rows[0].w, rows[1].w, rows[2].w, rows[3].w))
    }

    public subscript(column: Int) -> SIMD4<Float> {
        get { [columns.0, columns.1, columns.2, columns.3][column] }
        set {
            switch column {
            case 0: columns.0 = newValue
            case 1: columns.1 = newValue
            case 2: columns.2 = newValue
            default: columns.3 = newValue
            }
        }
    }
    public subscript(column: Int, row: Int) -> Float {
        get { self[column][row] }
        set { self[column][row] = newValue }
    }

    public var transpose: simd_float4x4 {
        simd_float4x4(rows: [columns.0, columns.1, columns.2, columns.3])
    }
    public var determinant: Float {
        let m = self
        var d: Float = 0
        for c in 0..<4 {
            var minor = [Float]()
            for cc in 0..<4 where cc != c { for r in 1..<4 { minor.append(m[cc, r]) } }
            let det3 = minor[0] * (minor[4] * minor[8] - minor[5] * minor[7]) - minor[3] * (minor[1] * minor[8] - minor[2] * minor[7])
                + minor[6] * (minor[1] * minor[5] - minor[2] * minor[4])
            d += (c % 2 == 0 ? 1 : -1) * m[c, 0] * det3
        }
        return d
    }
    /// The inverse, by Gauss-Jordan elimination with partial pivoting.
    public var inverse: simd_float4x4 {
        // Each row holds the input and the identity side by side. Work a
        // whole row at once, keeping the same pivots and singular result.
        let (x, y, z, w) = columns
        var a = [
            SIMD8<Float>(x.x, y.x, z.x, w.x, 1, 0, 0, 0),
            SIMD8<Float>(x.y, y.y, z.y, w.y, 0, 1, 0, 0),
            SIMD8<Float>(x.z, y.z, z.z, w.z, 0, 0, 1, 0),
            SIMD8<Float>(x.w, y.w, z.w, w.w, 0, 0, 0, 1),
        ]
        for col in 0..<4 {
            var pivot = col
            for r in col + 1..<4 where Swift.abs(a[r][col]) > Swift.abs(a[pivot][col]) { pivot = r }
            a.swapAt(col, pivot)
            let p = a[col][col]
            if p == 0 { return simd_float4x4() }
            let row = a[col] / p
            a[col] = row
            for r in 0..<4 where r != col {
                let f = a[r][col]
                if f != 0 { a[r] -= f * row }
            }
        }
        return simd_float4x4(rows: [a[0].highHalf, a[1].highHalf, a[2].highHalf, a[3].highHalf])
    }

    public static func == (a: simd_float4x4, b: simd_float4x4) -> Bool {
        a.columns.0 == b.columns.0 && a.columns.1 == b.columns.1 && a.columns.2 == b.columns.2 && a.columns.3 == b.columns.3
    }
    public static func * (m: simd_float4x4, v: SIMD4<Float>) -> SIMD4<Float> {
        m.columns.0 * v.x + m.columns.1 * v.y + m.columns.2 * v.z + m.columns.3 * v.w
    }
    public static func * (a: simd_float4x4, b: simd_float4x4) -> simd_float4x4 {
        simd_float4x4(a * b.columns.0, a * b.columns.1, a * b.columns.2, a * b.columns.3)
    }
    public static func *= (a: inout simd_float4x4, b: simd_float4x4) { a = a * b }
    public static func * (m: simd_float4x4, s: Float) -> simd_float4x4 {
        simd_float4x4(m.columns.0 * s, m.columns.1 * s, m.columns.2 * s, m.columns.3 * s)
    }
    public static func + (a: simd_float4x4, b: simd_float4x4) -> simd_float4x4 {
        simd_float4x4(a.columns.0 + b.columns.0, a.columns.1 + b.columns.1, a.columns.2 + b.columns.2, a.columns.3 + b.columns.3)
    }

    public var description: String { "simd_float4x4([\(columns.0), \(columns.1), \(columns.2), \(columns.3)])" }
}

public typealias float3x3 = simd_float3x3
public typealias float4x4 = simd_float4x4
public let matrix_identity_float3x3 = simd_float3x3(diagonal: SIMD3(1, 1, 1))
public let matrix_identity_float4x4 = simd_float4x4(diagonal: SIMD4(1, 1, 1, 1))

@inlinable public func simd_mul(_ a: simd_float4x4, _ b: simd_float4x4) -> simd_float4x4 { a * b }
@inlinable public func simd_mul(_ m: simd_float4x4, _ v: SIMD4<Float>) -> SIMD4<Float> { m * v }
@inlinable public func matrix_multiply(_ a: simd_float4x4, _ b: simd_float4x4) -> simd_float4x4 { a * b }
@inlinable public func simd_inverse(_ m: simd_float4x4) -> simd_float4x4 { m.inverse }
@inlinable public func simd_transpose(_ m: simd_float4x4) -> simd_float4x4 { m.transpose }
@inlinable public func simd_determinant(_ m: simd_float4x4) -> Float { m.determinant }
@inlinable public func simd_matrix(_ c0: SIMD4<Float>, _ c1: SIMD4<Float>, _ c2: SIMD4<Float>, _ c3: SIMD4<Float>) -> simd_float4x4 {
    simd_float4x4(c0, c1, c2, c3)
}
@inlinable public func simd_matrix4x4(_ q: simd_quatf) -> simd_float4x4 { simd_float4x4(q) }
@inlinable public func simd_matrix3x3(_ q: simd_quatf) -> simd_float3x3 { simd_float3x3(q) }
