// Colours and the styles views paint with. Colours are sRGB, 0 to 1. visionOS draws on dark
// glass, so the primary colour is white.

/// sRGB red, green, blue and opacity, 0 to 1.
package struct RGBA: Hashable, Sendable {
    package var r: Double, g: Double, b: Double, a: Double
    package init(_ r: Double, _ g: Double, _ b: Double, _ a: Double = 1) { self.r = r; self.g = g; self.b = b; self.a = a }
    package func times(_ opacity: Double) -> RGBA { RGBA(r, g, b, a * opacity) }
    /// The same colour, linear (as RealityKit's materials take it).
    package var linear: (Double, Double, Double) {
        func f(_ c: Double) -> Double { c <= 0.04045 ? c / 12.92 : pow((c + 0.055) / 1.055, 2.4) }
        return (f(r), f(g), f(b))
    }
}

/// A colour: what views paint with, and RealityKit's SimpleMaterial and UnlitMaterial take
/// (their `Color` is this, as UIKit's UIColor is on visionOS).
public final class UIColor: Hashable, @unchecked Sendable {
    package let rgba: RGBA
    public init(red: CGFloat, green: CGFloat, blue: CGFloat, alpha: CGFloat) { rgba = RGBA(Double(red), Double(green), Double(blue), Double(alpha)) }
    public init(white: CGFloat, alpha: CGFloat) { rgba = RGBA(Double(white), Double(white), Double(white), Double(alpha)) }
    public init(hue: CGFloat, saturation: CGFloat, brightness: CGFloat, alpha: CGFloat) {
        let c = hsb(Double(hue), Double(saturation), Double(brightness))
        rgba = RGBA(c.0, c.1, c.2, Double(alpha))
    }
    public convenience init(_ color: Color) {
        let c = color.rgba
        self.init(red: c.r, green: c.g, blue: c.b, alpha: c.a)
    }
    package init(_ rgba: RGBA) { self.rgba = rgba }

    public func withAlphaComponent(_ alpha: CGFloat) -> UIColor { UIColor(RGBA(rgba.r, rgba.g, rgba.b, Double(alpha))) }
    public func getRed(_ r: UnsafeMutablePointer<CGFloat>?, green g: UnsafeMutablePointer<CGFloat>?, blue b: UnsafeMutablePointer<CGFloat>?,
                       alpha a: UnsafeMutablePointer<CGFloat>?) -> Bool {
        r?.pointee = rgba.r; g?.pointee = rgba.g; b?.pointee = rgba.b; a?.pointee = rgba.a
        return true
    }

    public static func == (a: UIColor, b: UIColor) -> Bool { a.rgba == b.rgba }
    public func hash(into h: inout Hasher) { h.combine(rgba) }

    public static var white: UIColor { UIColor(RGBA(1, 1, 1)) }
    public static var black: UIColor { UIColor(RGBA(0, 0, 0)) }
    public static var clear: UIColor { UIColor(RGBA(0, 0, 0, 0)) }
    public static var gray: UIColor { UIColor(RGBA(0.5, 0.5, 0.5)) }
    public static var lightGray: UIColor { UIColor(RGBA(2.0 / 3, 2.0 / 3, 2.0 / 3)) }
    public static var darkGray: UIColor { UIColor(RGBA(1.0 / 3, 1.0 / 3, 1.0 / 3)) }
    public static var red: UIColor { UIColor(RGBA(1, 0, 0)) }
    public static var green: UIColor { UIColor(RGBA(0, 1, 0)) }
    public static var blue: UIColor { UIColor(RGBA(0, 0, 1)) }
    public static var cyan: UIColor { UIColor(RGBA(0, 1, 1)) }
    public static var yellow: UIColor { UIColor(RGBA(1, 1, 0)) }
    public static var magenta: UIColor { UIColor(RGBA(1, 0, 1)) }
    public static var orange: UIColor { UIColor(RGBA(1, 0.5, 0)) }
    public static var purple: UIColor { UIColor(RGBA(0.5, 0, 0.5)) }
    public static var brown: UIColor { UIColor(RGBA(0.6, 0.4, 0.2)) }
    public static var systemRed: UIColor { UIColor(Color.red.rgba) }
    public static var systemGreen: UIColor { UIColor(Color.green.rgba) }
    public static var systemBlue: UIColor { UIColor(Color.blue.rgba) }
    public static var systemOrange: UIColor { UIColor(Color.orange.rgba) }
    public static var systemYellow: UIColor { UIColor(Color.yellow.rgba) }
    public static var systemPink: UIColor { UIColor(Color.pink.rgba) }
    public static var systemPurple: UIColor { UIColor(Color.purple.rgba) }
    public static var systemTeal: UIColor { UIColor(Color.teal.rgba) }
    public static var systemIndigo: UIColor { UIColor(Color.indigo.rgba) }
    public static var systemCyan: UIColor { UIColor(Color.cyan.rgba) }
    public static var systemMint: UIColor { UIColor(Color.mint.rgba) }
    public static var systemBrown: UIColor { UIColor(Color.brown.rgba) }
    public static var systemGray: UIColor { UIColor(Color.gray.rgba) }
    public static var label: UIColor { .white }
    public static var secondaryLabel: UIColor { UIColor(RGBA(1, 1, 1, 0.6)) }
    public static var tintColor: UIColor { .systemBlue }
}

