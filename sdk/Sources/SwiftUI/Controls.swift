// Controls: Button, Toggle, Slider, Stepper and ProgressView. Each control that takes a tap is a
// layer of its own, so framespace lights it up on its own when it's looked or pointed at, as
// visionOS's hover effect does.

public enum ButtonRole: Hashable, Sendable { case destructive, cancel }

package enum ButtonStyleKind {
    case automatic, bordered, borderedProminent, borderless, plain
    case custom((ButtonStyleConfiguration) -> AnyView)
}

public struct ButtonStyleConfiguration {
    /// The button's label, as a view a custom style puts in its body.
    public struct Label: View, PrimitiveView {
        public typealias Body = Never
        let make: @MainActor (BuildContext) -> Node
        package func makeNode(_ ctx: BuildContext) -> Node { make(ctx) }
    }
    public let label: Label
    public let isPressed: Bool
    public let role: ButtonRole?
}

public protocol PrimitiveButtonStyle {}
public struct DefaultButtonStyle: PrimitiveButtonStyle { public init() {} }
public struct BorderedButtonStyle: PrimitiveButtonStyle { public init() {} }
public struct BorderedProminentButtonStyle: PrimitiveButtonStyle { public init() {} }
public struct BorderlessButtonStyle: PrimitiveButtonStyle { public init() {} }
public struct PlainButtonStyle: PrimitiveButtonStyle { public init() {} }
extension PrimitiveButtonStyle where Self == DefaultButtonStyle { public static var automatic: DefaultButtonStyle { .init() } }
extension PrimitiveButtonStyle where Self == BorderedButtonStyle { public static var bordered: BorderedButtonStyle { .init() } }
extension PrimitiveButtonStyle where Self == BorderedProminentButtonStyle { public static var borderedProminent: BorderedProminentButtonStyle { .init() } }
extension PrimitiveButtonStyle where Self == BorderlessButtonStyle { public static var borderless: BorderlessButtonStyle { .init() } }
extension PrimitiveButtonStyle where Self == PlainButtonStyle { public static var plain: PlainButtonStyle { .init() } }

@MainActor @preconcurrency public protocol ButtonStyle {
    associatedtype Body: View
    typealias Configuration = ButtonStyleConfiguration
    @ViewBuilder func makeBody(configuration: Configuration) -> Body
}

extension View {
    public func buttonStyle<S: PrimitiveButtonStyle>(_ style: S) -> some View {
        let kind: ButtonStyleKind = switch style {
        case is BorderedButtonStyle: .bordered
        case is BorderedProminentButtonStyle: .borderedProminent
        case is BorderlessButtonStyle: .borderless
        case is PlainButtonStyle: .plain
        default: .automatic
        }
        return node(env: { $0.buttonStyle = kind })
    }
    public func buttonStyle<S: ButtonStyle>(_ style: S) -> some View {
        node(env: { $0.buttonStyle = .custom { config in MainActor.assumeIsolated { AnyView(style.makeBody(configuration: config)) } } })
    }
    public func buttonBorderShape(_ shape: ButtonBorderShape) -> some View { self }
    public func controlSize(_ size: ControlSize) -> some View { self }
}

public struct ButtonBorderShape: Sendable {
    public static let automatic = ButtonBorderShape(), capsule = ButtonBorderShape(), circle = ButtonBorderShape()
    public static let roundedRectangle = ButtonBorderShape()
    public static func roundedRectangle(radius: CGFloat) -> ButtonBorderShape { ButtonBorderShape() }
}
public enum ControlSize: Hashable, Sendable { case mini, small, regular, large, extraLarge }

public struct Button<Label: View>: View, PrimitiveView {
    public typealias Body = Never
    let action: @MainActor () -> Void
    let label: Label
    let role: ButtonRole?

    public init(action: @escaping @MainActor () -> Void, @ViewBuilder label: () -> Label) {
        self.action = action
        self.label = label()
        role = nil
    }
    public init(role: ButtonRole?, action: @escaping @MainActor () -> Void, @ViewBuilder label: () -> Label) {
        self.action = action
        self.label = label()
        self.role = role
    }

