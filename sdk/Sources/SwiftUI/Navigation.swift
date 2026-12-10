// NavigationStack: its root, or the page pushed last in its place, under a bar with the page's
// title and a button back. A NavigationLink pushes, or an app changes the path it gave.

/// A NavigationStack's pages, kept by its window between builds.
@MainActor package final class Navigator {
    /// A page pushed by a link with a destination of its own, not a value on the path.
    struct Page: Hashable {
        let id = UUID()
        let view: AnyView
        static func == (a: Page, b: Page) -> Bool { a.id == b.id }
        func hash(into h: inout Hasher) { h.combine(id) }
    }
    private weak var window: WindowHost?
    init(window: WindowHost?) { self.window = window }

    /// The path, when the app has none of its own.
    var own: [AnyHashable] = []
    var pages: [Page] = []
    var read: (() -> [AnyHashable])?
    var append: ((AnyHashable) -> Void)?
    var removeLast: (() -> Void)?
    /// What each type of value shows, and the page's title: filled in as its views are built.
    var destinations: [ObjectIdentifier: (AnyHashable) -> AnyView] = [:]
    var title: String?

    var path: [AnyHashable] { read?() ?? own }
    /// The page showing: nil for the root.
    var top: AnyHashable? { pages.last.map { AnyHashable($0) } ?? path.last }

    func push(_ value: AnyHashable) {
        if let append { append(value) } else { own.append(value) }
        window?.invalidate()
    }
    func push(view: AnyView) {
        pages.append(Page(view: view))
        window?.invalidate()
    }
    func pop() {
        if !pages.isEmpty { pages.removeLast() } else if !path.isEmpty {
            if let removeLast { removeLast() } else { own.removeLast() }
        }
        window?.invalidate()
    }
    func view(_ value: AnyHashable) -> AnyView? {
        if let p = value.base as? Page { return p.view }
        return destinations[ObjectIdentifier(type(of: value.base))]?(value)
    }
}

/// A path of values of any types.
public struct NavigationPath: Hashable {
    var values: [AnyHashable] = []
    public init() {}
    public init<S: Sequence>(_ s: S) where S.Element: Hashable { values = s.map { AnyHashable($0) } }
    public var count: Int { values.count }
    public var isEmpty: Bool { values.isEmpty }
    public mutating func append<V: Hashable>(_ v: V) { values.append(AnyHashable(v)) }
    public mutating func removeLast(_ k: Int = 1) { values.removeLast(k) }
}

public struct NavigationStack<Data, Root: View>: View, PrimitiveView {
    public typealias Body = Never
    let root: Root
    let hook: @MainActor (Navigator) -> Void

    public init(@ViewBuilder root: () -> Root) where Data == NavigationPath {
        self.root = root()
        hook = { _ in }
    }
    public init(path: Binding<NavigationPath>, @ViewBuilder root: () -> Root) where Data == NavigationPath {
        self.root = root()
        hook = { n in
            n.read = { path.wrappedValue.values }
            n.append = { path.wrappedValue.values.append($0) }
            n.removeLast = { path.wrappedValue.removeLast() }
        }
    }
    public init(path: Binding<Data>, @ViewBuilder root: () -> Root)
    where Data: MutableCollection & RandomAccessCollection & RangeReplaceableCollection, Data.Element: Hashable {
        self.root = root()
        hook = { n in
            n.read = { path.wrappedValue.map { AnyHashable($0) } }
            n.append = { v in if let v = v.base as? Data.Element { path.wrappedValue.append(v) } }
            n.removeLast = {
                let p = path.wrappedValue
                path.wrappedValue = Data(p.dropLast())
            }
        }
    }

    package func makeNode(_ ctx: BuildContext) -> Node {
        let nav = ctx.window.keep(ctx.path + "#nav") { Navigator(window: ctx.window) }
        hook(nav)
        var inner = ctx
        inner.env.navigation = nav
        // the root is built even under a page: it has the destinations, and its state stays
        nav.title = nil
        let home = inner.build(root, "root")
        guard let top = nav.top else { return framed(home, title: nav.title, nav: nil, ctx) }
        nav.title = nil
        let page = nav.view(top).map { inner.build($0, "page:\(top)") } ?? Node()
        return framed(page, title: nav.title, nav: nav, ctx)
    }

