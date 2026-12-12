// Building a view tree into nodes. Each view has a path, its place in the tree ("0/1/b/#id"),
// which is what its @State, its layers and its RealityView are kept under between builds.

@MainActor package struct BuildContext {
    package let window: WindowHost
    package var path: String
    package var env: EnvironmentValues
    /// The stack a view is directly in, for Spacer and Divider.
    package var axis: Axis?
    var animation: Animation?

    package init(window: WindowHost, path: String, env: EnvironmentValues) {
        self.window = window
        self.path = path
        self.env = env
    }

    package func child(_ part: String) -> BuildContext {
        var c = self
        c.path = path + "/" + part
        return c
    }

    /// `view`, built at `path/part`.
    package func build<V: View>(_ view: V, _ part: String) -> Node {
        child(part).build(view)
    }

    /// `view`, built here.
    package func build<V: View>(_ view: V) -> Node {
        if let p = V.self as? PrimitiveView.Type { return primitive(p, view) }
        window.inject(view, self)
        var inner = self
        inner.axis = nil
        return inner.build(view.body, "b")
    }

    private func primitive<P: PrimitiveView>(_: P.Type, _ view: Any) -> Node {
        let node = (view as! P).makeNode(self)
        node.path = path
        return node
    }
}

extension WindowHost {
    /// Points `view`'s @State at what's kept for it, and fills in its @Environment.
    package func inject(_ view: Any, _ ctx: BuildContext) {
        var i = 0
        for child in Mirror(reflecting: view).children {
            if let box = child.value as? DynamicPropertyBox { box.link(ctx, i) }
            i += 1
        }
    }
}
