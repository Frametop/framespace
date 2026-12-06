// Stacks and containers. Scrolling, navigation and tabs aren't here yet: a ScrollView lays its
// content out at full length, a NavigationStack shows its root, and a TabView its first tab.

public struct VStack<Content: View>: View, PrimitiveView {
    public typealias Body = Never
    let alignment: HorizontalAlignment, spacing: CGFloat?, content: Content
    public init(alignment: HorizontalAlignment = .center, spacing: CGFloat? = nil, @ViewBuilder content: () -> Content) {
        self.alignment = alignment
        self.spacing = spacing
        self.content = content()
    }
    package func makeNode(_ ctx: BuildContext) -> Node {
        var c = ctx
        c.axis = .vertical
        return StackNode(axis: .vertical, alignment: alignment.f, spacing: spacing.map { Double($0) }, [c.build(content, "s")])
    }
}

public struct HStack<Content: View>: View, PrimitiveView {
    public typealias Body = Never
    let alignment: VerticalAlignment, spacing: CGFloat?, content: Content
    public init(alignment: VerticalAlignment = .center, spacing: CGFloat? = nil, @ViewBuilder content: () -> Content) {
        self.alignment = alignment
        self.spacing = spacing
        self.content = content()
    }
    package func makeNode(_ ctx: BuildContext) -> Node {
        var c = ctx
        c.axis = .horizontal
        return StackNode(axis: .horizontal, alignment: alignment.f, spacing: spacing.map { Double($0) }, [c.build(content, "s")])
    }
}

public struct ZStack<Content: View>: View, PrimitiveView {
    public typealias Body = Never
    let alignment: Alignment, content: Content
    public init(alignment: Alignment = .center, @ViewBuilder content: () -> Content) {
        self.alignment = alignment
        self.content = content()
    }
    package func makeNode(_ ctx: BuildContext) -> Node {
        var c = ctx
        c.axis = nil
        return OverNode(alignment, [c.build(content, "s")])
    }
}

public typealias LazyVStack = VStack
public typealias LazyHStack = HStack

public struct Spacer: View, PrimitiveView {
    public typealias Body = Never
    let minLength: CGFloat?
    public init(minLength: CGFloat? = nil) { self.minLength = minLength }
    package func makeNode(_ ctx: BuildContext) -> Node { SpacerNode(axis: ctx.axis, minLength: minLength.map { Double($0) }) }
}

public struct Divider: View, PrimitiveView {
    public typealias Body = Never
    public init() {}
    package func makeNode(_ ctx: BuildContext) -> Node { DividerNode(across: ctx.axis == .horizontal ? .vertical : .horizontal) }
}

/// A hairline across its stack.
final class DividerNode: Node {
    let across: Axis
    init(across: Axis) {
        self.across = across
        super.init()
    }
    package override func measure(_ p: Proposal) -> CGSize {
        func long(_ v: Double?) -> Double { v.flatMap { $0.isFinite ? $0 : nil } ?? 0 }
        return across == .horizontal ? CGSize(width: long(p.width), height: 1) : CGSize(width: 1, height: long(p.height))
    }
    package override func collect(_ c: Collector) { c.op(.shape(.rect, frame, RGBA(1, 1, 1, 0.2), line: 0)) }
}

/// Content laid out at its full length along `axis`, from the top leading corner.
final class ScrollNode: Node {
    let axis: Axis
    init(axis: Axis, _ child: Node) {
        self.axis = axis
        super.init(child)
    }
    private func inner(_ p: Proposal) -> Proposal {
        axis == .vertical ? Proposal(width: p.width, height: nil) : Proposal(width: nil, height: p.height)
    }
    package override func measure(_ p: Proposal) -> CGSize {
        let s = children[0].size(inner(p))
        return CGSize(width: p.width.flatMap { $0.isFinite ? $0 : nil } ?? Double(s.width), height: p.height.flatMap { $0.isFinite ? $0 : nil } ?? Double(s.height))
    }
    package override func place(_ f: CGRect) {
        frame = f
        let s = children[0].size(inner(Proposal(f.size)))
        children[0].place(Alignment(horizontal: axis == .vertical ? .center : .leading, vertical: .top).place(s, in: f))
    }
}

public struct ScrollView<Content: View>: View, PrimitiveView {
    public typealias Body = Never
    let axis: Axis, content: Content
    public init(_ axes: Axis.Set = .vertical, showsIndicators: Bool = true, @ViewBuilder content: () -> Content) {
        axis = axes.contains(.horizontal) && !axes.contains(.vertical) ? .horizontal : .vertical
        self.content = content()
    }
    package func makeNode(_ ctx: BuildContext) -> Node {
        var c = ctx
        c.axis = axis
        let inner = c.build(content, "s")
        let stack = StackNode(axis: axis, alignment: 0.5, spacing: nil, [inner])
        return ScrollNode(axis: axis, stack)
    }
}