    package func makeNode(_ ctx: BuildContext) -> Node {
        let env = ctx.env
        let tint = role == .destructive ? Color.red.rgba : env.tint
        let action = self.action
        let tap = _AnyGesture(TapGesture().onEnded { MainActor.assumeIsolated { action() } }._recognizer())
        var inner = ctx
        switch env.buttonStyle {
        case .custom(let make):
            let label = self.label
            let config = ButtonStyleConfiguration(label: .init(make: { $0.build(label, "l") }), isPressed: ctx.window.isPressed(ctx.path), role: role)
            return ControlNode(face: ctx.build(make(config), "s"), fill: nil, pad: EdgeInsets(), tap: env.enabled ? tap : nil, enabled: env.enabled, styled: ctx.path)
        case .plain, .borderless:
            inner.env.foreground = env.foreground ?? RGBA(1, 1, 1)   // visionOS's borderless buttons are white too
            return ControlNode(face: inner.build(label, "l"), fill: nil, pad: EdgeInsets(), tap: env.enabled ? tap : nil, enabled: env.enabled)
        case .borderedProminent:
            inner.env.foreground = RGBA(1, 1, 1)
            return ControlNode(face: inner.build(label, "l"), fill: tint, pad: EdgeInsets(top: 12, leading: 20, bottom: 12, trailing: 20),
                               tap: env.enabled ? tap : nil, enabled: env.enabled)
        case .automatic, .bordered:
            inner.env.foreground = role == .destructive ? tint : RGBA(1, 1, 1)
            return ControlNode(face: inner.build(label, "l"), fill: RGBA(1, 1, 1, 0.16), pad: EdgeInsets(top: 12, leading: 20, bottom: 12, trailing: 20),
                               tap: env.enabled ? tap : nil, enabled: env.enabled)
        }
    }
}

extension ButtonStyleKind {
    static func == (a: ButtonStyleKind, b: ButtonStyleKind) -> Bool {
        switch (a, b) {
        case (.automatic, .automatic), (.bordered, .bordered), (.borderedProminent, .borderedProminent), (.borderless, .borderless), (.plain, .plain): return true
        default: return false
        }
    }
}

extension Button where Label == Text {
    public init(_ titleKey: LocalizedStringKey, action: @escaping @MainActor () -> Void) { self.init(action: action) { Text(titleKey) } }
    public init<S: StringProtocol>(_ title: S, action: @escaping @MainActor () -> Void) { self.init(action: action) { Text(title) } }
    public init(_ titleKey: LocalizedStringKey, role: ButtonRole?, action: @escaping @MainActor () -> Void) {
        self.init(role: role, action: action) { Text(titleKey) }
    }
    public init<S: StringProtocol>(_ title: S, role: ButtonRole?, action: @escaping @MainActor () -> Void) {
        self.init(role: role, action: action) { Text(title) }
    }
}

extension Button where Label == SwiftUI.Label<Text, Image> {
    public init(_ titleKey: LocalizedStringKey, systemImage: String, action: @escaping @MainActor () -> Void) {
        self.init(action: action) { SwiftUI.Label(titleKey, systemImage: systemImage) }
    }
    public init<S: StringProtocol>(_ title: S, systemImage: String, action: @escaping @MainActor () -> Void) {
        self.init(action: action) { SwiftUI.Label(title, systemImage: systemImage) }
    }
}

/// A control's face on a layer of its own, padded, on a capsule of `fill`, taking taps.
final class ControlNode: Node {
    let fill: RGBA?
    let pad: EdgeInsets
    let tap: _AnyGesture?
    let enabled: Bool
    let styled: String?   // drawn whole by a style of the app's own, for the button at this path
    init(face: Node, fill: RGBA?, pad: EdgeInsets, tap: _AnyGesture?, enabled: Bool, styled: String? = nil) {
        self.styled = styled
        self.fill = fill
        self.pad = pad
        self.tap = tap
        self.enabled = enabled
        super.init(PaddingNode(pad, face))
    }
    package override func measure(_ p: Proposal) -> CGSize {
        let s = children[0].size(p)
        return fill == nil ? s : CGSize(width: max(Double(s.width), 44), height: max(Double(s.height), 44))
    }
    package override func place(_ f: CGRect) {
        frame = f
        let s = children[0].size(Proposal(f.size))
        children[0].place(Alignment.center.place(children[0], CGSize(width: min(Double(s.width), Double(f.width)), height: min(Double(s.height), Double(f.height))), in: f))
    }
    package override func collect(_ c: Collector) {
        // a button with no face of its own gets an all but clear one, for the hover to light up,
        // reaching a little past what's on it: easier to hit, and its words keep clear of its edges
        let bare = fill == nil && tap != nil && styled == nil
        let face = bare ? frame.insetBy(dx: -8, dy: -8) : frame
        c.layer(path: path, frame: face, dz: 0, hover: tap != nil, control: styled) {
            let was = c.alpha
            if !enabled { c.alpha *= 0.4 }
            if let fill {
                c.op(.shape(.capsule, frame, fill, line: 0))
            } else if bare {
                c.op(.shape(.rounded(12), face, RGBA(1, 1, 1, 0.03), line: 0))
            }
            children[0].collect(c)
            c.alpha = was
            if let tap { c.tap(face, [tap]) }
        }
    }
}

