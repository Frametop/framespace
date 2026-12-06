// Shapes and paths: Rectangle, RoundedRectangle, Circle, Capsule, Ellipse, an app's own Shape,
// filled or stroked, and colours and gradients as views. Paths are drawn with Cairo.

public enum RoundedCornerStyle: Hashable, Sendable { case circular, continuous }

public struct Path: Hashable, Sendable {
    package enum Element: Hashable, Sendable {
        case move(Double, Double)
        case line(Double, Double)
        case quad(Double, Double, Double, Double)
        case curve(Double, Double, Double, Double, Double, Double)
        /// Centre, radius, start and end angles (radians), and whether it turns the way
        /// SwiftUI calls clockwise (counterclockwise on a y-down screen).
        case arc(Double, Double, Double, Double, Double, Bool)
        case close
        case shape(ShapeKind, CGRect)
    }
    package var elements: [Element] = []

    public init() {}
    public init(_ rect: CGRect) { elements = [.shape(.rect, rect)] }
    public init(roundedRect rect: CGRect, cornerRadius: CGFloat, style: RoundedCornerStyle = .continuous) {
        elements = [.shape(.rounded(Double(cornerRadius)), rect)]
    }
    public init(roundedRect rect: CGRect, cornerSize: CGSize, style: RoundedCornerStyle = .continuous) {
        elements = [.shape(.rounded(Double(min(cornerSize.width, cornerSize.height))), rect)]
    }
    public init(ellipseIn rect: CGRect) { elements = [.shape(.ellipse, rect)] }
    public init(_ build: (inout Path) -> Void) { build(&self) }

    public mutating func move(to p: CGPoint) { elements.append(.move(Double(p.x), Double(p.y))) }
    public mutating func addLine(to p: CGPoint) { elements.append(.line(Double(p.x), Double(p.y))) }
    public mutating func addLines(_ points: [CGPoint]) {
        guard let first = points.first else { return }
        move(to: first)
        for p in points.dropFirst() { addLine(to: p) }
    }
    public mutating func addQuadCurve(to p: CGPoint, control c: CGPoint) {
        elements.append(.quad(Double(c.x), Double(c.y), Double(p.x), Double(p.y)))
    }
    public mutating func addCurve(to p: CGPoint, control1 a: CGPoint, control2 b: CGPoint) {
        elements.append(.curve(Double(a.x), Double(a.y), Double(b.x), Double(b.y), Double(p.x), Double(p.y)))
    }
    public mutating func addArc(center c: CGPoint, radius r: CGFloat, startAngle a: Angle, endAngle b: Angle, clockwise: Bool) {
        elements.append(.arc(Double(c.x), Double(c.y), Double(r), a.radians, b.radians, clockwise))
    }
    public mutating func addRect(_ r: CGRect) { elements.append(.shape(.rect, r)) }
    public mutating func addRoundedRect(in r: CGRect, cornerSize: CGSize, style: RoundedCornerStyle = .continuous) {
        elements.append(.shape(.rounded(Double(min(cornerSize.width, cornerSize.height))), r))
    }
    public mutating func addEllipse(in r: CGRect) { elements.append(.shape(.ellipse, r)) }
    public mutating func addPath(_ p: Path) { elements += p.elements }
    public mutating func closeSubpath() { elements.append(.close) }

    public var isEmpty: Bool { elements.isEmpty }
    public var boundingRect: CGRect {
        var r = CGRect.null
        func add(_ x: Double, _ y: Double) { r = r.union(CGRect(x: x, y: y, width: 0, height: 0)) }
        for e in elements {
            switch e {
            case let .move(x, y), let .line(x, y): add(x, y)
            case let .quad(a, b, x, y): add(a, b); add(x, y)
            case let .curve(a, b, c, d, x, y): add(a, b); add(c, d); add(x, y)
            case let .arc(x, y, rad, _, _, _): r = r.union(CGRect(x: x - rad, y: y - rad, width: 2 * rad, height: 2 * rad))
            case .close: break
            case let .shape(_, rect): r = r.union(rect)
            }
        }
        return r.isNull ? .zero : r
    }