/// Rows on a glass panel, one under another with lines between (List and Form).
final class RowsNode: Node {
    init(_ rows: [Node]) {
        var items: [Node] = []
        for (i, r) in rows.enumerated() {
            if i > 0 { items.append(DividerNode(across: .horizontal)) }
            items.append(PaddingNode(EdgeInsets(top: 12, leading: 20, bottom: 12, trailing: 20), FrameNode(
                w: .init(fixed: nil, min: nil, ideal: nil, max: .infinity), h: .init(fixed: nil, min: nil, ideal: nil, max: nil), align: .leading, r)))
        }
        super.init(StackNode(axis: .vertical, alignment: 0, spacing: 0, items))
    }
    package override func collect(_ c: Collector) {
        c.op(.shape(.rounded(20), frame, RGBA(1, 1, 1, 0.06), line: 0))
        super.collect(c)
    }
}

/// The rows of a List or a Form: each Section on a panel of its own, under its header.
@MainActor func rows(_ n: Node) -> Node {
    let items = (n as? GroupNode)?.children ?? [n]
    var out: [Node] = []
    var loose: [Node] = []
    func flush() {
        if !loose.isEmpty { out.append(RowsNode(loose)) }
        loose = []
    }
    for i in items {
        if let s = i as? SectionNode {
            flush()
            out.append(s)
        } else {
            loose.append(i)
        }
    }
    flush()
    return ScrollNode(axis: .vertical, PaddingNode(EdgeInsets(top: 0, leading: 24, bottom: 24, trailing: 24), StackNode(axis: .vertical, alignment: 0.5, spacing: 24, out)))
}

public struct List<SelectionValue: Hashable, Content: View>: View, PrimitiveView {
    public typealias Body = Never
    let content: Content
    public init(@ViewBuilder content: () -> Content) where SelectionValue == Never { self.content = content() }
    public init(selection: Binding<SelectionValue?>?, @ViewBuilder content: () -> Content) { self.content = content() }
    public init(selection: Binding<Set<SelectionValue>>?, @ViewBuilder content: () -> Content) { self.content = content() }
    package func makeNode(_ ctx: BuildContext) -> Node { rows(ctx.build(content, "s")) }
}

extension List {
    public init<Data: RandomAccessCollection, RowContent: View>(_ data: Data, @ViewBuilder rowContent: @escaping (Data.Element) -> RowContent)
    where Content == ForEach<Data, Data.Element.ID, RowContent>, Data.Element: Identifiable, SelectionValue == Never {
        content = ForEach(data, content: rowContent)
    }
    public init<Data: RandomAccessCollection, ID: Hashable, RowContent: View>(_ data: Data, id: KeyPath<Data.Element, ID>,
                                                                           @ViewBuilder rowContent: @escaping (Data.Element) -> RowContent)
    where Content == ForEach<Data, ID, RowContent>, SelectionValue == Never {
        content = ForEach(data, id: id, content: rowContent)
    }
}

public struct Form<Content: View>: View, PrimitiveView {
    public typealias Body = Never
    let content: Content
    public init(@ViewBuilder content: () -> Content) { self.content = content() }
    package func makeNode(_ ctx: BuildContext) -> Node { rows(ctx.build(content, "s")) }
}

final class SectionNode: Node {}

public struct Section<Parent: View, Content: View, Footer: View>: View, PrimitiveView {
    public typealias Body = Never
    let header: Parent?, content: Content, footer: Footer?
    public init(@ViewBuilder content: () -> Content, @ViewBuilder header: () -> Parent, @ViewBuilder footer: () -> Footer) {
        self.content = content()
        self.header = header()
        self.footer = footer()
    }
    package func makeNode(_ ctx: BuildContext) -> Node {
        var items: [Node] = []
        var small = ctx
        small.env.font = .subheadline
        small.env.foreground = RGBA(1, 1, 1, 0.6)
        if let header { items.append(PaddingNode(EdgeInsets(top: 0, leading: 20, bottom: 0, trailing: 0), small.build(header, "h"))) }
        let inner = ctx.build(content, "s")
        items.append(RowsNode((inner as? GroupNode)?.children ?? [inner]))
        if let footer { items.append(PaddingNode(EdgeInsets(top: 0, leading: 20, bottom: 0, trailing: 0), small.build(footer, "f"))) }
        let s = SectionNode(StackNode(axis: .vertical, alignment: 0, spacing: 8, items))
        return s
    }
}

extension Section where Parent == EmptyView, Footer == EmptyView {
    public init(@ViewBuilder content: () -> Content) {
        self.content = content()
        header = nil
        footer = nil
    }
}

extension Section where Parent == Text, Footer == EmptyView {
    public init(_ titleKey: LocalizedStringKey, @ViewBuilder content: () -> Content) {
        self.content = content()
        header = Text(titleKey)
        footer = nil
    }
    public init<S: StringProtocol>(_ title: S, @ViewBuilder content: () -> Content) {
        self.content = content()
        header = Text(title)
        footer = nil
    }
}

