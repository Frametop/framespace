// The 3D geometry types visionOS's SwiftUI takes from the Spatial module (Point3D, Vector3D,
// Size3D, Rect3D), and Angle. In SwiftUI's 3D space x runs right, y down and z towards the
// viewer, in points; a point is a millimetre in the shared space.
@_exported import Foundation
import simd

/// Points a metre in the shared space: a point is a millimetre, about as visionOS has it at a
/// window's usual distance.
package let pointsPerMeter: Double = 1000

/// The position and orientation of a spatial input device.
public struct Pose3D: Hashable, Sendable {
    public var position: Point3D
    public var rotation: Rotation3D
    public init(position: Point3D, rotation: Rotation3D) {
        self.position = position
        self.rotation = rotation
    }
}

public struct Point3D: Hashable, Sendable, CustomStringConvertible {
    public var x: Double, y: Double, z: Double
    public static let zero = Point3D()
    public init() { x = 0; y = 0; z = 0 }
    public init(x: Double = 0, y: Double = 0, z: Double = 0) { self.x = x; self.y = y; self.z = z }
    public init<T: BinaryFloatingPoint>(x: T, y: T, z: T) { self.init(x: Double(x), y: Double(y), z: Double(z)) }
    public init(_ v: SIMD3<Double>) { self.init(x: v.x, y: v.y, z: v.z) }
    public init(_ v: SIMD3<Float>) { self.init(x: Double(v.x), y: Double(v.y), z: Double(v.z)) }
    public init(_ v: Vector3D) { self.init(x: v.x, y: v.y, z: v.z) }
    public var vector: SIMD3<Double> {
        get { SIMD3(x, y, z) }
        set { x = newValue.x; y = newValue.y; z = newValue.z }
    }
    public static func + (a: Point3D, b: Vector3D) -> Point3D { Point3D(a.vector + b.vector) }
    public static func - (a: Point3D, b: Vector3D) -> Point3D { Point3D(a.vector - b.vector) }
    public static func - (a: Point3D, b: Point3D) -> Vector3D { Vector3D(a.vector - b.vector) }
    public var description: String { "(\(x), \(y), \(z))" }
}

public struct Vector3D: Hashable, Sendable, CustomStringConvertible {
    public var x: Double, y: Double, z: Double
    public static let zero = Vector3D()
    public static let up = Vector3D(x: 0, y: 1, z: 0)
    public static let down = Vector3D(x: 0, y: -1, z: 0)
    public static let forward = Vector3D(x: 0, y: 0, z: 1)
    public static let right = Vector3D(x: 1, y: 0, z: 0)
    public init() { x = 0; y = 0; z = 0 }
    public init(x: Double = 0, y: Double = 0, z: Double = 0) { self.x = x; self.y = y; self.z = z }
    public init<T: BinaryFloatingPoint>(x: T, y: T, z: T) { self.init(x: Double(x), y: Double(y), z: Double(z)) }
    public init(_ v: SIMD3<Double>) { self.init(x: v.x, y: v.y, z: v.z) }
    public init(_ v: SIMD3<Float>) { self.init(x: Double(v.x), y: Double(v.y), z: Double(v.z)) }
    public var vector: SIMD3<Double> {
        get { SIMD3(x, y, z) }
        set { x = newValue.x; y = newValue.y; z = newValue.z }
    }
    public var length: Double { simd.length(vector) }
    public static func + (a: Vector3D, b: Vector3D) -> Vector3D { Vector3D(a.vector + b.vector) }
    public static func - (a: Vector3D, b: Vector3D) -> Vector3D { Vector3D(a.vector - b.vector) }
    public static func * (a: Vector3D, s: Double) -> Vector3D { Vector3D(a.vector * s) }
    public static func / (a: Vector3D, s: Double) -> Vector3D { Vector3D(a.vector / s) }
    public var description: String { "(\(x), \(y), \(z))" }
}

public struct Size3D: Hashable, Sendable, CustomStringConvertible {
    public var width: Double, height: Double, depth: Double
    public static let zero = Size3D()
    public init() { width = 0; height = 0; depth = 0 }
    public init(width: Double = 0, height: Double = 0, depth: Double = 0) { self.width = width; self.height = height; self.depth = depth }
    public init<T: BinaryFloatingPoint>(width: T, height: T, depth: T) { self.init(width: Double(width), height: Double(height), depth: Double(depth)) }
    public init(_ v: SIMD3<Double>) { self.init(width: v.x, height: v.y, depth: v.z) }
    public init(_ v: SIMD3<Float>) { self.init(width: Double(v.x), height: Double(v.y), depth: Double(v.z)) }
    public var vector: SIMD3<Double> { SIMD3(width, height, depth) }
    public var description: String { "(\(width), \(height), \(depth))" }
}

public struct Rect3D: Hashable, Sendable {
    public var origin: Point3D, size: Size3D
    public init(origin: Point3D = .zero, size: Size3D = .zero) { self.origin = origin; self.size = size }
    public init(center: Point3D, size: Size3D) {
        self.init(origin: Point3D(center.vector - size.vector / 2), size: size)
    }
    public var center: Point3D { Point3D(origin.vector + size.vector / 2) }
    public var min: Point3D { origin }
    public var max: Point3D { Point3D(origin.vector + size.vector) }
}

/// A turn in degrees or radians.
public struct Angle: Hashable, Comparable, Sendable {
    public var radians: Double
    public var degrees: Double {
        get { radians * 180 / .pi }
        set { radians = newValue * .pi / 180 }
    }
    public static let zero = Angle()
    public init() { radians = 0 }
    public init(radians: Double) { self.radians = radians }
    public init(degrees: Double) { radians = degrees * .pi / 180 }
    public static func radians(_ r: Double) -> Angle { Angle(radians: r) }
    public static func degrees(_ d: Double) -> Angle { Angle(degrees: d) }
    public static func < (a: Angle, b: Angle) -> Bool { a.radians < b.radians }
    public static func + (a: Angle, b: Angle) -> Angle { Angle(radians: a.radians + b.radians) }
    public static func - (a: Angle, b: Angle) -> Angle { Angle(radians: a.radians - b.radians) }
    public static func * (a: Angle, s: Double) -> Angle { Angle(radians: a.radians * s) }
}

/// A length in the room as points, from metres or another unit: `@PhysicalMetric(from: .meters)
/// var depth = 0.5` is 500 points.
@propertyWrapper public struct PhysicalMetric<Value: BinaryFloatingPoint> {
    private let value: Value
    private let unit: UnitLength
    public init(wrappedValue: Value, from unit: UnitLength) { value = wrappedValue; self.unit = unit }
    public var wrappedValue: Value {
        Value(Measurement(value: Double(value), unit: unit).converted(to: .meters).value * pointsPerMeter)
    }
}

extension UnitLength {
    /// `length` of this unit in points.
    package func points(_ length: Double) -> Double {
        Measurement(value: length, unit: self).converted(to: .meters).value * pointsPerMeter
    }
}

/// Axes, for stacks and scroll views.
public enum Axis: Int8, Hashable, CaseIterable, Sendable {
    case horizontal, vertical
    public struct Set: OptionSet, Sendable {
        public let rawValue: Int8
        public init(rawValue: Int8) { self.rawValue = rawValue }
        public static let horizontal = Set(rawValue: 1)
        public static let vertical = Set(rawValue: 2)
    }
}