    public func offsetBy(dx: CGFloat, dy: CGFloat) -> Path {
        let x = Double(dx), y = Double(dy)
        var p = Path()
        p.elements = elements.map { e in
            switch e {
            case let .move(a, b): return .move(a + x, b + y)
            case let .line(a, b): return .line(a + x, b + y)
            case let .quad(a, b, c, d): return .quad(a + x, b + y, c + x, d + y)
            case let .curve(a, b, c, d, f, g): return .curve(a + x, b + y, c + x, d + y, f + x, g + y)
            case let .arc(a, b, r, s, t, cw): return .arc(a + x, b + y, r, s, t, cw)
            case .close: return .close
            case let .shape(k, r): return .shape(k, r.offsetBy(dx: dx, dy: dy))
            }
        }
        return p
    }
}

@MainActor @preconcurrency public protocol Shape: View, Sendable {
    nonisolated func path(in rect: CGRect) -> Path
}

/// What a shape is painted with unless it's given a style: the foreground.
public struct ForegroundStyle: ShapeStyle {
    public init() {}
    public func _paint(_ env: EnvironmentValues) -> _Paint { _Paint(env.foreground ?? RGBA(1, 1, 1)) }
}

extension ShapeStyle where Self == ForegroundStyle {
    public static var foreground: ForegroundStyle { ForegroundStyle() }
}

public struct StrokeStyle: Hashable, Sendable {
    public var lineWidth: CGFloat
    public init(lineWidth: CGFloat = 1, lineCap: Int = 0, lineJoin: Int = 0, miterLimit: CGFloat = 10, dash: [CGFloat] = [], dashPhase: CGFloat = 0) {
        self.lineWidth = lineWidth
    }
}

extension Shape {
    public var body: _ShapeView<Self, ForegroundStyle> { _ShapeView(shape: self, style: ForegroundStyle(), line: 0, inset: false) }
    public func fill<S: ShapeStyle>(_ style: S = ForegroundStyle(), style fillStyle: FillStyle = FillStyle()) -> _ShapeView<Self, S> {
        _ShapeView(shape: self, style: style, line: 0, inset: false)
    }
    public func stroke<S: ShapeStyle>(_ style: S, lineWidth: CGFloat = 1) -> _ShapeView<Self, S> {
        _ShapeView(shape: self, style: style, line: Double(lineWidth), inset: false)
    }
    public func stroke<S: ShapeStyle>(_ style: S, style stroke: StrokeStyle) -> _ShapeView<Self, S> {
        _ShapeView(shape: self, style: style, line: Double(stroke.lineWidth), inset: false)
    }
    public func stroke(lineWidth: CGFloat = 1) -> _ShapeView<Self, ForegroundStyle> {
        _ShapeView(shape: self, style: ForegroundStyle(), line: Double(lineWidth), inset: false)
    }
    public func stroke(style: StrokeStyle) -> _ShapeView<Self, ForegroundStyle> { stroke(lineWidth: style.lineWidth) }
    public func strokeBorder<S: ShapeStyle>(_ style: S, lineWidth: CGFloat = 1) -> _ShapeView<Self, S> {
        _ShapeView(shape: self, style: style, line: Double(lineWidth), inset: true)
    }
    public func strokeBorder(lineWidth: CGFloat = 1) -> _ShapeView<Self, ForegroundStyle> {
        _ShapeView(shape: self, style: ForegroundStyle(), line: Double(lineWidth), inset: true)
    }
}

public struct FillStyle: Hashable, Sendable {
    public var isEOFilled: Bool
    public init(eoFill: Bool = false, antialiased: Bool = true) { isEOFilled = eoFill }
}

public struct _ShapeView<Content: Shape, Style: ShapeStyle>: View, PrimitiveView {
    public typealias Body = Never
    let shape: Content
    let style: Style
    let line: Double
    let inset: Bool
    package func makeNode(_ ctx: BuildContext) -> Node {
        let shape = self.shape
        return ShapeNode(paint: style._paint(ctx.env).rgba, line: line, inset: inset) { shape.path(in: $0) }
    }
}

/// A shape: as big as it's offered (10 points when asked for its ideal size, as SwiftUI's).
final class ShapeNode: Node {
    let paint: RGBA, line: Double, inset: Bool
    let outline: (CGRect) -> Path
    init(paint: RGBA, line: Double, inset: Bool, outline: @escaping (CGRect) -> Path) {
        self.paint = paint
        self.line = line
        self.inset = inset
        self.outline = outline
        super.init()
    }
    package override func measure(_ p: Proposal) -> CGSize {
        CGSize(width: p.width.flatMap { $0.isFinite ? $0 : nil } ?? 10, height: p.height.flatMap { $0.isFinite ? $0 : nil } ?? 10)
    }
    package override func collect(_ c: Collector) {
        let r = inset ? frame.insetBy(dx: line / 2, dy: line / 2) : frame
        c.op(.path(outline(r).elements, paint, line: line))
    }
}

