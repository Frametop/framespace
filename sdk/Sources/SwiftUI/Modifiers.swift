// The view modifiers: layout (padding, frame, offset), paint (background, overlay, foreground,
// glass), text, state and lifecycle. Those with nothing to do on the Frame yet (toolbars,
// ornaments, sheets, animations, accessibility) are accepted and change nothing, so apps build.

extension View {
    // MARK: layout

    public func padding(_ insets: EdgeInsets) -> some View { node(wrap: { n, _ in PaddingNode(insets, n) }) }
    public func padding(_ edges: Edge.Set = .all, _ length: CGFloat? = nil) -> some View {
        let l = Double(length ?? 16)
        return padding(EdgeInsets(top: edges.contains(.top) ? l : 0, leading: edges.contains(.leading) ? l : 0,
                                  bottom: edges.contains(.bottom) ? l : 0, trailing: edges.contains(.trailing) ? l : 0))
    }
    public func padding(_ length: CGFloat) -> some View { padding(.all, length) }
    public func padding3D(_ length: CGFloat) -> some View { padding(.all, length) }

    public func frame(width: CGFloat? = nil, height: CGFloat? = nil, alignment: Alignment = .center) -> some View {
        node(wrap: { n, _ in
            FrameNode(w: .init(fixed: width.map { Double($0) }, min: nil, ideal: nil, max: nil),
                      h: .init(fixed: height.map { Double($0) }, min: nil, ideal: nil, max: nil), align: alignment, n)
        })
    }
    public func frame(minWidth: CGFloat? = nil, idealWidth: CGFloat? = nil, maxWidth: CGFloat? = nil, minHeight: CGFloat? = nil,
                      idealHeight: CGFloat? = nil, maxHeight: CGFloat? = nil, alignment: Alignment = .center) -> some View {
        func d(_ v: CGFloat?) -> Double? { v.map { Double($0) } }
        return node(wrap: { n, _ in
            FrameNode(w: .init(fixed: nil, min: d(minWidth), ideal: d(idealWidth), max: d(maxWidth)),
                      h: .init(fixed: nil, min: d(minHeight), ideal: d(idealHeight), max: d(maxHeight)), align: alignment, n)
        })
    }
    /// visionOS's depth for a view: its 3D content takes the window's depth here.
    public func frame(depth: CGFloat?, alignment: DepthAlignment = .center) -> some View { self }
    public func frame(minDepth: CGFloat? = nil, idealDepth: CGFloat? = nil, maxDepth: CGFloat? = nil, alignment: DepthAlignment = .center) -> some View { self }

    public func offset(x: CGFloat = 0, y: CGFloat = 0) -> some View {
        node(wrap: { n, _ in OffsetNode(dx: Double(x), dy: Double(y), dz: 0, n) })
    }
    public func offset(_ size: CGSize) -> some View { offset(x: size.width, y: size.height) }
    /// Stands it out of the window: a layer of its own, `z` points (millimetres) in front.
    public func offset(z: CGFloat) -> some View { node(wrap: { n, _ in OffsetNode(dx: 0, dy: 0, dz: Double(z), n) }) }

    public func fixedSize() -> some View { node(wrap: { n, _ in FixedNode(horizontal: true, vertical: true, n) }) }
    public func fixedSize(horizontal: Bool, vertical: Bool) -> some View { node(wrap: { n, _ in FixedNode(horizontal: horizontal, vertical: vertical, n) }) }
    public func layoutPriority(_ value: Double) -> some View { node(wrap: { n, _ in n.priority = value; return n }) }
    public func aspectRatio(_ ratio: CGFloat? = nil, contentMode: ContentMode) -> some View {
        node(wrap: { n, _ in AspectNode(ratio: ratio.map { Double($0) }, fill: contentMode == .fill, n) })
    }
    public func aspectRatio(_ size: CGSize, contentMode: ContentMode) -> some View {
        aspectRatio(size.height > 0 ? size.width / size.height : 1, contentMode: contentMode)
    }
    public func scaledToFit() -> some View { aspectRatio(contentMode: .fit) }
    public func scaledToFill() -> some View { aspectRatio(contentMode: .fill) }
    public func zIndex(_ value: Double) -> some View { self }
    public func ignoresSafeArea(_ regions: SafeAreaRegions = .all, edges: Edge.Set = .all) -> some View { self }
    public func id<ID: Hashable>(_ id: ID) -> some View { IDView(content: self, id: AnyHashable(id)) }

