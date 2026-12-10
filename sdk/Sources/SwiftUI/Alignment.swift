// Alignments and alignment guides: where a view lines up with the others in its stack. A guide
// an app sets (.alignmentGuide) counts for every container above it, as in SwiftUI: a container
// asks a child, and a child with none of its own asks the ones inside it.

/// A view's size, and its guides, as .alignmentGuide's closure and an AlignmentID see them.
@MainActor @preconcurrency public struct ViewDimensions {
    public let width: CGFloat
    public let height: CGFloat
    let node: Node?

    init(_ size: CGSize, _ node: Node? = nil) {
        width = size.width
        height = size.height
        self.node = node
    }

    public subscript(guide: HorizontalAlignment) -> CGFloat { self[explicit: guide] ?? guide.id.defaultValue(in: self) }
    public subscript(guide: VerticalAlignment) -> CGFloat { self[explicit: guide] ?? guide.id.defaultValue(in: self) }
    public subscript(explicit guide: HorizontalAlignment) -> CGFloat? { explicit(guide.guide) }
    public subscript(explicit guide: VerticalAlignment) -> CGFloat? { explicit(guide.guide) }

    private func explicit(_ g: Guide) -> CGFloat? {
        guard let node, let key = g.key, node.guides.contains(key) else { return nil }
        return node.explicit(g, CGSize(width: width, height: height))
    }
}

/// An alignment of an app's own, by type: where it is in a view that says nothing about it.
@MainActor @preconcurrency public protocol AlignmentID {
    static func defaultValue(in context: ViewDimensions) -> CGFloat
}

/// A line a container puts its children's matching lines on, along one axis.
@MainActor struct Guide {
    let key: ObjectIdentifier?
    /// Across (an x) or down (a y).
    let horizontal: Bool
    let fallback: (ViewDimensions) -> CGFloat

    /// A fraction of the way along, with no guide to ask for.
    init(_ fraction: Double, horizontal: Bool) {
        key = nil
        self.horizontal = horizontal
        fallback = { (horizontal ? $0.width : $0.height) * CGFloat(fraction) }
    }
    init(_ id: any AlignmentID.Type, horizontal: Bool) {
        key = ObjectIdentifier(id)
        self.horizontal = horizontal
        fallback = { id.defaultValue(in: $0) }
    }

    /// Where it is in `node` laid out at `size`.
    func at(_ node: Node, _ size: CGSize) -> Double {
        if let key, node.guides.contains(key), let v = node.explicit(self, size) { return Double(v) }
        return Double(fallback(ViewDimensions(size, node)))
    }
    /// Where it is in a space of `size` with nothing in it.
    func at(_ size: CGSize) -> Double { Double(fallback(ViewDimensions(size))) }

    func length(_ s: CGSize) -> Double { Double(horizontal ? s.width : s.height) }

    /// `nodes` lined up on it: how far along they go together, and where each starts.
    func lineUp(_ nodes: [Node], _ sizes: [CGSize]) -> (length: Double, starts: [Double]) {
        let at = zip(nodes, sizes).map { self.at($0, $1) }
        let before = at.max() ?? 0
        let after = zip(sizes, at).map { length($0) - $1 }.max() ?? 0
        return (before + after, at.map { before - $0 })
    }
    /// Where what `lineUp` gave starts in a space of `size` from `origin`.
    func start(_ length: Double, in f: CGRect) -> Double {
        let room = self.length(f.size) - length
        let origin = Double(horizontal ? f.minX : f.minY)
        return origin + (abs(room) < 0.001 ? 0 : at(CGSize(width: room, height: room)))
    }
}

