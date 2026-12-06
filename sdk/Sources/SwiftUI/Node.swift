// The layout tree a window's views build into: SwiftUI's layout, done the way its documentation
// describes it. A parent proposes a size, the child says how big it will be, and the parent
// places it. Sizes and frames are points in the window, y down from its top left.

/// A proposed size: nil asks for the ideal size, .infinity for the largest.
package struct Proposal: Hashable {
    package var width: Double?
    package var height: Double?
    package init(width: Double?, height: Double?) { self.width = width; self.height = height }
    package init(_ size: CGSize) { width = Double(size.width); height = Double(size.height) }
    package static let ideal = Proposal(width: nil, height: nil)
    package static let zero = Proposal(width: 0, height: 0)
    package static let infinity = Proposal(width: .infinity, height: .infinity)
    func along(_ axis: Axis) -> Double? { axis == .horizontal ? width : height }
    static func make(_ axis: Axis, main: Double?, cross: Double?) -> Proposal {
        axis == .horizontal ? Proposal(width: main, height: cross) : Proposal(width: cross, height: main)
    }
}

extension CGSize {
    func along(_ axis: Axis) -> Double { Double(axis == .horizontal ? width : height) }
    func across(_ axis: Axis) -> Double { Double(axis == .horizontal ? height : width) }
}

@MainActor package class Node {
    package var path = ""
    package var frame = CGRect.zero
    package var children: [Node] = []
    package var priority: Double = 0
    private var cache: [Proposal: CGSize] = [:]

    package init() {}
    package init(_ child: Node) { children = [child] }

    package final func size(_ p: Proposal) -> CGSize {
        if let s = cache[p] { return s }
        let s = measure(p)
        cache[p] = s
        return s
    }

    /// How big it would be for `p`. By default its child's size, or nothing.
    package func measure(_ p: Proposal) -> CGSize { children.first?.size(p) ?? .zero }

    /// Takes `f` and places its children in it.
    package func place(_ f: CGRect) {
        frame = f
        for c in children { c.place(f) }
    }

    /// Its drawing, layers, taps and 3D content, with its children's.
    package func collect(_ c: Collector) {
        for child in children { child.collect(c) }
    }

    var isSpacer: Bool { false }
}

/// Views side by side with no stack of their own (a TupleView or ForEach): a stack takes their
/// children as its own, and anything else stacks them vertically.
package final class GroupNode: Node {
    package func add(_ n: Node) {
        if let g = n as? GroupNode { children.append(contentsOf: g.children) } else { children.append(n) }
    }
    lazy var stack: StackNode = StackNode(axis: .vertical, alignment: 0.5, spacing: nil, children)
    package override func measure(_ p: Proposal) -> CGSize {
        children.count == 1 ? children[0].size(p) : stack.size(p)
    }
    package override func place(_ f: CGRect) {
        frame = f
        if children.count == 1 { children[0].place(f) } else { stack.place(f) }
    }
}