    // MARK: paint

    public func background<S: ShapeStyle>(_ style: S, ignoresSafeAreaEdges edges: Edge.Set = .all) -> some View {
        background(alignment: .center) { Rectangle().fill(style) }
    }
    public func background<S: ShapeStyle, T: Shape>(_ style: S, in shape: T, fillStyle: FillStyle = FillStyle()) -> some View {
        background(alignment: .center) { shape.fill(style) }
    }
    public func background<V: View>(alignment: Alignment = .center, @ViewBuilder content: () -> V) -> some View {
        Decorated(content: self, decoration: content(), over: false, alignment: alignment)
    }
    public func background<V: View>(_ view: V, alignment: Alignment = .center) -> some View {
        Decorated(content: self, decoration: view, over: false, alignment: alignment)
    }
    public func overlay<S: ShapeStyle>(_ style: S, ignoresSafeAreaEdges edges: Edge.Set = .all) -> some View {
        overlay(alignment: .center) { Rectangle().fill(style) }
    }
    public func overlay<S: ShapeStyle, T: Shape>(_ style: S, in shape: T, fillStyle: FillStyle = FillStyle()) -> some View {
        overlay(alignment: .center) { shape.fill(style) }
    }
    public func overlay<V: View>(alignment: Alignment = .center, @ViewBuilder content: () -> V) -> some View {
        Decorated(content: self, decoration: content(), over: true, alignment: alignment)
    }
    public func overlay<V: View>(_ view: V, alignment: Alignment = .center) -> some View {
        Decorated(content: self, decoration: view, over: true, alignment: alignment)
    }
    public func border<S: ShapeStyle>(_ style: S, width: CGFloat = 1) -> some View {
        overlay(alignment: .center) { Rectangle().strokeBorder(style, lineWidth: width) }
    }

    /// visionOS's glass behind it: a frosted rounded panel.
    public func glassBackgroundEffect(displayMode: GlassBackgroundDisplayMode = .always) -> some View {
        background(alignment: .center) { RoundedRectangle(cornerRadius: 24).fill(Material.regularMaterial) }
    }
    public func glassBackgroundEffect<T: Shape>(in shape: T, displayMode: GlassBackgroundDisplayMode = .always) -> some View {
        background(alignment: .center) { shape.fill(Material.regularMaterial) }
    }

    public func foregroundStyle<S: ShapeStyle>(_ style: S) -> some View {
        node(env: { $0.foreground = style._paint($0).rgba })
    }
    public func foregroundStyle<S1: ShapeStyle, S2: ShapeStyle>(_ primary: S1, _ secondary: S2) -> some View { foregroundStyle(primary) }
    public func foregroundColor(_ color: Color?) -> some View { node(env: { $0.foreground = color?.rgba }) }
    public func tint(_ color: Color?) -> some View { node(env: { if let color { $0.tint = color.rgba } }) }
    public func tint<S: ShapeStyle>(_ style: S?) -> some View { node(env: { if let style { $0.tint = style._paint($0).rgba } }) }
    public func accentColor(_ color: Color?) -> some View { tint(color) }
    public func opacity(_ opacity: Double) -> some View { node(wrap: { n, _ in OpacityNode(opacity, n) }) }
    public func hidden() -> some View { opacity(0) }

    // MARK: text