// MARK: toggles

package enum ToggleStyleKind { case automatic, `switch`, button, checkbox }

public protocol ToggleStyle {}
public struct DefaultToggleStyle: ToggleStyle { public init() {} }
public struct SwitchToggleStyle: ToggleStyle { public init() {} }
public struct ButtonToggleStyle: ToggleStyle { public init() {} }
extension ToggleStyle where Self == DefaultToggleStyle { public static var automatic: DefaultToggleStyle { .init() } }
extension ToggleStyle where Self == SwitchToggleStyle { public static var `switch`: SwitchToggleStyle { .init() } }
extension ToggleStyle where Self == ButtonToggleStyle { public static var button: ButtonToggleStyle { .init() } }

extension View {
    public func toggleStyle<S: ToggleStyle>(_ style: S) -> some View {
        let kind: ToggleStyleKind = style is ButtonToggleStyle ? .button : style is SwitchToggleStyle ? .switch : .automatic
        return node(env: { $0.toggleStyle = kind })
    }
}

public struct Toggle<Label: View>: View, PrimitiveView {
    public typealias Body = Never
    let isOn: Binding<Bool>
    let label: Label
    public init(isOn: Binding<Bool>, @ViewBuilder label: () -> Label) {
        self.isOn = isOn
        self.label = label()
    }
    package func makeNode(_ ctx: BuildContext) -> Node {
        let isOn = self.isOn
        let on = isOn.wrappedValue
        let tap = _AnyGesture(TapGesture().onEnded { isOn.wrappedValue.toggle() }._recognizer())
        let enabled = ctx.env.enabled
        if ctx.env.toggleStyle == .button {
            var inner = ctx
            inner.env.foreground = RGBA(1, 1, 1)
            return ControlNode(face: inner.build(label, "l"), fill: on ? ctx.env.tint : RGBA(1, 1, 1, 0.16),
                               pad: EdgeInsets(top: 12, leading: 20, bottom: 12, trailing: 20), tap: enabled ? tap : nil, enabled: enabled)
        }
        return SwitchNode(label: ctx.build(label, "l"), on: on, tint: ctx.env.tint, tap: enabled ? tap : nil)
    }
}

extension Toggle where Label == Text {
    public init(_ titleKey: LocalizedStringKey, isOn: Binding<Bool>) { self.init(isOn: isOn) { Text(titleKey) } }
    public init<S: StringProtocol>(_ title: S, isOn: Binding<Bool>) { self.init(isOn: isOn) { Text(title) } }
}

/// A toggle: its label at the leading edge, its switch at the trailing one, the whole row
/// taking the tap.
final class SwitchNode: Node {
    let on: Bool, tint: RGBA, tap: _AnyGesture?
    static let knob = CGSize(width: 51, height: 31)
    init(label: Node, on: Bool, tint: RGBA, tap: _AnyGesture?) {
        self.on = on
        self.tint = tint
        self.tap = tap
        super.init(label)
    }
    package override func measure(_ p: Proposal) -> CGSize {
        let k = SwitchNode.knob
        let l = children[0].size(Proposal(width: p.width.map { max(0, $0 - Double(k.width) - 12) }, height: p.height))
        let natural = Double(l.width) + 12 + Double(k.width)
        let w = p.width.flatMap { $0.isFinite ? max($0, natural) : nil } ?? natural
        return CGSize(width: w, height: max(Double(l.height), Double(k.height)))
    }
    package override func place(_ f: CGRect) {
        frame = f
        let k = SwitchNode.knob
        let l = children[0].size(Proposal(width: max(0, Double(f.width) - Double(k.width) - 12), height: Double(f.height)))
        children[0].place(Alignment.leading.place(children[0], l, in: CGRect(x: f.minX, y: f.minY, width: max(0, f.width - k.width - 12), height: f.height)))
    }
    package override func collect(_ c: Collector) {
        c.layer(path: path, frame: frame, dz: 0, hover: tap != nil) {
            let was = c.alpha
            if tap == nil { c.alpha *= 0.4 }
            children[0].collect(c)
            let k = SwitchNode.knob
            let track = CGRect(x: frame.maxX - k.width, y: frame.midY - k.height / 2, width: k.width, height: k.height)
            c.op(.shape(.capsule, track, on ? tint : RGBA(1, 1, 1, 0.2), line: 0))
            let d = k.height - 4
            c.op(.shape(.circle, CGRect(x: on ? track.maxX - d - 2 : track.minX + 2, y: track.minY + 2, width: d, height: d), RGBA(1, 1, 1), line: 0))
            c.alpha = was
            if let tap { c.tap(frame, [tap]) }
        }
    }
}