/// HStack and VStack: children along one axis, `alignment` across it (0 leading or top, 1
/// trailing or bottom). The children least able to grow are sized first, as SwiftUI does.
package final class StackNode: Node {
    let axis: Axis
    let alignment: Double
    let spacing: Double

    package init(axis: Axis, alignment: Double, spacing: Double?, _ items: [Node]) {
        self.axis = axis
        self.alignment = alignment
        self.spacing = spacing ?? 8
        super.init()
        for n in items {
            if let g = n as? GroupNode { children.append(contentsOf: g.children) } else { children.append(n) }
        }
    }

    private func sizes(_ p: Proposal) -> [CGSize] {
        let n = children.count
        guard n > 0 else { return [] }
        let cross = axis == .horizontal ? p.height : p.width
        guard let main = p.along(axis), main.isFinite else {
            return children.map { $0.size(.make(axis, main: p.along(axis), cross: cross)) }
        }
        var remaining = main - spacing * Double(n - 1)
        let order = children.indices.sorted { a, b in
            if children[a].priority != children[b].priority { return children[a].priority > children[b].priority }
            return flex(a, cross) < flex(b, cross)
        }
        var out = [CGSize](repeating: .zero, count: n)
        var left = n
        for i in order {
            let share = Swift.max(0, remaining / Double(left))
            let s = children[i].size(.make(axis, main: share, cross: cross))
            out[i] = s
            remaining -= s.along(axis)
            left -= 1
        }
        return out
    }

    private func flex(_ i: Int, _ cross: Double?) -> Double {
        let lo = children[i].size(.make(axis, main: 0, cross: cross)).along(axis)
        let hi = children[i].size(.make(axis, main: .infinity, cross: cross)).along(axis)
        return hi - lo
    }

    package override func measure(_ p: Proposal) -> CGSize {
        let s = sizes(p)
        guard !s.isEmpty else { return .zero }
        let main = s.reduce(0) { $0 + $1.along(axis) } + spacing * Double(s.count - 1)
        let cross = s.map { $0.across(axis) }.max() ?? 0
        return axis == .horizontal ? CGSize(width: main, height: cross) : CGSize(width: cross, height: main)
    }

    package override func place(_ f: CGRect) {
        frame = f
        let s = sizes(Proposal(f.size))
        let total = s.reduce(0) { $0 + $1.along(axis) } + spacing * Double(Swift.max(0, s.count - 1))
        var at = (axis == .horizontal ? Double(f.minX) : Double(f.minY)) + Swift.max(0, ((axis == .horizontal ? Double(f.width) : Double(f.height)) - total) / 2)
        for (i, c) in children.enumerated() {
            let size = s[i]
            if axis == .horizontal {
                let y = Double(f.minY) + (Double(f.height) - Double(size.height)) * alignment
                c.place(CGRect(x: at, y: y, width: Double(size.width), height: Double(size.height)))
                at += Double(size.width) + spacing
            } else {
                let x = Double(f.minX) + (Double(f.width) - Double(size.width)) * alignment
                c.place(CGRect(x: x, y: at, width: Double(size.width), height: Double(size.height)))
                at += Double(size.height) + spacing
            }
        }
    }
}

/// ZStack, and anything that lays its children over each other: each aligned in the whole.
package final class OverNode: Node {
    let align: Alignment
    package init(_ align: Alignment, _ items: [Node]) {
        self.align = align
        super.init()
        for n in items {
            if let g = n as? GroupNode { children.append(contentsOf: g.children) } else { children.append(n) }
        }
    }
    package override func measure(_ p: Proposal) -> CGSize {
        var w = 0.0, h = 0.0
        for c in children {
            let s = c.size(p)
            w = Swift.max(w, Double(s.width))
            h = Swift.max(h, Double(s.height))
        }
        return CGSize(width: w, height: h)
    }
    package override func place(_ f: CGRect) {
        frame = f
        for c in children { c.place(align.place(c.size(Proposal(f.size)), in: f)) }
    }
}

/// Room that grows along its stack's axis (or both ways outside a stack).
package final class SpacerNode: Node {
    let axis: Axis?
    let minLength: Double
    package init(axis: Axis?, minLength: Double?) {
        self.axis = axis
        self.minLength = minLength ?? 8
        super.init()
    }
    override var isSpacer: Bool { true }
    package override func measure(_ p: Proposal) -> CGSize {
        func grow(_ v: Double?) -> Double { Swift.max(minLength, v ?? minLength) }
        switch axis {
        case .horizontal: return CGSize(width: grow(p.width), height: 0)
        case .vertical: return CGSize(width: 0, height: grow(p.height))
        case nil: return CGSize(width: grow(p.width), height: grow(p.height))
        }
    }
    package override func collect(_ c: Collector) {}
}

package final class PaddingNode: Node {
    let insets: EdgeInsets
    package init(_ insets: EdgeInsets, _ child: Node) {
        self.insets = insets
        super.init(child)
    }
    private func inner(_ p: Proposal) -> Proposal {
        Proposal(width: p.width.map { Swift.max(0, $0 - insets.leading - insets.trailing) },
                 height: p.height.map { Swift.max(0, $0 - insets.top - insets.bottom) })
    }
    package override func measure(_ p: Proposal) -> CGSize {
        let s = children[0].size(inner(p))
        return CGSize(width: Double(s.width) + insets.leading + insets.trailing, height: Double(s.height) + insets.top + insets.bottom)
    }
    package override func place(_ f: CGRect) {
        frame = f
        children[0].place(CGRect(x: Double(f.minX) + insets.leading, y: Double(f.minY) + insets.top,
                                 width: Swift.max(0, Double(f.width) - insets.leading - insets.trailing),
                                 height: Swift.max(0, Double(f.height) - insets.top - insets.bottom)))
    }
}