    public func font(_ font: Font?) -> some View { node(env: { $0.font = font }) }
    public func fontWeight(_ weight: Font.Weight?) -> some View {
        node(env: { if let weight { $0.font = ($0.font ?? .body).weight(weight) } })
    }
    public func bold(_ on: Bool = true) -> some View { node(env: { if on { $0.font = ($0.font ?? .body).bold() } }) }
    public func italic(_ on: Bool = true) -> some View { node(env: { if on { $0.font = ($0.font ?? .body).italic() } }) }
    public func monospaced(_ on: Bool = true) -> some View { node(env: { if on { $0.font = ($0.font ?? .body).monospaced() } }) }
    public func monospacedDigit() -> some View { self }
    public func fontDesign(_ design: Font.Design?) -> some View {
        node(env: { if let design { var f = $0.font ?? .body; f.design = design; $0.font = f } })
    }
    public func multilineTextAlignment(_ alignment: TextAlignment) -> some View { node(env: { $0.textAlignment = alignment }) }
    public func lineLimit(_ number: Int?) -> some View { node(env: { $0.lineLimit = number }) }
    public func lineLimit(_ number: Int, reservesSpace: Bool) -> some View { lineLimit(number) }
    public func minimumScaleFactor(_ factor: CGFloat) -> some View { self }
    public func truncationMode(_ mode: Text.TruncationMode) -> some View { self }
    public func textCase(_ textCase: Text.Case?) -> some View { self }
    public func lineSpacing(_ spacing: CGFloat) -> some View { self }
    public func kerning(_ kerning: CGFloat) -> some View { self }
    public func textSelection<S>(_ selectability: S) -> some View { self }

    // MARK: state and lifecycle

    public func disabled(_ disabled: Bool) -> some View { node(env: { if disabled { $0.enabled = false } }) }
    public func onAppear(perform action: (@MainActor () -> Void)? = nil) -> some View {
        node(wrap: { n, _ in LifecycleNode(appear: action, n) })
    }
    public func onDisappear(perform action: (@MainActor () -> Void)? = nil) -> some View {
        node(wrap: { n, _ in LifecycleNode(disappear: action, n) })
    }
    public func task(priority: TaskPriority = .userInitiated, _ action: @escaping @MainActor @Sendable () async -> Void) -> some View {
        node(wrap: { n, _ in LifecycleNode(task: action, n) })
    }
    public func task<T: Equatable>(id value: T, priority: TaskPriority = .userInitiated, _ action: @escaping @MainActor @Sendable () async -> Void) -> some View {
        node(wrap: { n, _ in LifecycleNode(task: action, id: AnyHashable(String(describing: value)), n) })
    }
    public func onChange<V: Equatable>(of value: V, initial: Bool = false, _ action: @escaping @MainActor (V, V) -> Void) -> some View {
        node(wrap: { n, ctx in
            let box = ctx.window.keep(ctx.path + "$change") { ChangeBox<V>(value, fresh: true) }
            let old = box.value
            if old != value || (initial && box.fresh) {
                box.value = value
                ctx.window.afterBuild { action(old, value) }
            }
            box.fresh = false
            return n
        })
    }
    public func onChange<V: Equatable>(of value: V, initial: Bool = false, _ action: @escaping @MainActor () -> Void) -> some View {
        onChange(of: value, initial: initial) { (_: V, _: V) in action() }
    }
    @available(*, deprecated, message: "use onChange(of:initial:_:) with two parameters, or none")
    public func onChange<V: Equatable>(of value: V, perform action: @escaping @MainActor (V) -> Void) -> some View {
        onChange(of: value, initial: false) { (_: V, new: V) in action(new) }
    }

    // MARK: accepted, and nothing yet on the Frame

