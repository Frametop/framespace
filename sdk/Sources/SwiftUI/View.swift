// Views and how they're put together: the View protocol, @ViewBuilder, and the containers it
// builds (tuples, conditionals, ForEach, AnyView). A view is built into a Node (Node.swift) each
// time its window lays out; built-in views are primitives that make their node directly.

@MainActor @preconcurrency public protocol View {
    associatedtype Body: View
    @ViewBuilder @MainActor @preconcurrency var body: Body { get }
}

extension Never: View {
    public typealias Body = Never
    public var body: Never { fatalError("Never has no body") }
}

/// A built-in view: it makes its node itself, and has no body.
@MainActor package protocol PrimitiveView {
    func makeNode(_ ctx: BuildContext) -> Node
}

extension View where Body == Never {
    public var body: Never { fatalError("\(Self.self) is a built-in view, with no body") }
}

@resultBuilder public enum ViewBuilder {
    public static func buildBlock() -> EmptyView { EmptyView() }
    public static func buildBlock<Content: View>(_ content: Content) -> Content { content }
    public static func buildBlock<each Content: View>(_ content: repeat each Content) -> TupleView<repeat each Content> {
        TupleView(repeat each content)
    }
    public static func buildExpression<Content: View>(_ content: Content) -> Content { content }
    public static func buildIf<Content: View>(_ content: Content?) -> Content? { content }
    public static func buildOptional<Content: View>(_ content: Content?) -> Content? { content }
    public static func buildEither<T: View, F: View>(first: T) -> _ConditionalContent<T, F> { _ConditionalContent(.first(first)) }
    public static func buildEither<T: View, F: View>(second: F) -> _ConditionalContent<T, F> { _ConditionalContent(.second(second)) }
    public static func buildLimitedAvailability<Content: View>(_ content: Content) -> AnyView { AnyView(content) }
}

public struct EmptyView: View, PrimitiveView {
    public typealias Body = Never
    public init() {}
    package func makeNode(_ ctx: BuildContext) -> Node { Node() }
}

public struct TupleView<each Content: View>: View, PrimitiveView {
    public typealias Body = Never
    public var value: (repeat each Content)
    public init(_ value: repeat each Content) { self.value = (repeat each value) }
    package func makeNode(_ ctx: BuildContext) -> Node {
        let group = GroupNode()
        var i = 0
        for child in repeat each value {
            group.add(ctx.build(child, "\(i)"))
            i += 1
        }
        return group
    }
}

public struct _ConditionalContent<TrueContent: View, FalseContent: View>: View, PrimitiveView {
    public typealias Body = Never
    enum Storage {
        case first(TrueContent)
        case second(FalseContent)
    }
    let storage: Storage
    init(_ s: Storage) { storage = s }
    package func makeNode(_ ctx: BuildContext) -> Node {
        switch storage {
        case .first(let v): return ctx.build(v, "t")
        case .second(let v): return ctx.build(v, "f")
        }
    }
}

extension Optional: View where Wrapped: View {
    public typealias Body = Never
}

extension Optional: PrimitiveView where Wrapped: View {
    package func makeNode(_ ctx: BuildContext) -> Node {
        if let v = self { return ctx.build(v, "?") }
        return Node()
    }
}

public struct AnyView: View, PrimitiveView {
    public typealias Body = Never
    let make: @MainActor (BuildContext) -> Node
    let type: String
    public init<V: View>(_ view: V) {
        make = { $0.build(view, "any") }
        type = "\(V.self)"
    }
    public init<V: View>(erasing view: V) { self.init(view) }
    package func makeNode(_ ctx: BuildContext) -> Node { make(ctx.child(type)) }
}

public struct Group<Content: View>: View, PrimitiveView {
    public typealias Body = Never
    let content: Content
    public init(@ViewBuilder content: () -> Content) { self.content = content() }
    package func makeNode(_ ctx: BuildContext) -> Node { ctx.build(content, "g") }
}

public struct ForEach<Data: RandomAccessCollection, ID: Hashable, Content: View>: View, PrimitiveView {
    public typealias Body = Never
    public var data: Data
    public var content: (Data.Element) -> Content
    let id: (Data.Element) -> ID