private enum Leading: AlignmentID { static func defaultValue(in d: ViewDimensions) -> CGFloat { 0 } }
private enum CenterX: AlignmentID { static func defaultValue(in d: ViewDimensions) -> CGFloat { d.width / 2 } }
private enum Trailing: AlignmentID { static func defaultValue(in d: ViewDimensions) -> CGFloat { d.width } }
private enum Top: AlignmentID { static func defaultValue(in d: ViewDimensions) -> CGFloat { 0 } }
private enum CenterY: AlignmentID { static func defaultValue(in d: ViewDimensions) -> CGFloat { d.height / 2 } }
private enum Bottom: AlignmentID { static func defaultValue(in d: ViewDimensions) -> CGFloat { d.height } }
private enum FirstBaseline: AlignmentID { static func defaultValue(in d: ViewDimensions) -> CGFloat { d.height / 2 } }
private enum LastBaseline: AlignmentID { static func defaultValue(in d: ViewDimensions) -> CGFloat { d.height / 2 } }

public struct HorizontalAlignment: Hashable, @unchecked Sendable {
    let id: any AlignmentID.Type
    public init(_ id: any AlignmentID.Type) { self.id = id }
    @MainActor var guide: Guide { Guide(id, horizontal: true) }
    public static func == (a: Self, b: Self) -> Bool { a.id == b.id }
    public func hash(into h: inout Hasher) { h.combine(ObjectIdentifier(id)) }
    public static let leading = HorizontalAlignment(Leading.self), center = HorizontalAlignment(CenterX.self), trailing = HorizontalAlignment(Trailing.self)
}

public struct VerticalAlignment: Hashable, @unchecked Sendable {
    let id: any AlignmentID.Type
    public init(_ id: any AlignmentID.Type) { self.id = id }
    @MainActor var guide: Guide { Guide(id, horizontal: false) }
    public static func == (a: Self, b: Self) -> Bool { a.id == b.id }
    public func hash(into h: inout Hasher) { h.combine(ObjectIdentifier(id)) }
    public static let top = VerticalAlignment(Top.self), center = VerticalAlignment(CenterY.self), bottom = VerticalAlignment(Bottom.self)
    public static let firstTextBaseline = VerticalAlignment(FirstBaseline.self), lastTextBaseline = VerticalAlignment(LastBaseline.self)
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

    /// `node`, `s` big, in `f`: its guides on f's.
    @MainActor func place(_ node: Node, _ s: CGSize, in f: CGRect) -> CGRect {
        CGRect(x: Double(f.minX) + horizontal.guide.at(f.size) - horizontal.guide.at(node, s),
               y: Double(f.minY) + vertical.guide.at(f.size) - vertical.guide.at(node, s),
               width: Double(s.width), height: Double(s.height))
    }
    /// The same, on the guides of another node laid out in `f`.
    @MainActor func place(_ node: Node, _ s: CGSize, on other: Node, in f: CGRect) -> CGRect {
        CGRect(x: Double(f.minX) + horizontal.guide.at(other, f.size) - horizontal.guide.at(node, s),
               y: Double(f.minY) + vertical.guide.at(other, f.size) - vertical.guide.at(node, s),
               width: Double(s.width), height: Double(s.height))
    }
}

// MARK: guides in the layout tree

/// .alignmentGuide: one guide of its child's, set by the app.
package final class GuideNode: Node {
    let guide: Guide
    let compute: (ViewDimensions) -> CGFloat
    init(_ guide: Guide, _ compute: @escaping (ViewDimensions) -> CGFloat, _ child: Node) {
        self.guide = guide
        self.compute = compute
        super.init(child)
    }
    override func findGuides() -> Set<ObjectIdentifier> {
        guard let key = guide.key else { return children[0].guides }
        return children[0].guides.union([key])
    }
    override func explicit(_ g: Guide, _ size: CGSize) -> CGFloat? {
        g.key == guide.key ? compute(ViewDimensions(size, children[0])) : super.explicit(g, size)
    }
}

extension View {
    public func alignmentGuide(_ g: HorizontalAlignment, computeValue: @escaping (ViewDimensions) -> CGFloat) -> some View {
        node(wrap: { n, _ in GuideNode(g.guide, computeValue, n) })
    }
    public func alignmentGuide(_ g: VerticalAlignment, computeValue: @escaping (ViewDimensions) -> CGFloat) -> some View {
        node(wrap: { n, _ in GuideNode(g.guide, computeValue, n) })
    }
}