    public func hoverEffect(_ effect: HoverEffect = .automatic, isEnabled: Bool = true) -> some View { self }
    public func hoverEffectDisabled(_ disabled: Bool = true) -> some View { self }
    public func onHover(perform action: @escaping (Bool) -> Void) -> some View { self }
    public func toolbar<C: View>(@ViewBuilder content: () -> C) -> some View { self }
    public func toolbar(_ visibility: Visibility, for bars: ToolbarPlacement...) -> some View { self }
    public func toolbarBackground(_ visibility: Visibility, for bars: ToolbarPlacement...) -> some View { self }
    public func navigationTitle(_ title: Text) -> some View { self }
    public func navigationTitle(_ titleKey: LocalizedStringKey) -> some View { self }
    public func navigationTitle<S: StringProtocol>(_ title: S) -> some View { self }
    public func navigationDestination<D: Hashable, C: View>(for data: D.Type, @ViewBuilder destination: @escaping (D) -> C) -> some View { self }
    public func ornament<C: View>(visibility: Visibility = .automatic, attachmentAnchor: OrnamentAttachmentAnchor,
                                  contentAlignment: Alignment = .center, @ViewBuilder ornament: () -> C) -> some View { self }
    public func sheet<C: View>(isPresented: Binding<Bool>, onDismiss: (() -> Void)? = nil, @ViewBuilder content: @escaping () -> C) -> some View { self }
    public func sheet<Item: Identifiable, C: View>(item: Binding<Item?>, onDismiss: (() -> Void)? = nil,
                                                   @ViewBuilder content: @escaping (Item) -> C) -> some View { self }
    public func popover<C: View>(isPresented: Binding<Bool>, @ViewBuilder content: @escaping () -> C) -> some View { self }
    public func alert<A: View>(_ titleKey: LocalizedStringKey, isPresented: Binding<Bool>, @ViewBuilder actions: () -> A) -> some View { self }
    public func alert<A: View, M: View>(_ titleKey: LocalizedStringKey, isPresented: Binding<Bool>, @ViewBuilder actions: () -> A,
                                        @ViewBuilder message: () -> M) -> some View { self }
    public func confirmationDialog<A: View>(_ titleKey: LocalizedStringKey, isPresented: Binding<Bool>, @ViewBuilder actions: () -> A) -> some View { self }
    public func contentShape<S: Shape>(_ shape: S, eoFill: Bool = false) -> some View { self }
    public func contentShape<S: Shape>(_ kind: ContentShapeKinds, _ shape: S, eoFill: Bool = false) -> some View { self }
    public func clipShape<S: Shape>(_ shape: S, style: FillStyle = FillStyle()) -> some View { self }
    public func clipped(antialiased: Bool = false) -> some View { self }
    public func cornerRadius(_ radius: CGFloat, antialiased: Bool = true) -> some View { self }
    public func shadow(color: Color = .black.opacity(0.33), radius: CGFloat, x: CGFloat = 0, y: CGFloat = 0) -> some View { self }
    public func blur(radius: CGFloat, opaque: Bool = false) -> some View { self }
    public func scaleEffect(_ s: CGFloat, anchor: UnitPoint = .center) -> some View { self }
    public func scaleEffect(x: CGFloat = 1, y: CGFloat = 1, anchor: UnitPoint = .center) -> some View { self }
    public func scaleEffect(x: CGFloat = 1, y: CGFloat = 1, z: CGFloat = 1, anchor: UnitPoint3D = .center) -> some View { self }
    public func rotationEffect(_ angle: Angle, anchor: UnitPoint = .center) -> some View { self }
    public func rotation3DEffect(_ angle: Angle, axis: (x: CGFloat, y: CGFloat, z: CGFloat), anchor: UnitPoint3D = .center) -> some View { self }
    public func transform3DEffect<T>(_ transform: T) -> some View { self }
    public func animation<V: Equatable>(_ animation: Animation?, value: V) -> some View { self }
    public func animation(_ animation: Animation?) -> some View { self }
    public func transition(_ t: AnyTransition) -> some View { self }
    public func contentTransition(_ t: ContentTransition) -> some View { self }
    public func symbolEffect<E>(_ effect: E, options: SymbolEffectOptions = .default, isActive: Bool = true) -> some View { self }
    public func allowsHitTesting(_ enabled: Bool) -> some View { self }
    public func accessibilityLabel(_ label: Text) -> some View { self }
    public func accessibilityLabel(_ label: LocalizedStringKey) -> some View { self }
    public func accessibilityLabel<S: StringProtocol>(_ label: S) -> some View { self }
    public func accessibilityHint(_ hint: LocalizedStringKey) -> some View { self }
    public func accessibilityValue(_ value: LocalizedStringKey) -> some View { self }
    public func accessibilityHidden(_ hidden: Bool) -> some View { self }
    public func accessibilityAddTraits(_ traits: AccessibilityTraits) -> some View { self }
    public func accessibilityElement(children: AccessibilityChildBehavior = .ignore) -> some View { self }
    public func help(_ text: LocalizedStringKey) -> some View { self }
    public func labelStyle<S: LabelStyle>(_ style: S) -> some View { self }
    public func listStyle<S: ListStyle>(_ style: S) -> some View { self }
    public func listRowBackground<V: View>(_ view: V?) -> some View { self }
    public func listRowInsets(_ insets: EdgeInsets?) -> some View { self }
    public func listRowSeparator(_ visibility: Visibility, edges: VerticalEdge.Set = .all) -> some View { self }
    public func pickerStyle<S: PickerStyle>(_ style: S) -> some View { self }
    public func textFieldStyle<S: TextFieldStyle>(_ style: S) -> some View { self }
    public func keyboardShortcut(_ key: KeyEquivalent, modifiers: EventModifiers = .command) -> some View { self }
    public func keyboardShortcut(_ shortcut: KeyboardShortcut?) -> some View { self }
    public func onSubmit(of triggers: SubmitTriggers = .text, _ action: @escaping () -> Void) -> some View { self }
    public func preferredColorScheme(_ scheme: ColorScheme?) -> some View { self }
    public func persistentSystemOverlays(_ visibility: Visibility) -> some View { self }
    public func upperLimbVisibility(_ visibility: Visibility) -> some View { self }
    public func supportedVolumeViewpoints(_ viewpoints: SquareAzimuth.Set) -> some View { self }
    public func handlesExternalEvents(preferring: Set<String>, allowing: Set<String>) -> some View { self }
    public func presentationDetents(_ detents: Set<PresentationDetent>) -> some View { self }
    public func scrollContentBackground(_ visibility: Visibility) -> some View { self }
    public func scrollIndicators(_ visibility: ScrollIndicatorVisibility, axes: Axis.Set = [.vertical, .horizontal]) -> some View { self }
    public func coordinateSpace(_ space: NamedCoordinateSpace) -> some View { self }
    public func coordinateSpace<K: Hashable>(name: K) -> some View { self }
}

