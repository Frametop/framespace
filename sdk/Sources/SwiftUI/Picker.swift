// Picker: its choices side by side, the one picked lit (visionOS's segmented style, whichever
// the app asks for: a menu has nowhere to open yet). A choice is a view with a .tag, or a
// ForEach's, whose ids count as their tags.

/// A view an app tagged with a value (.tag), or a ForEach did with an element's id.
final class TagNode: Node {
    let tag: AnyHashable
    init(_ tag: AnyHashable, _ child: Node) {
        self.tag = tag
        super.init(child)
    }
}

public struct Picker<Label: View, SelectionValue: Hashable, Content: View>: View, PrimitiveView {
    public typealias Body = Never
    let selection: Binding<SelectionValue>
    let content: Content
    let label: Label

    public init(selection: Binding<SelectionValue>, @ViewBuilder content: () -> Content, @ViewBuilder label: () -> Label) {
        self.selection = selection
        self.content = content()
        self.label = label()
    }
    package func makeNode(_ ctx: BuildContext) -> Node {
        var c = ctx
        c.env.tagging = true
        let n = c.build(content, "s")
        let picked = AnyHashable(selection.wrappedValue)
        let selection = self.selection
        let items = ((n as? GroupNode)?.children ?? [n]).map { item -> Node in
            let tag = (item as? TagNode)?.tag
            let tap = _AnyGesture(TapGesture().onEnded { if let v = tag?.base as? SelectionValue { selection.wrappedValue = v } }._recognizer())
            let all = FrameNode.Range(fixed: nil, min: nil, ideal: nil, max: .infinity)
            let face = FrameNode(w: all, h: .init(fixed: nil, min: nil, ideal: nil, max: nil), align: .center, item)
            let node = ControlNode(face: face, fill: RGBA(1, 1, 1, tag == picked ? 0.3 : 0.02), pad: EdgeInsets(top: 8, leading: 12, bottom: 8, trailing: 12),
                                   tap: ctx.env.enabled ? tap : nil, enabled: ctx.env.enabled)
            node.path = item.path + "#pick"
            return node
        }
        return PanelNode(StackNode(axis: .horizontal, alignment: 0.5, spacing: 0, items))
    }
}

/// The capsule behind a picker's choices.
private final class PanelNode: Node {
    package override func collect(_ c: Collector) {
        c.op(.shape(.capsule, frame, RGBA(0, 0, 0, 0.25), line: 0))
        super.collect(c)
    }
}

extension Picker where Label == Text {
    public init(_ titleKey: LocalizedStringKey, selection: Binding<SelectionValue>, @ViewBuilder content: () -> Content) {
        self.init(selection: selection, content: content) { Text(titleKey) }
    }
    public init<S: StringProtocol>(_ title: S, selection: Binding<SelectionValue>, @ViewBuilder content: () -> Content) {
        self.init(selection: selection, content: content) { Text(title) }
    }
}

extension View {
    public func tag<V: Hashable>(_ tag: V) -> some View { node(wrap: { n, _ in TagNode(AnyHashable(tag), n) }) }
}