public struct Rectangle: Shape {
    public init() {}
    public nonisolated func path(in rect: CGRect) -> Path { Path(rect) }
}

public struct RoundedRectangle: Shape {
    public var cornerSize: CGSize
    public var style: RoundedCornerStyle
    public init(cornerRadius: CGFloat, style: RoundedCornerStyle = .continuous) {
        cornerSize = CGSize(width: cornerRadius, height: cornerRadius)
        self.style = style
    }
    public init(cornerSize: CGSize, style: RoundedCornerStyle = .continuous) {
        self.cornerSize = cornerSize
        self.style = style
    }
    public nonisolated func path(in rect: CGRect) -> Path { Path(roundedRect: rect, cornerSize: cornerSize) }
}

public struct Circle: Shape {
    public init() {}
    public nonisolated func path(in rect: CGRect) -> Path {
        let d = min(rect.width, rect.height)
        return Path([.shape(.circle, CGRect(x: rect.midX - d / 2, y: rect.midY - d / 2, width: d, height: d))])
    }
}

public struct Capsule: Shape {
    public init(style: RoundedCornerStyle = .continuous) {}
    public nonisolated func path(in rect: CGRect) -> Path { Path([.shape(.capsule, rect)]) }
}

public struct Ellipse: Shape {
    public init() {}
    public nonisolated func path(in rect: CGRect) -> Path { Path(ellipseIn: rect) }
}

extension Path {
    init(_ elements: [Element]) { self.elements = elements }
}

extension Path: Shape {
    public nonisolated func path(in rect: CGRect) -> Path { self }
}

extension Shape where Self == Rectangle { public static var rect: Rectangle { Rectangle() } }
extension Shape where Self == Circle { public static var circle: Circle { Circle() } }
extension Shape where Self == Capsule { public static var capsule: Capsule { Capsule() } }
extension Shape where Self == Ellipse { public static var ellipse: Ellipse { Ellipse() } }
extension Shape where Self == RoundedRectangle {
    public static func rect(cornerRadius: CGFloat, style: RoundedCornerStyle = .continuous) -> RoundedRectangle {
        RoundedRectangle(cornerRadius: cornerRadius, style: style)
    }
}

// MARK: colours and gradients as views

extension Color: PrimitiveView {
    public typealias Body = Never
    package func makeNode(_ ctx: BuildContext) -> Node {
        let p = rgba
        return ShapeNode(paint: p, line: 0, inset: false) { Path($0) }
    }
}

extension LinearGradient: PrimitiveView {
    public typealias Body = Never
    package func makeNode(_ ctx: BuildContext) -> Node { GradientNode(colors: gradient.colors.map(\.rgba), start: start, end: end) }
}

/// A linear gradient across its frame.
final class GradientNode: Node {
    let colors: [RGBA], start: UnitPoint, end: UnitPoint
    init(colors: [RGBA], start: UnitPoint, end: UnitPoint) {
        self.colors = colors
        self.start = start
        self.end = end
        super.init()
    }
    package override func measure(_ p: Proposal) -> CGSize {
        CGSize(width: p.width.flatMap { $0.isFinite ? $0 : nil } ?? 10, height: p.height.flatMap { $0.isFinite ? $0 : nil } ?? 10)
    }
    package override func collect(_ c: Collector) { c.op(.gradient(colors, frame, start.x, start.y, end.x, end.y)) }
}

public struct RadialGradient: ShapeStyle, View {
    let gradient: Gradient
    public init(gradient: Gradient, center: UnitPoint, startRadius: CGFloat, endRadius: CGFloat) { self.gradient = gradient }
    public init(colors: [Color], center: UnitPoint, startRadius: CGFloat, endRadius: CGFloat) { gradient = Gradient(colors: colors) }
    public func _paint(_ env: EnvironmentValues) -> _Paint { _Paint(gradient.colors.first?.rgba ?? RGBA(0, 0, 0, 0)) }
    public var body: some View { gradient.colors.first ?? Color.clear }
}
