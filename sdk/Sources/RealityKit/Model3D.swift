// Model3D: a model loaded from a file or URL and shown in a SwiftUI window or volume, and the
// phases its loading goes through.
import Foundation
import SwiftUI
import simd

/// How far a Model3D's loading has got.
public enum Model3DPhase {
    case empty
    case success(ResolvedModel3D)
    case failure(Error)
    public var model: ResolvedModel3D? {
        if case .success(let m) = self { return m }
        return nil
    }
    public var error: Error? {
        if case .failure(let e) = self { return e }
        return nil
    }
}

/// Loads a Model3D's model once, kept by its window.
@MainActor final class ModelLoader {
    var phase: Model3DPhase = .empty
    init(_ load: @escaping @MainActor () async throws -> Entity, window: WindowHost) {
        Task { @MainActor [weak self, weak window] in
            do {
                let e = try await load()
                self?.phase = .success(ResolvedModel3D(entity: e))
            } catch {
                fputs("Model3D: \(error)\n", stderr)
                self?.phase = .failure(error)
            }
            window?.invalidate()
        }
    }
}

/// A loaded model, as a view: as big as the model (1 m is 1000 points), or fitted to the space
/// it's offered once resizable.
public struct ResolvedModel3D: View, PrimitiveView {
    public typealias Body = Never
    let entity: Entity
    var isResizable = false
    init(entity: Entity) { self.entity = entity }

    public func resizable(_ resizable: Bool = true) -> ResolvedModel3D {
        var r = self
        r.isResizable = resizable
        return r
    }

    package func makeNode(_ ctx: BuildContext) -> Node {
        let host = ctx.window.keep(ctx.path + "#model3d") { RealityHost(window: ctx.window) }
        // the model under an entity of its own that fits it to the frame
        if entity.parent?.parent !== host.root {
            host.root.children.removeAll()
            let fit = Entity()
            fit.name = "Model3D fit"
            fit.addChild(entity)
            host.root.addChild(fit)
        }
        guard let fit = entity.parent else { return Node() }
        let bounds = entity.visualBounds(relativeTo: fit)
        let resizable = isResizable
        host.onPlace = { p in
            guard !bounds.isEmpty else { return }
            let e = bounds.extents
            var s: Float = 1
            if resizable {
                // to the frame's width and height, as scaledToFit() has it: a deep model stands out of a window
                let w = Float(p.size.width / 1000), h = Float(p.size.height / 1000)
                s = min(e.x > 0 ? w / e.x : .infinity, e.y > 0 ? h / e.y : .infinity)
                if let d = p.pose.depth, e.z > 0 { s = min(s, Float(d / 1000) / e.z) }
                if !s.isFinite { s = 1 }
            }
            let c = bounds.center
            // centred in the frame; in a window its back on the glass, in a volume its middle in the middle
            let z = p.zOrigin == 0 ? -bounds.min.z : -c.z
            let t = Transform(scale: SIMD3(repeating: s), translation: SIMD3(-c.x, -c.y, z) * s)
            if fit.transform != t { fit.transform = t }
        }
        let natural = CGSize(width: Double(bounds.extents.x) * 1000, height: Double(bounds.extents.y) * 1000)
        return HostNode(host, ideal: { bounds.isEmpty ? nil : natural })
    }
}

public struct Model3D<Content: View>: View, PrimitiveView {
    public typealias Body = Never
    let key: String
    let load: @MainActor () async throws -> Entity
    let content: (Model3DPhase) -> Content

    public init(named name: String, bundle: Bundle? = nil) where Content == _Model3DDefault {
        key = "named:\(name)"
        load = { try await Entity(named: name, in: bundle) }
        content = { _Model3DDefault(phase: $0) }
    }
    public init(url: URL) where Content == _Model3DDefault {
        key = "url:\(url.absoluteString)"
        load = { try await Entity(contentsOf: url) }
        content = { _Model3DDefault(phase: $0) }
    }
    public init<M: View, P: View>(named name: String, bundle: Bundle? = nil, @ViewBuilder content: @escaping (ResolvedModel3D) -> M,
                                  @ViewBuilder placeholder: @escaping () -> P) where Content == _ConditionalContent<M, P> {
        key = "named:\(name)"
        load = { try await Entity(named: name, in: bundle) }
        self.content = { phase in phase.model.map { ViewBuilder.buildEither(first: content($0)) } ?? ViewBuilder.buildEither(second: placeholder()) }
    }
    public init<M: View, P: View>(url: URL, @ViewBuilder content: @escaping (ResolvedModel3D) -> M,
                                  @ViewBuilder placeholder: @escaping () -> P) where Content == _ConditionalContent<M, P> {
        key = "url:\(url.absoluteString)"
        load = { try await Entity(contentsOf: url) }
        self.content = { phase in phase.model.map { ViewBuilder.buildEither(first: content($0)) } ?? ViewBuilder.buildEither(second: placeholder()) }
    }
    public init(named name: String, bundle: Bundle? = nil, transaction: Transaction = Transaction(),
                @ViewBuilder content: @escaping (Model3DPhase) -> Content) {
        key = "named:\(name)"
        load = { try await Entity(named: name, in: bundle) }
        self.content = content
    }
    public init(url: URL, transaction: Transaction = Transaction(), @ViewBuilder content: @escaping (Model3DPhase) -> Content) {
        key = "url:\(url.absoluteString)"
        load = { try await Entity(contentsOf: url) }
        self.content = content
    }

    package func makeNode(_ ctx: BuildContext) -> Node {
        let load = self.load
        let loader = ctx.window.keep(ctx.path + "#load:" + key) { ModelLoader(load, window: ctx.window) }
        return ctx.build(content(loader.phase), "content")
    }
}

/// A Model3D with no content closure: the model at its own size once loaded.
public struct _Model3DDefault: View, PrimitiveView {
    public typealias Body = Never
    let phase: Model3DPhase
    package func makeNode(_ ctx: BuildContext) -> Node {
        if let m = phase.model { return ctx.build(m, "model") }
        return Node()
    }
}
