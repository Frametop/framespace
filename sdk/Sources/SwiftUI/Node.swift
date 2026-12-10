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

    // MARK: alignment guides (Alignment.swift)

    /// The guides set on it or inside it.
    private(set) lazy var guides: Set<ObjectIdentifier> = findGuides()
    func findGuides() -> Set<ObjectIdentifier> { children.reduce(into: []) { $0.formUnion($1.guides) } }
    /// Where `g` is in it, laid out at `size`, when it or something inside it set that. It's
    /// placed to find out, so whoever asks places it again after.
    func explicit(_ g: Guide, _ size: CGSize) -> CGFloat? {
        guard let key = g.key, guides.contains(key) else { return nil }
        place(CGRect(origin: .zero, size: size))
        for c in children where c.guides.contains(key) {
            let f = c.frame
            guard let v = c.explicit(g, f.size) else { continue }
            return v + (g.horizontal ? f.minX : f.minY)
        }
        return nil
    }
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

/// HStack and VStack: children along one axis, lined up across it on `guide`. The children least able to grow are sized first, as SwiftUI does.
package final class StackNode: Node {
    let axis: Axis
    let guide: Guide
    let spacing: Double

    /// Lined up at a fraction across: 0 leading or top, 1 trailing or bottom.
    package convenience init(axis: Axis, alignment: Double, spacing: Double?, _ items: [Node]) {
        self.init(axis: axis, guide: Guide(alignment, horizontal: axis == .vertical), spacing: spacing, items)
    }
    init(axis: Axis, guide: Guide, spacing: Double?, _ items: [Node]) {
        self.axis = axis
        self.guide = guide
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
        // Spacers take what everything else leaves, and a higher priority leaves the lower ones the
        // least they need.
        func rank(_ i: Int) -> Double { children[i].isSpacer ? -.infinity : children[i].priority }
        let order = children.indices.sorted { a, b in
            rank(a) != rank(b) ? rank(a) > rank(b) : flex(a, cross) < flex(b, cross)
        }
        var out = [CGSize](repeating: .zero, count: n)
        for (at, i) in order.enumerated() {
            let after = order[(at + 1)...]
            let least = after.filter { rank($0) < rank(i) }.reduce(0) { $0 + children[$1].size(.make(axis, main: 0, cross: cross)).along(axis) }
            let left = after.filter { rank($0) == rank(i) }.count + 1
            let s = children[i].size(.make(axis, main: Swift.max(0, (remaining - least) / Double(left)), cross: cross))
            out[i] = s
            remaining -= s.along(axis)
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
        let cross = guide.lineUp(children, s).length
        return axis == .horizontal ? CGSize(width: main, height: cross) : CGSize(width: cross, height: main)
    }

    package override func place(_ f: CGRect) {
        frame = f
        let s = sizes(Proposal(f.size))
        let total = s.reduce(0) { $0 + $1.along(axis) } + spacing * Double(Swift.max(0, s.count - 1))
        var at = (axis == .horizontal ? Double(f.minX) : Double(f.minY)) + Swift.max(0, ((axis == .horizontal ? Double(f.width) : Double(f.height)) - total) / 2)
        let cross = guide.lineUp(children, s)
        let from = guide.start(cross.length, in: f)
        for (i, c) in children.enumerated() {
            let size = s[i]
            if axis == .horizontal {
                c.place(CGRect(x: at, y: from + cross.starts[i], width: Double(size.width), height: Double(size.height)))
                at += Double(size.width) + spacing
            } else {
                c.place(CGRect(x: from + cross.starts[i], y: at, width: Double(size.width), height: Double(size.height)))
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
        let s = children.map { $0.size(p) }
        return CGSize(width: align.horizontal.guide.lineUp(children, s).length, height: align.vertical.guide.lineUp(children, s).length)
    }
    package override func place(_ f: CGRect) {
        frame = f
        let s = children.map { $0.size(Proposal(f.size)) }
        let h = align.horizontal.guide, v = align.vertical.guide
        let across = h.lineUp(children, s), down = v.lineUp(children, s)
        let x = h.start(across.length, in: f), y = v.start(down.length, in: f)
        for (i, c) in children.enumerated() {
            c.place(CGRect(x: x + across.starts[i], y: y + down.starts[i], width: Double(s[i].width), height: Double(s[i].height)))
        }
    }
    /// What's over 3D content in a volume goes at the volume's front.
    package override func collect(_ c: Collector) {
        var over = false
        for (i, child) in children.enumerated() {
            let before = c.hosts.count
            if over { c.inFront(path: "\(path)#front\(i)", frame: child.frame) { child.collect(c) } } else { child.collect(c) }
            if c.hosts.count > before { over = true }
        }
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
        children[0].place(align.place(children[0], s, in: f))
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
    override func explicit(_ g: Guide, _ size: CGSize) -> CGFloat? { children[0].explicit(g, size) }   // where it would be
    package override func collect(_ c: Collector) {
        if dz == 0 { return super.collect(c) }
        c.layer(path: path, frame: children[0].frame, dz: dz / pointsPerMeter, hover: false, fit: true) { super.collect(c) }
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
        let d = children[1].size(Proposal(f.size))
        let at = align.place(children[1], d, on: children[0], in: f)
        children[0].place(f)
        children[1].place(at)
    }
    override func findGuides() -> Set<ObjectIdentifier> { children[0].guides }
    override func explicit(_ g: Guide, _ size: CGSize) -> CGFloat? { children[0].explicit(g, size) }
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