private func hsb(_ h: Double, _ s: Double, _ v: Double) -> (Double, Double, Double) {
    let i = floor(h * 6), f = h * 6 - i, p = v * (1 - s), q = v * (1 - f * s), t = v * (1 - (1 - f) * s)
    switch Int(i) % 6 {
    case 0: return (v, t, p)
    case 1: return (q, v, p)
    case 2: return (p, v, t)
    case 3: return (p, q, v)
    case 4: return (t, p, v)
    default: return (v, p, q)
    }
}

/// Anything a view can be painted with.
public protocol ShapeStyle: Sendable {
    /// The colour it paints with on this glass.
    func _paint(_ env: EnvironmentValues) -> _Paint
}

/// What a ShapeStyle comes to: a colour, or visionOS's glass.
public struct _Paint: Hashable, Sendable {
    package var rgba: RGBA
    package init(_ rgba: RGBA) { self.rgba = rgba }
}

public struct Color: ShapeStyle, View, Hashable, CustomStringConvertible {
    package var rgba: RGBA
    package init(_ rgba: RGBA) { self.rgba = rgba }

    public enum RGBColorSpace: Sendable { case sRGB, sRGBLinear, displayP3 }

    public init(red: Double, green: Double, blue: Double, opacity: Double = 1) { rgba = RGBA(red, green, blue, opacity) }
    public init(_ space: RGBColorSpace, red: Double, green: Double, blue: Double, opacity: Double = 1) {
        if space == .sRGBLinear {
            func f(_ c: Double) -> Double { c <= 0.0031308 ? c * 12.92 : 1.055 * pow(c, 1 / 2.4) - 0.055 }
            rgba = RGBA(f(red), f(green), f(blue), opacity)
        } else {
            rgba = RGBA(red, green, blue, opacity)
        }
    }
    public init(white: Double, opacity: Double = 1) { rgba = RGBA(white, white, white, opacity) }
    public init(hue: Double, saturation: Double, brightness: Double, opacity: Double = 1) {
        let c = hsb(hue, saturation, brightness)
        rgba = RGBA(c.0, c.1, c.2, opacity)
    }
    public init(_ ui: UIColor) { rgba = ui.rgba }
    public init(uiColor: UIColor) { rgba = uiColor.rgba }

    public func opacity(_ o: Double) -> Color { Color(rgba.times(o)) }
    public func _paint(_ env: EnvironmentValues) -> _Paint { _Paint(rgba) }
    public var description: String { "Color(\(rgba.r), \(rgba.g), \(rgba.b), \(rgba.a))" }

    // The system colours, as visionOS shows them on its dark glass.
    public static let clear = Color(RGBA(0, 0, 0, 0))
    public static let black = Color(RGBA(0, 0, 0))
    public static let white = Color(RGBA(1, 1, 1))
    public static let gray = Color(RGBA(0.56, 0.56, 0.58))
    public static let red = Color(RGBA(1, 0.27, 0.23))
    public static let orange = Color(RGBA(1, 0.62, 0.04))
    public static let yellow = Color(RGBA(1, 0.84, 0.04))
    public static let green = Color(RGBA(0.19, 0.82, 0.35))
    public static let mint = Color(RGBA(0.39, 0.9, 0.89))
    public static let teal = Color(RGBA(0.25, 0.78, 0.88))
    public static let cyan = Color(RGBA(0.39, 0.82, 1))
    public static let blue = Color(RGBA(0.04, 0.52, 1))
    public static let indigo = Color(RGBA(0.37, 0.36, 0.9))
    public static let purple = Color(RGBA(0.75, 0.35, 0.95))
    public static let pink = Color(RGBA(1, 0.22, 0.37))
    public static let brown = Color(RGBA(0.67, 0.56, 0.41))
    public static let primary = Color(RGBA(1, 1, 1))
    public static let secondary = Color(RGBA(1, 1, 1, 0.6))
    public static let accentColor = Color.blue
}