    public init(_ data: Data, id: KeyPath<Data.Element, ID>, @ViewBuilder content: @escaping (Data.Element) -> Content) {
        self.data = data
        self.content = content
        self.id = { $0[keyPath: id] }
    }

    package func makeNode(_ ctx: BuildContext) -> Node {
        let group = GroupNode()
        for element in data {
            let n = ctx.build(content(element), "#\(id(element))")
            if ctx.env.tagging, !(n is TagNode), !(n is GroupNode) {
                let t = TagNode(AnyHashable(id(element)), n)
                t.path = n.path
                group.add(t)
            } else {
                group.add(n)
            }
        }
        return group
    }
}

extension ForEach where Data.Element: Identifiable, ID == Data.Element.ID {
    public init(_ data: Data, @ViewBuilder content: @escaping (Data.Element) -> Content) {
        self.init(data, id: \.id, content: content)
    }
}

extension ForEach where Data == Range<Int>, ID == Int {
    public init(_ data: Range<Int>, @ViewBuilder content: @escaping (Int) -> Content) {
        self.init(data, id: \.self, content: content)
    }
}

extension ForEach where Data == ClosedRange<Int>, ID == Int {
    public init(_ data: ClosedRange<Int>, @ViewBuilder content: @escaping (Int) -> Content) {
        self.init(data, id: \.self, content: content)
    }
}

// MARK: modifiers

@MainActor @preconcurrency public protocol ViewModifier {
    associatedtype Body: View
    typealias Content = _ViewModifier_Content<Self>
    @ViewBuilder @MainActor @preconcurrency func body(content: Content) -> Body
}

/// A built-in modifier: it makes its node from its content's.
@MainActor package protocol PrimitiveModifier {
    func makeNode(content: (BuildContext) -> Node, _ ctx: BuildContext) -> Node
}

extension ViewModifier where Body == Never {
    public func body(content: Content) -> Never { fatalError("\(Self.self) is a built-in modifier, with no body") }
}

/// What a custom modifier's body gets: the view it modifies.
public struct _ViewModifier_Content<Modifier: ViewModifier>: View, PrimitiveView {
    public typealias Body = Never
    let make: @MainActor (BuildContext) -> Node
    package func makeNode(_ ctx: BuildContext) -> Node { make(ctx) }
}

public struct ModifiedContent<Content, Modifier> {
    public var content: Content
    public var modifier: Modifier
    public init(content: Content, modifier: Modifier) { self.content = content; self.modifier = modifier }
}

extension ModifiedContent: View, PrimitiveView where Content: View, Modifier: ViewModifier {
    public typealias Body = Never
    package func makeNode(_ ctx: BuildContext) -> Node {
        let content = self.content
        let build: @MainActor (BuildContext) -> Node = { $0.build(content, "c") }
        if let p = modifier as? PrimitiveModifier { return p.makeNode(content: build, ctx) }
        let m = ctx.child("m")
        m.window.inject(modifier, m)
        return m.build(modifier.body(content: _ViewModifier_Content(make: build)), "b")
    }
}

extension View {
    public func modifier<M: ViewModifier>(_ m: M) -> ModifiedContent<Self, M> { ModifiedContent(content: self, modifier: m) }
}

/// A modifier made of a closure on the node and the context (most of the built-in ones).
package struct NodeModifier: ViewModifier, PrimitiveModifier {
    package typealias Body = Never
    let env: (@MainActor (inout EnvironmentValues) -> Void)?
    let wrap: (@MainActor (Node, BuildContext) -> Node)?
    package init(env: (@MainActor (inout EnvironmentValues) -> Void)? = nil, wrap: (@MainActor (Node, BuildContext) -> Node)? = nil) {
        self.env = env
        self.wrap = wrap
    }
    package func makeNode(content: (BuildContext) -> Node, _ ctx: BuildContext) -> Node {
        var inner = ctx
        if let env { env(&inner.env) }
        let node = content(inner)
        return wrap?(node, inner) ?? node
    }
}

extension View {
    package func node(env: (@MainActor (inout EnvironmentValues) -> Void)? = nil, wrap: (@MainActor (Node, BuildContext) -> Node)? = nil) -> some View {
        modifier(NodeModifier(env: env, wrap: wrap))
    }
}