/// .frame(width:height:) and .frame(minWidth:...maxHeight:).
package final class FrameNode: Node {
    struct Range {
        var fixed: Double?, min: Double?, ideal: Double?, max: Double?
        func propose(_ p: Double?) -> Double? {
            if let fixed { return fixed }
            if let p { return Swift.min(Swift.max(p, min ?? -.infinity), max ?? .infinity) }
            return ideal
        }
        func result(_ p: Double?, child: Double) -> Double {
            if let fixed { return fixed }
            let lo = min ?? child, hi = Swift.max(lo, max ?? child)
            if min == nil && max == nil { return child }
            return Swift.min(Swift.max(p ?? ideal ?? child, lo), hi)
        }
    }
    let w: Range, h: Range, align: Alignment
    init(w: Range, h: Range, align: Alignment, _ child: Node) {
        self.w = w
        self.h = h
        self.align = align
        super.init(child)
    }
    private func childProposal(_ p: Proposal) -> Proposal { Proposal(width: w.propose(p.width), height: h.propose(p.height)) }
    package override func measure(_ p: Proposal) -> CGSize {
        let s = children[0].size(childProposal(p))
        return CGSize(width: w.result(p.width, child: Double(s.width)), height: h.result(p.height, child: Double(s.height)))
    }
    package override func place(_ f: CGRect) {
        frame = f
        let s = children[0].size(childProposal(Proposal(f.size)))
        children[0].place(align.place(s, in: f))
    }
}

/// .offset(x:y:) moves what's drawn without moving its place; .offset(z:) stands it out of the
/// window on a layer of its own.
package final class OffsetNode: Node {
    let dx: Double, dy: Double, dz: Double
    init(dx: Double, dy: Double, dz: Double, _ child: Node) {
        self.dx = dx
        self.dy = dy
        self.dz = dz
        super.init(child)
    }
    package override func place(_ f: CGRect) {
        frame = f
        children[0].place(f.offsetBy(dx: dx, dy: dy))
    }
    package override func collect(_ c: Collector) {
        if dz == 0 { return super.collect(c) }
        c.layer(path: path, frame: children[0].frame, dz: dz / pointsPerMeter, hover: false) { super.collect(c) }
    }
}

/// .background and .overlay: `decoration` in the content's frame, under or over it.
package final class DecorationNode: Node {
    let over: Bool
    let align: Alignment
    init(content: Node, decoration: Node, over: Bool, align: Alignment) {
        self.over = over
        self.align = align
        super.init()
        children = [content, decoration]
    }
    package override func measure(_ p: Proposal) -> CGSize { children[0].size(p) }
    package override func place(_ f: CGRect) {
        frame = f
        children[0].place(f)
        let d = children[1].size(Proposal(f.size))
        children[1].place(align.place(d, in: children[0].frame))
    }
    package override func collect(_ c: Collector) {
        if over {
            children[0].collect(c)
            children[1].collect(c)
        } else {
            children[1].collect(c)
            children[0].collect(c)
        }
    }
}

package final class OpacityNode: Node {
    let opacity: Double
    init(_ opacity: Double, _ child: Node) {
        self.opacity = opacity
        super.init(child)
    }
    package override func collect(_ c: Collector) {
        let was = c.alpha
        c.alpha *= opacity
        super.collect(c)
        c.alpha = was
    }
}

/// .gesture and .onTapGesture: its gestures take what lands in its frame (or on the 3D content
/// under it).
package final class GestureNode: Node {
    let handlers: [_AnyGesture]
    init(_ handlers: [_AnyGesture], _ child: Node) {
        self.handlers = handlers
        super.init(child)
    }
    package override func collect(_ c: Collector) {
        c.gestures.append(contentsOf: handlers)
        super.collect(c)
        c.gestures.removeLast(handlers.count)
        let flat = handlers.filter { !$0.entityOnly }   // those on entities are found through its RealityViews
        if !flat.isEmpty { c.tap(frame, flat) }
    }
}