extension ShapeStyle where Self == Color {
    public static var clear: Color { .clear }
    public static var black: Color { .black }
    public static var white: Color { .white }
    public static var gray: Color { .gray }
    public static var red: Color { .red }
    public static var orange: Color { .orange }
    public static var yellow: Color { .yellow }
    public static var green: Color { .green }
    public static var mint: Color { .mint }
    public static var teal: Color { .teal }
    public static var cyan: Color { .cyan }
    public static var blue: Color { .blue }
    public static var indigo: Color { .indigo }
    public static var purple: Color { .purple }
    public static var pink: Color { .pink }
    public static var brown: Color { .brown }
}

/// The text colours by importance: white, and less of it.
public struct HierarchicalShapeStyle: ShapeStyle {
    let level: Int
    public static let primary = HierarchicalShapeStyle(level: 0)
    public static let secondary = HierarchicalShapeStyle(level: 1)
    public static let tertiary = HierarchicalShapeStyle(level: 2)
    public static let quaternary = HierarchicalShapeStyle(level: 3)
    public func _paint(_ env: EnvironmentValues) -> _Paint {
        let base = env.foreground ?? RGBA(1, 1, 1)
        return _Paint(base.times([1, 0.6, 0.38, 0.2][min(level, 3)]))
    }
}

extension ShapeStyle where Self == HierarchicalShapeStyle {
    public static var primary: HierarchicalShapeStyle { .primary }
    public static var secondary: HierarchicalShapeStyle { .secondary }
    public static var tertiary: HierarchicalShapeStyle { .tertiary }
    public static var quaternary: HierarchicalShapeStyle { .quaternary }
}

/// The app's tint (blue unless .tint(_:) says otherwise).
public struct TintShapeStyle: ShapeStyle {
    public init() {}
    public func _paint(_ env: EnvironmentValues) -> _Paint { _Paint(env.tint) }
}

extension ShapeStyle where Self == TintShapeStyle {
    public static var tint: TintShapeStyle { TintShapeStyle() }
}

/// visionOS's glass, as a background: frosted, darker the thicker.
public struct Material: ShapeStyle {
    let opacity: Double
    public static let ultraThinMaterial = Material(opacity: 0.35)
    public static let thinMaterial = Material(opacity: 0.45)
    public static let regularMaterial = Material(opacity: 0.55)
    public static let thickMaterial = Material(opacity: 0.68)
    public static let ultraThickMaterial = Material(opacity: 0.8)
    public func _paint(_ env: EnvironmentValues) -> _Paint { _Paint(RGBA(0.11, 0.11, 0.13, opacity)) }
}

extension ShapeStyle where Self == Material {
    public static var ultraThinMaterial: Material { .ultraThinMaterial }
    public static var thinMaterial: Material { .thinMaterial }
    public static var regularMaterial: Material { .regularMaterial }
    public static var thickMaterial: Material { .thickMaterial }
    public static var ultraThickMaterial: Material { .ultraThickMaterial }
}

public struct Gradient: Hashable, Sendable {
    public var colors: [Color]
    public init(colors: [Color]) { self.colors = colors }
}

public struct UnitPoint: Hashable, Sendable {
    public var x: Double, y: Double
    public init(x: Double, y: Double) { self.x = x; self.y = y }
    public static let top = UnitPoint(x: 0.5, y: 0), bottom = UnitPoint(x: 0.5, y: 1), leading = UnitPoint(x: 0, y: 0.5)
    public static let trailing = UnitPoint(x: 1, y: 0.5), center = UnitPoint(x: 0.5, y: 0.5)
    public static let topLeading = UnitPoint(x: 0, y: 0), topTrailing = UnitPoint(x: 1, y: 0)
    public static let bottomLeading = UnitPoint(x: 0, y: 1), bottomTrailing = UnitPoint(x: 1, y: 1)
}

/// A gradient as a view draws as one; as a style (a shape's fill, a background) it paints its
/// first colour.
public struct LinearGradient: ShapeStyle, View {
    let gradient: Gradient
    let start: UnitPoint, end: UnitPoint
    public init(gradient: Gradient, startPoint: UnitPoint, endPoint: UnitPoint) {
        self.gradient = gradient
        start = startPoint
        end = endPoint
    }
    public init(colors: [Color], startPoint: UnitPoint, endPoint: UnitPoint) {
        self.init(gradient: Gradient(colors: colors), startPoint: startPoint, endPoint: endPoint)
    }
    public func _paint(_ env: EnvironmentValues) -> _Paint { _Paint(gradient.colors.first?.rgba ?? RGBA(0, 0, 0, 0)) }
}