extension Section where Footer == EmptyView {
    public init(@ViewBuilder content: () -> Content, @ViewBuilder header: () -> Parent) {
        self.content = content()
        self.header = header()
        footer = nil
    }
    public init(header: Parent, @ViewBuilder content: () -> Content) {
        self.content = content()
        self.header = header
        footer = nil
    }
}

// MARK: navigation and tabs

public struct NavigationStack<Root: View>: View {
    let root: Root
    public init(@ViewBuilder root: () -> Root) { self.root = root() }
    public init<P>(path: Binding<P>, @ViewBuilder root: () -> Root) { self.root = root() }
    public var body: some View { root }
}

public struct NavigationView<Content: View>: View {
    let content: Content
    public init(@ViewBuilder content: () -> Content) { self.content = content() }
    public var body: some View { content }
}

public struct NavigationSplitView<Sidebar: View, Detail: View>: View {
    let sidebar: Sidebar, detail: Detail
    public init(@ViewBuilder sidebar: () -> Sidebar, @ViewBuilder detail: () -> Detail) {
        self.sidebar = sidebar()
        self.detail = detail()
    }
    public var body: some View {
        HStack(spacing: 0) {
            sidebar.frame(width: 320)
            Divider()
            detail.frame(maxWidth: .infinity, maxHeight: .infinity)
        }
    }
}

/// A link that would push its destination: it shows its label.
public struct NavigationLink<Label: View, Destination: View>: View {
    let label: Label
    public init(destination: Destination, @ViewBuilder label: () -> Label) { self.label = label() }
    public init(@ViewBuilder destination: () -> Destination, @ViewBuilder label: () -> Label) { self.label = label() }
    public init<P: Hashable>(value: P?, @ViewBuilder label: () -> Label) where Destination == Never { self.label = label() }
    public var body: some View { label }
}

extension NavigationLink where Label == Text {
    public init(_ titleKey: LocalizedStringKey, destination: Destination) { self.init(destination: destination) { Text(titleKey) } }
    public init<S: StringProtocol>(_ title: S, destination: Destination) { self.init(destination: destination) { Text(title) } }
}

public struct TabView<SelectionValue: Hashable, Content: View>: View, PrimitiveView {
    public typealias Body = Never
    let content: Content
    public init(@ViewBuilder content: () -> Content) where SelectionValue == Int { self.content = content() }
    public init(selection: Binding<SelectionValue>?, @ViewBuilder content: () -> Content) { self.content = content() }
    package func makeNode(_ ctx: BuildContext) -> Node {
        let n = ctx.build(content, "s")
        return (n as? GroupNode)?.children.first ?? n
    }
}

// MARK: geometry

public struct GeometryProxy {
    public let size: CGSize
    let origin: CGPoint
    public var safeAreaInsets: EdgeInsets { EdgeInsets() }
    public func frame(in space: some CoordinateSpaceProtocol) -> CGRect { CGRect(origin: origin, size: size) }
    public func frame(in space: CoordinateSpace) -> CGRect { CGRect(origin: origin, size: size) }
}

public struct GeometryProxy3D {
    public let size: Size3D
    public func frame(in space: some CoordinateSpace3D) -> Rect3D { Rect3D(origin: .zero, size: size) }
}

public struct GeometryReader<Content: View>: View, PrimitiveView {
    public typealias Body = Never
    let content: (GeometryProxy) -> Content
    public init(@ViewBuilder content: @escaping (GeometryProxy) -> Content) { self.content = content }
    package func makeNode(_ ctx: BuildContext) -> Node {
        let content = self.content
        return LateNode { f in ctx.build(content(GeometryProxy(size: f.size, origin: f.origin)), "g") }
    }
}

public struct GeometryReader3D<Content: View>: View, PrimitiveView {
    public typealias Body = Never
    let content: (GeometryProxy3D) -> Content
    public init(@ViewBuilder content: @escaping (GeometryProxy3D) -> Content) { self.content = content }
    package func makeNode(_ ctx: BuildContext) -> Node {
        let content = self.content
        let depth = ctx.window.size.depth * pointsPerMeter
        return LateNode { f in ctx.build(content(GeometryProxy3D(size: Size3D(width: Double(f.width), height: Double(f.height), depth: depth))), "g") }
    }
}

/// A view built once its size is known (GeometryReader): it takes all it's offered, and puts
/// its content at its top leading corner.
final class LateNode: Node {
    let make: @MainActor (CGRect) -> Node
    init(_ make: @escaping @MainActor (CGRect) -> Node) {
        self.make = make
        super.init()
    }
    package override func measure(_ p: Proposal) -> CGSize {
        CGSize(width: p.width.flatMap { $0.isFinite ? $0 : nil } ?? 10, height: p.height.flatMap { $0.isFinite ? $0 : nil } ?? 10)
    }
    package override func place(_ f: CGRect) {
        frame = f
        let child = make(f)
        children = [child]
        child.place(Alignment.topLeading.place(child.size(Proposal(f.size)), in: f))
    }
}
