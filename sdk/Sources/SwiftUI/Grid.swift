// Grid and GridRow: cells in rows, each column as wide as its widest cell. A view that isn't a
// GridRow is a row of its own, across every column.

/// How one cell sits in a Grid.
final class CellNode: Node {
    var anchor: Alignment?
    var column: HorizontalAlignment?
    /// Axes it doesn't make its row or column bigger along.
    var unsized: Axis.Set = []
    static func of(_ n: Node) -> CellNode { (n as? CellNode) ?? CellNode(n) }
}

final class GridRowNode: Node {
    let align: VerticalAlignment?
    init(_ align: VerticalAlignment?, _ cells: [Node]) {
        self.align = align
        super.init()
        children = cells
    }
}

final class GridNode: Node {
    let align: Alignment
    let across: Double, down: Double
    /// Each row's cells: one across every column when it isn't a GridRow.
    private let rows: [(cells: [Node], whole: Bool, align: VerticalAlignment?)]

    init(_ align: Alignment, across: Double?, down: Double?, _ items: [Node]) {
        self.align = align
        self.across = across ?? 8
        self.down = down ?? 8
        rows = items.map { n in
            if let r = n as? GridRowNode { return (r.children, false, r.align) }
            return ([n], true, nil)
        }
        super.init()
        children = rows.flatMap { $0.cells }
    }

    private func cell(_ n: Node) -> CellNode? { n as? CellNode }

    /// The columns' widths and the rows' heights, at their cells' ideal sizes, or squeezed into
    /// `width`.
    private func sizes(_ width: Double?) -> (columns: [Double], rows: [Double]) {
        let n = rows.filter { !$0.whole }.map { $0.cells.count }.max() ?? 1
        var low = [Double](repeating: 0, count: n), ideal = low
        var whole = 0.0
        for r in rows {
            if r.whole {
                if cell(r.cells[0])?.unsized.contains(.horizontal) != true {
                    whole = max(whole, Double(r.cells[0].size(Proposal(width: width, height: nil)).width))
                }
                continue
            }
            for (i, c) in r.cells.enumerated() where cell(c)?.unsized.contains(.horizontal) != true {
                low[i] = max(low[i], Double(c.size(Proposal(width: 0, height: nil)).width))
                ideal[i] = max(ideal[i], Double(c.size(.ideal).width))
            }
        }
        let gaps = across * Double(n - 1)
        var columns = ideal
        var total = ideal.reduce(0, +) + gaps
        if let width, width.isFinite, total > width {
            // what's over comes off the columns that can shrink
            let slack = zip(ideal, low).map { max(0, $0 - $1) }, room = slack.reduce(0, +)
            let over = min(total - width, room)
            if room > 0 { columns = zip(ideal, slack).map { $0 - over * $1 / room } }
            total = columns.reduce(0, +) + gaps
        }
        if whole > total { columns[n - 1] += whole - total }
        let full = max(whole, total)
        let heights = rows.map { r in
            r.cells.enumerated().filter { cell($0.element)?.unsized.contains(.vertical) != true }
                .map { Double($0.element.size(Proposal(width: r.whole ? full : columns[$0.offset], height: nil)).height) }.max() ?? 0
        }
        return (columns, heights)
    }

    package override func measure(_ p: Proposal) -> CGSize {
        guard !rows.isEmpty else { return .zero }
        let s = sizes(p.width)
        return CGSize(width: s.columns.reduce(0, +) + across * Double(s.columns.count - 1), height: s.rows.reduce(0, +) + down * Double(rows.count - 1))
    }

    package override func place(_ f: CGRect) {
        frame = f
        guard !rows.isEmpty else { return }
        let s = sizes(Double(f.width))
        // a column's alignment is any of its cells' .gridColumnAlignment
        var columnAlign = [HorizontalAlignment](repeating: align.horizontal, count: s.columns.count)
        for r in rows where !r.whole {
            for (i, c) in r.cells.enumerated() { if let a = cell(c)?.column { columnAlign[i] = a } }
        }
        var y = Double(f.minY)
        for (k, r) in rows.enumerated() {
            var x = Double(f.minX)
            for (i, c) in r.cells.enumerated() {
                let w = r.whole ? Double(f.width) : s.columns[i]
                let slot = CGRect(x: x, y: y, width: w, height: s.rows[k])
                let a = cell(c)?.anchor ?? Alignment(horizontal: r.whole ? align.horizontal : columnAlign[i], vertical: r.align ?? align.vertical)
                c.place(a.place(c, c.size(Proposal(slot.size)), in: slot))
                x += w + across
            }
            y += s.rows[k] + down
        }
    }
}

public struct Grid<Content: View>: View, PrimitiveView {
    public typealias Body = Never
    let alignment: Alignment, across: CGFloat?, down: CGFloat?, content: Content
    public init(alignment: Alignment = .center, horizontalSpacing: CGFloat? = nil, verticalSpacing: CGFloat? = nil, @ViewBuilder content: () -> Content) {
        self.alignment = alignment
        across = horizontalSpacing
        down = verticalSpacing
        self.content = content()
    }
    package func makeNode(_ ctx: BuildContext) -> Node {
        var c = ctx
        c.axis = .vertical
        let n = c.build(content, "s")
        return GridNode(alignment, across: across.map { Double($0) }, down: down.map { Double($0) }, (n as? GroupNode)?.children ?? [n])
    }
}

public struct GridRow<Content: View>: View, PrimitiveView {
    public typealias Body = Never
    let alignment: VerticalAlignment?, content: Content
    public init(alignment: VerticalAlignment? = nil, @ViewBuilder content: () -> Content) {
        self.alignment = alignment
        self.content = content()
    }
    package func makeNode(_ ctx: BuildContext) -> Node {
        var c = ctx
        c.axis = .horizontal
        let n = c.build(content, "s")
        return GridRowNode(alignment, (n as? GroupNode)?.children ?? [n])
    }
}

extension View {
    private func cell(_ f: @escaping @MainActor (CellNode) -> Void) -> some View {
        node(wrap: { n, _ in
            let c = CellNode.of(n)
            f(c)
            return c
        })
    }
    public func gridCellAnchor(_ anchor: UnitPoint) -> some View {
        cell { $0.anchor = Alignment(horizontal: anchor.x < 0.25 ? .leading : anchor.x > 0.75 ? .trailing : .center,
                                     vertical: anchor.y < 0.25 ? .top : anchor.y > 0.75 ? .bottom : .center) }
    }
    public func gridCellUnsizedAxes(_ axes: Axis.Set) -> some View { cell { $0.unsized = axes } }
    public func gridColumnAlignment(_ alignment: HorizontalAlignment) -> some View { cell { $0.column = alignment } }
}