    private func framed(_ page: Node, title: String?, nav: Navigator?, _ ctx: BuildContext) -> Node {
        guard title != nil || nav != nil else { return page }
        let bar = ctx.build(NavigationBar(title: title ?? "", back: nav.map { n in { n.pop() } }), "bar")
        let all = FrameNode.Range(fixed: nil, min: nil, ideal: nil, max: .infinity)
        return StackNode(axis: .vertical, alignment: 0, spacing: 0, [bar, FrameNode(w: all, h: all, align: .center, page)])
    }
}

/// A page's title, and the way back.
struct NavigationBar: View {
    let title: String
    let back: (@MainActor () -> Void)?
    var body: some View {
        HStack(spacing: 20) {
            if let back {
                Button(action: back) { Image(systemName: "chevron.left") }
            }
            Text(title).font(.title)
            Spacer()
        }
        .padding(EdgeInsets(top: 20, leading: 24, bottom: 8, trailing: 24))
    }
}

/// Pushes its destination, or its value's, on the NavigationStack it's in.
public struct NavigationLink<Label: View, Destination: View>: View, PrimitiveView {
    public typealias Body = Never
    let label: Label
    let go: (@MainActor (Navigator) -> Void)?

    public init(destination: Destination, @ViewBuilder label: () -> Label) {
        self.label = label()
        go = { $0.push(view: AnyView(destination)) }
    }
    public init(@ViewBuilder destination: () -> Destination, @ViewBuilder label: () -> Label) {
        self.init(destination: destination(), label: label)
    }
    public init<P: Hashable>(value: P?, @ViewBuilder label: () -> Label) where Destination == Never {
        self.label = label()
        go = value.map { v in { $0.push(AnyHashable(v)) } }
    }
    package func makeNode(_ ctx: BuildContext) -> Node {
        let nav = ctx.env.navigation, go = self.go
        return ctx.build(Button(action: { if let nav { go?(nav) } }) { label }.disabled(nav == nil || go == nil), "link")
    }
}

extension NavigationLink where Label == Text {
    public init(_ titleKey: LocalizedStringKey, destination: Destination) { self.init(destination: destination) { Text(titleKey) } }
    public init<S: StringProtocol>(_ title: S, destination: Destination) { self.init(destination: destination) { Text(title) } }
    public init<P: Hashable>(_ titleKey: LocalizedStringKey, value: P?) where Destination == Never { self.init(value: value) { Text(titleKey) } }
    public init<S: StringProtocol, P: Hashable>(_ title: S, value: P?) where Destination == Never { self.init(value: value) { Text(title) } }
}

extension View {
    public func navigationDestination<D: Hashable, C: View>(for data: D.Type, @ViewBuilder destination: @escaping (D) -> C) -> some View {
        node(wrap: { n, ctx in
            ctx.env.navigation?.destinations[ObjectIdentifier(D.self)] = { v in
                guard let d = v.base as? D else { return AnyView(EmptyView()) }
                return AnyView(destination(d))
            }
            return n
        })
    }
    func navigationTitle(string: String) -> some View {
        node(wrap: { n, ctx in
            ctx.env.navigation?.title = string
            return n
        })
    }
    public func navigationTitle(_ title: Text) -> some View { navigationTitle(string: title.string) }
    public func navigationTitle(_ titleKey: LocalizedStringKey) -> some View { navigationTitle(string: titleKey.string) }
    public func navigationTitle<S: StringProtocol>(_ title: S) -> some View { navigationTitle(string: String(title)) }
}

public struct NavigationView<Content: View>: View {
    let content: Content
    public init(@ViewBuilder content: () -> Content) { self.content = content() }
    public var body: some View { NavigationStack { content } }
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