/// .background and .overlay with views.
struct Decorated<Content: View, Decoration: View>: View, PrimitiveView {
    typealias Body = Never
    let content: Content, decoration: Decoration, over: Bool, alignment: Alignment
    func makeNode(_ ctx: BuildContext) -> Node {
        var d = ctx
        d.axis = nil
        return DecorationNode(content: ctx.build(content, "c"), decoration: d.build(decoration, "d"), over: over, align: alignment)
    }
}

/// .id(_:): a new id is a new view, its state started afresh.
struct IDView<Content: View>: View, PrimitiveView {
    typealias Body = Never
    let content: Content, id: AnyHashable
    func makeNode(_ ctx: BuildContext) -> Node { ctx.build(content, "id:\(id)") }
}

final class ChangeBox<V> {
    var value: V
    var fresh: Bool
    init(_ value: V, fresh: Bool) {
        self.value = value
        self.fresh = fresh
    }
}

/// .fixedSize(): its child at its ideal size along the axes asked.
final class FixedNode: Node {
    let horizontal: Bool, vertical: Bool
    init(horizontal: Bool, vertical: Bool, _ child: Node) {
        self.horizontal = horizontal
        self.vertical = vertical
        super.init(child)
    }
    private func inner(_ p: Proposal) -> Proposal { Proposal(width: horizontal ? nil : p.width, height: vertical ? nil : p.height) }
    package override func measure(_ p: Proposal) -> CGSize { children[0].size(inner(p)) }
    package override func place(_ f: CGRect) {
        frame = f
        children[0].place(Alignment.center.place(children[0].size(inner(Proposal(f.size))), in: f))
    }
}

/// .aspectRatio: its child proposed the largest size of that ratio that fits (or fills).
final class AspectNode: Node {
    let ratio: Double?, fill: Bool
    init(ratio: Double?, fill: Bool, _ child: Node) {
        self.ratio = ratio
        self.fill = fill
        super.init(child)
    }
    private func fit(_ p: Proposal) -> Proposal {
        let ideal = children[0].size(.ideal)
        let r = ratio ?? (ideal.height > 0 ? Double(ideal.width / ideal.height) : 1)
        guard let w = p.width, let h = p.height, w.isFinite, h.isFinite else {
            if let w = p.width, w.isFinite { return Proposal(width: w, height: w / r) }
            if let h = p.height, h.isFinite { return Proposal(width: h * r, height: h) }
            return Proposal(width: Double(ideal.width), height: Double(ideal.width) / r)
        }
        let byWidth = Proposal(width: w, height: w / r), byHeight = Proposal(width: h * r, height: h)
        return (w / r <= h) != fill ? byWidth : byHeight
    }
    package override func measure(_ p: Proposal) -> CGSize { children[0].size(fit(p)) }
    package override func place(_ f: CGRect) {
        frame = f
        children[0].place(Alignment.center.place(children[0].size(fit(Proposal(f.size))), in: f))
    }
}