// MARK: sliders, steppers, progress

public struct Slider<Label: View>: View, PrimitiveView {
    public typealias Body = Never
    let value: Binding<Double>
    let range: ClosedRange<Double>
    let step: Double?
    let label: Label?

    public init<V: BinaryFloatingPoint>(value: Binding<V>, in bounds: ClosedRange<V> = 0...1, step: V.Stride? = nil,
                                        onEditingChanged: @escaping (Bool) -> Void = { _ in }) where Label == EmptyView, V.Stride: BinaryFloatingPoint {
        self.value = Binding(get: { Double(value.wrappedValue) }, set: { value.wrappedValue = V($0) })
        range = Double(bounds.lowerBound)...Double(bounds.upperBound)
        self.step = step.map { Double($0) }
        label = nil
    }
    public init<V: BinaryFloatingPoint>(value: Binding<V>, in bounds: ClosedRange<V> = 0...1, step: V.Stride? = nil, @ViewBuilder label: () -> Label,
                                        onEditingChanged: @escaping (Bool) -> Void = { _ in }) where V.Stride: BinaryFloatingPoint {
        self.value = Binding(get: { Double(value.wrappedValue) }, set: { value.wrappedValue = V($0) })
        range = Double(bounds.lowerBound)...Double(bounds.upperBound)
        self.step = step.map { Double($0) }
        self.label = label()
    }

    package func makeNode(_ ctx: BuildContext) -> Node {
        let value = self.value, range = self.range, step = self.step
        let fraction = range.upperBound > range.lowerBound ? (value.wrappedValue - range.lowerBound) / (range.upperBound - range.lowerBound) : 0
        let node = SliderNode(fraction: min(max(fraction, 0), 1), tint: ctx.env.tint)
        let set: (Double) -> Void = { x in
            let w = Double(node.frame.width) - SliderNode.knob
            var v = range.lowerBound + min(max((x - SliderNode.knob / 2) / max(w, 1), 0), 1) * (range.upperBound - range.lowerBound)
            if let step, step > 0 { v = range.lowerBound + ((v - range.lowerBound) / step).rounded() * step }
            value.wrappedValue = min(max(v, range.lowerBound), range.upperBound)
        }
        node.drag = ctx.env.enabled ? _AnyGesture(DragGesture(minimumDistance: 0).onChanged { set(Double($0.location.x)) }._recognizer()) : nil
        return node
    }
}

final class SliderNode: Node {
    static let knob = 28.0
    let fraction: Double, tint: RGBA
    var drag: _AnyGesture?
    init(fraction: Double, tint: RGBA) {
        self.fraction = fraction
        self.tint = tint
        super.init()
    }
    package override func measure(_ p: Proposal) -> CGSize {
        CGSize(width: p.width.flatMap { $0.isFinite ? $0 : nil } ?? 200, height: SliderNode.knob)
    }
    package override func collect(_ c: Collector) {
        c.layer(path: path, frame: frame, dz: 0, hover: drag != nil) {
            let k = SliderNode.knob
            let track = CGRect(x: frame.minX + k / 2, y: frame.midY - 3, width: max(0, frame.width - k), height: 6)
            c.op(.shape(.capsule, track, RGBA(1, 1, 1, 0.2), line: 0))
            let x = track.minX + track.width * fraction
            c.op(.shape(.capsule, CGRect(x: track.minX, y: track.minY, width: x - track.minX, height: 6), tint, line: 0))
            c.op(.shape(.circle, CGRect(x: x - k / 2, y: frame.midY - k / 2, width: k, height: k), RGBA(1, 1, 1), line: 0))
            if let drag { c.tap(frame, [drag]) }
        }
    }
}