/// Runs code when its view first shows, and when it goes (.onAppear, .onDisappear, .task).
package final class LifecycleNode: Node {
    let appear: (@MainActor () -> Void)?
    let disappear: (@MainActor () -> Void)?
    let task: (@MainActor @Sendable () async -> Void)?
    /// .task(id:): a new value cancels the task and starts it again.
    let id: AnyHashable?
    init(appear: (@MainActor () -> Void)? = nil, disappear: (@MainActor () -> Void)? = nil, task: (@MainActor @Sendable () async -> Void)? = nil,
         id: AnyHashable? = nil, _ child: Node) {
        self.appear = appear
        self.disappear = disappear
        self.task = task
        self.id = id
        super.init(child)
    }
    /// What it's known by between builds.
    var key: String { id.map { "\(path)|\($0)" } ?? path }
    package override func collect(_ c: Collector) {
        c.lifecycles.append(self)
        super.collect(c)
    }
}

public struct EdgeInsets: Hashable, Sendable {
    public var top: Double, leading: Double, bottom: Double, trailing: Double
    public init(top: Double = 0, leading: Double = 0, bottom: Double = 0, trailing: Double = 0) {
        self.top = top
        self.leading = leading
        self.bottom = bottom
        self.trailing = trailing
    }
}

public enum Edge: Int8, CaseIterable, Sendable {
    case top, leading, bottom, trailing
    public struct Set: OptionSet, Sendable {
        public let rawValue: Int8
        public init(rawValue: Int8) { self.rawValue = rawValue }
        public init(_ e: Edge) { rawValue = 1 << e.rawValue }
        public static let top = Set(.top), leading = Set(.leading), bottom = Set(.bottom), trailing = Set(.trailing)
        public static let horizontal: Set = [.leading, .trailing], vertical: Set = [.top, .bottom]
        public static let all: Set = [.top, .leading, .bottom, .trailing]
    }
}

public struct HorizontalAlignment: Hashable, Sendable {
    let f: Double
    public static let leading = HorizontalAlignment(f: 0), center = HorizontalAlignment(f: 0.5), trailing = HorizontalAlignment(f: 1)
}

public struct VerticalAlignment: Hashable, Sendable {
    let f: Double
    public static let top = VerticalAlignment(f: 0), center = VerticalAlignment(f: 0.5), bottom = VerticalAlignment(f: 1)
    public static let firstTextBaseline = VerticalAlignment(f: 0.5), lastTextBaseline = VerticalAlignment(f: 0.5)
}

public struct DepthAlignment: Hashable, Sendable {
    let f: Double
    public static let front = DepthAlignment(f: 1), center = DepthAlignment(f: 0.5), back = DepthAlignment(f: 0)
}

public struct Alignment: Hashable, Sendable {
    public var horizontal: HorizontalAlignment
    public var vertical: VerticalAlignment
    public init(horizontal: HorizontalAlignment, vertical: VerticalAlignment) {
        self.horizontal = horizontal
        self.vertical = vertical
    }
    public static let center = Alignment(horizontal: .center, vertical: .center)
    public static let leading = Alignment(horizontal: .leading, vertical: .center)
    public static let trailing = Alignment(horizontal: .trailing, vertical: .center)
    public static let top = Alignment(horizontal: .center, vertical: .top)
    public static let bottom = Alignment(horizontal: .center, vertical: .bottom)
    public static let topLeading = Alignment(horizontal: .leading, vertical: .top)
    public static let topTrailing = Alignment(horizontal: .trailing, vertical: .top)
    public static let bottomLeading = Alignment(horizontal: .leading, vertical: .bottom)
    public static let bottomTrailing = Alignment(horizontal: .trailing, vertical: .bottom)

    func place(_ s: CGSize, in f: CGRect) -> CGRect {
        CGRect(x: Double(f.minX) + (Double(f.width) - Double(s.width)) * horizontal.f, y: Double(f.minY) + (Double(f.height) - Double(s.height)) * vertical.f,
               width: Double(s.width), height: Double(s.height))
    }
}