// MARK: the types the accepted modifiers take

public enum ContentMode: Hashable, Sendable { case fit, fill }
public struct SafeAreaRegions: OptionSet, Sendable {
    public let rawValue: Int
    public init(rawValue: Int) { self.rawValue = rawValue }
    public static let container = SafeAreaRegions(rawValue: 1), keyboard = SafeAreaRegions(rawValue: 2), all = SafeAreaRegions(rawValue: 3)
}
public enum GlassBackgroundDisplayMode: Sendable { case always, implicit, never }
public struct HoverEffect: Sendable {
    public static let automatic = HoverEffect(), highlight = HoverEffect(), lift = HoverEffect()
}
public struct ToolbarPlacement: Sendable {
    public static let automatic = ToolbarPlacement(), bottomOrnament = ToolbarPlacement(), navigationBar = ToolbarPlacement()
}
public struct OrnamentAttachmentAnchor: Sendable {
    public static func scene(_ alignment: UnitPoint) -> OrnamentAttachmentAnchor { OrnamentAttachmentAnchor() }
    public static func parent(_ alignment: UnitPoint) -> OrnamentAttachmentAnchor { OrnamentAttachmentAnchor() }
}
public struct UnitPoint3D: Hashable, Sendable {
    public var x: Double, y: Double, z: Double
    public init(x: Double = 0, y: Double = 0, z: Double = 0) { self.x = x; self.y = y; self.z = z }
    public static let center = UnitPoint3D(x: 0.5, y: 0.5, z: 0.5)
}
public struct ContentShapeKinds: OptionSet, Sendable {
    public let rawValue: Int
    public init(rawValue: Int) { self.rawValue = rawValue }
    public static let interaction = ContentShapeKinds(rawValue: 1), hoverEffect = ContentShapeKinds(rawValue: 2)
}
public struct Animation: Hashable, Sendable {
    public static let `default` = Animation(), linear = Animation(), easeIn = Animation(), easeOut = Animation(), easeInOut = Animation()
    public static let spring = Animation(), bouncy = Animation(), smooth = Animation(), snappy = Animation(), interactiveSpring = Animation()
    public static func linear(duration: Double) -> Animation { Animation() }
    public static func easeIn(duration: Double) -> Animation { Animation() }
    public static func easeOut(duration: Double) -> Animation { Animation() }
    public static func easeInOut(duration: Double) -> Animation { Animation() }
    public static func spring(response: Double = 0.5, dampingFraction: Double = 0.825, blendDuration: Double = 0) -> Animation { Animation() }
    public static func spring(duration: Double, bounce: Double = 0, blendDuration: Double = 0) -> Animation { Animation() }
    public func delay(_ d: Double) -> Animation { self }
    public func speed(_ s: Double) -> Animation { self }
    public func repeatForever(autoreverses: Bool = true) -> Animation { self }
    public func repeatCount(_ n: Int, autoreverses: Bool = true) -> Animation { self }
}
/// Changes made in `body` show at once: there are no animations yet.
@MainActor public func withAnimation<R>(_ animation: Animation? = .default, _ body: () throws -> R) rethrows -> R { try body() }
public struct AnyTransition: Sendable {
    public static let opacity = AnyTransition(), scale = AnyTransition(), slide = AnyTransition(), identity = AnyTransition()
    public static func move(edge: Edge) -> AnyTransition { AnyTransition() }
    public static func scale(scale: CGFloat, anchor: UnitPoint = .center) -> AnyTransition { AnyTransition() }
    public func combined(with other: AnyTransition) -> AnyTransition { self }
}
public struct ContentTransition: Sendable {
    public static let identity = ContentTransition(), opacity = ContentTransition(), interpolate = ContentTransition()
    public static func numericText(countsDown: Bool = false) -> ContentTransition { ContentTransition() }
}
public struct SymbolEffectOptions: Sendable {
    public static let `default` = SymbolEffectOptions()
    public static func `repeat`(_ count: Int) -> SymbolEffectOptions { SymbolEffectOptions() }
}
public struct AccessibilityTraits: OptionSet, Sendable {
    public let rawValue: Int
    public init(rawValue: Int) { self.rawValue = rawValue }
    public static let isButton = AccessibilityTraits(rawValue: 1), isHeader = AccessibilityTraits(rawValue: 2)
}
public enum AccessibilityChildBehavior: Sendable { case ignore, contain, combine }
public protocol LabelStyle {}
public struct DefaultLabelStyle: LabelStyle { public init() {} }
public struct IconOnlyLabelStyle: LabelStyle { public init() {} }
public struct TitleOnlyLabelStyle: LabelStyle { public init() {} }
public struct TitleAndIconLabelStyle: LabelStyle { public init() {} }
extension LabelStyle where Self == IconOnlyLabelStyle { public static var iconOnly: IconOnlyLabelStyle { .init() } }
extension LabelStyle where Self == TitleOnlyLabelStyle { public static var titleOnly: TitleOnlyLabelStyle { .init() } }
extension LabelStyle where Self == TitleAndIconLabelStyle { public static var titleAndIcon: TitleAndIconLabelStyle { .init() } }
public protocol ListStyle {}
public struct InsetGroupedListStyle: ListStyle { public init() {} }
public struct PlainListStyle: ListStyle { public init() {} }
extension ListStyle where Self == InsetGroupedListStyle { public static var insetGrouped: InsetGroupedListStyle { .init() } }
extension ListStyle where Self == PlainListStyle { public static var plain: PlainListStyle { .init() } }
public protocol PickerStyle {}
public struct SegmentedPickerStyle: PickerStyle { public init() {} }
public struct MenuPickerStyle: PickerStyle { public init() {} }
extension PickerStyle where Self == SegmentedPickerStyle { public static var segmented: SegmentedPickerStyle { .init() } }
extension PickerStyle where Self == MenuPickerStyle { public static var menu: MenuPickerStyle { .init() } }
public protocol TextFieldStyle {}
public struct RoundedBorderTextFieldStyle: TextFieldStyle { public init() {} }
extension TextFieldStyle where Self == RoundedBorderTextFieldStyle { public static var roundedBorder: RoundedBorderTextFieldStyle { .init() } }
public struct VerticalEdge: Sendable {
    public struct Set: OptionSet, Sendable {
        public let rawValue: Int
        public init(rawValue: Int) { self.rawValue = rawValue }
        public static let top = Set(rawValue: 1), bottom = Set(rawValue: 2), all = Set(rawValue: 3)
    }
}
public struct KeyEquivalent: ExpressibleByExtendedGraphemeClusterLiteral, Sendable {
    public init(extendedGraphemeClusterLiteral: Character) {}
    public init(_ c: Character) {}
    public static let `return` = KeyEquivalent("\r"), escape = KeyEquivalent("\u{1b}"), space = KeyEquivalent(" ")
}
public struct EventModifiers: OptionSet, Sendable {
    public let rawValue: Int
    public init(rawValue: Int) { self.rawValue = rawValue }
    public static let command = EventModifiers(rawValue: 1), shift = EventModifiers(rawValue: 2), option = EventModifiers(rawValue: 4)
}
public struct KeyboardShortcut: Sendable {
    public static let defaultAction = KeyboardShortcut(), cancelAction = KeyboardShortcut()
}
public struct SubmitTriggers: OptionSet, Sendable {
    public let rawValue: Int
    public init(rawValue: Int) { self.rawValue = rawValue }
    public static let text = SubmitTriggers(rawValue: 1)
}
public struct SquareAzimuth: Sendable {
    public struct Set: OptionSet, Sendable {
        public let rawValue: Int
        public init(rawValue: Int) { self.rawValue = rawValue }
        public static let front = Set(rawValue: 1), all = Set(rawValue: 15)
    }
}
public struct PresentationDetent: Hashable, Sendable {
    public static let medium = PresentationDetent(), large = PresentationDetent()
}
public struct ScrollIndicatorVisibility: Sendable {
    public static let automatic = ScrollIndicatorVisibility(), visible = ScrollIndicatorVisibility(), hidden = ScrollIndicatorVisibility()
}
extension Text {
    public enum TruncationMode: Sendable { case head, middle, tail }
    public enum Case: Sendable { case uppercase, lowercase }
}