public struct Stepper<Label: View>: View {
    let label: Label
    let minus: @MainActor () -> Void
    let plus: @MainActor () -> Void

    public init(@ViewBuilder label: () -> Label, onIncrement: (@MainActor () -> Void)?, onDecrement: (@MainActor () -> Void)?) {
        self.label = label()
        plus = onIncrement ?? {}
        minus = onDecrement ?? {}
    }
    public init<V: Strideable>(value: Binding<V>, in bounds: ClosedRange<V>, step: V.Stride = 1, @ViewBuilder label: () -> Label) {
        self.label = label()
        plus = { value.wrappedValue = min(value.wrappedValue.advanced(by: step), bounds.upperBound) }
        minus = { value.wrappedValue = max(value.wrappedValue.advanced(by: -step), bounds.lowerBound) }
    }
    public init<V: Strideable>(value: Binding<V>, step: V.Stride = 1, @ViewBuilder label: () -> Label) {
        self.label = label()
        plus = { value.wrappedValue = value.wrappedValue.advanced(by: step) }
        minus = { value.wrappedValue = value.wrappedValue.advanced(by: -step) }
    }

    public var body: some View {
        HStack {
            label
            Spacer()
            Button(action: minus) { Text("−") }
            Button(action: plus) { Text("+") }
        }
    }
}

extension Stepper where Label == Text {
    public init<V: Strideable>(_ titleKey: LocalizedStringKey, value: Binding<V>, in bounds: ClosedRange<V>, step: V.Stride = 1) {
        self.init(value: value, in: bounds, step: step) { Text(titleKey) }
    }
    public init<S: StringProtocol, V: Strideable>(_ title: S, value: Binding<V>, in bounds: ClosedRange<V>, step: V.Stride = 1) {
        self.init(value: value, in: bounds, step: step) { Text(title) }
    }
    public init<V: Strideable>(_ titleKey: LocalizedStringKey, value: Binding<V>, step: V.Stride = 1) {
        self.init(value: value, step: step) { Text(titleKey) }
    }
}

public struct ProgressView<Label: View>: View, PrimitiveView {
    public typealias Body = Never
    let fraction: Double?
    let label: Label?
    public init() where Label == EmptyView { fraction = nil; label = nil }
    public init(_ titleKey: LocalizedStringKey) where Label == Text { fraction = nil; label = Text(titleKey) }
    public init<V: BinaryFloatingPoint>(value: V?, total: V = 1) where Label == EmptyView {
        fraction = value.map { total > 0 ? Double($0 / total) : 0 }
        label = nil
    }
    public init<V: BinaryFloatingPoint>(_ titleKey: LocalizedStringKey, value: V?, total: V = 1) where Label == Text {
        fraction = value.map { total > 0 ? Double($0 / total) : 0 }
        label = Text(titleKey)
    }
    public init(@ViewBuilder label: () -> Label) { fraction = nil; self.label = label() }

    package func makeNode(_ ctx: BuildContext) -> Node {
        let bar: Node = fraction.map { ProgressNode(fraction: min(max($0, 0), 1), tint: ctx.env.tint) }
            ?? TextNode("•••", .title2, RGBA(1, 1, 1, 0.6), align: .center, lines: 1)
        guard let label else { return bar }
        return StackNode(axis: .vertical, alignment: 0.5, spacing: 8, [bar, ctx.build(label, "l")])
    }
}

final class ProgressNode: Node {
    let fraction: Double, tint: RGBA
    init(fraction: Double, tint: RGBA) {
        self.fraction = fraction
        self.tint = tint
        super.init()
    }
    package override func measure(_ p: Proposal) -> CGSize { CGSize(width: p.width.flatMap { $0.isFinite ? $0 : nil } ?? 200, height: 6) }
    package override func collect(_ c: Collector) {
        c.op(.shape(.capsule, frame, RGBA(1, 1, 1, 0.2), line: 0))
        c.op(.shape(.capsule, CGRect(x: frame.minX, y: frame.minY, width: frame.width * fraction, height: frame.height), tint, line: 0))
    }
}
