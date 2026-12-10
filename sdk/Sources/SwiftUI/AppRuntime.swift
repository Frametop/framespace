// The app: its scenes, the windows open from them, and the main queue it runs on.
import CFTSpace
import FTSpaceRuntime
#if canImport(Glibc)
import Glibc
#endif
import Dispatch
import Foundation

/// The app's scenes, and the windows open from them.
@MainActor package final class AppRuntime {
    package static var shared: AppRuntime?
    package let specs: [SceneSpec]
    package private(set) var windows: [WindowHost] = []
    package var environment = EnvironmentValues()
    private let app: Any

    init(app: Any, specs: [SceneSpec]) {
        self.app = app
        self.specs = specs
    }

    /// Connects, opens the first scene, and runs the main queue for good.
    package static func run<A: App>(_ type: A.Type) -> Never {
        let app = A()
        let rt = AppRuntime(app: app, specs: sceneSpecs(app.body))
        shared = rt
        Space.shared.connect(app: appName())
        Space.shared.addFlusher(order: 0) { AppRuntime.shared?.flush() }
        guard let first = rt.specs.first else {
            fputs("\(appName()): no window or volume to open\n", stderr)
            exit(1)
        }
        rt.open(first)
        dispatchMain()
    }

    static func appName() -> String {
        let name = ProcessInfo.processInfo.processName
        return name.isEmpty ? "App" : name
    }

    func flush() {
        for w in windows { w.render() }
    }

    @discardableResult package func open(_ spec: SceneSpec) -> WindowHost? {
        if let w = windows.first(where: { $0.spec === spec }) { return w }
        guard let conn = Space.shared.conn else { return nil }
        let id = Space.shared.newId()
        let w = WindowHost(spec: spec, scene: id)
        var size: [Float] = [Float(w.size.width), Float(w.size.height), Float(w.size.depth)]
        Space.shared.call(fts_scene(conn, id, (spec.immersive ? FT_IMMERSIVE : spec.volumetric ? FT_VOLUME : FT_WINDOW).rawValue, &size, spec.title ?? AppRuntime.appName()))
        Space.shared.scene(id, host: w)
        windows.append(w)
        w.invalidate()
        return w
    }

    package func open(id: String) {
        guard let spec = specs.first(where: { $0.id == id }) else {
            fputs("\(AppRuntime.appName()): no window \"\(id)\" to open\n", stderr)
            return
        }
        open(spec)
    }

    package func dismiss(id: String) {
        for w in windows where w.spec.id == id { w.dismiss() }
    }

    /// Opens the immersive space called `id`, if none is open.
    package func openImmersive(id: String) -> OpenImmersiveSpaceAction.Result {
        guard !windows.contains(where: { $0.spec.immersive }), let spec = specs.first(where: { $0.immersive && $0.id == id }) else { return .error }
        return open(spec) == nil ? .error : .opened
    }

    package func dismissImmersive() {
        for w in windows where w.spec.immersive { w.dismiss() }
    }

    /// `w` closed, by the viewer or the app. The app ends with its last window, as on visionOS,
    /// and takes its immersive space with it: that one has nothing to close it by.
    func closed(_ w: WindowHost) {
        windows.removeAll { $0 === w }
        if !windows.contains(where: { !$0.spec.immersive }) {
            DispatchQueue.main.async {
                MainActor.assumeIsolated {
                    Space.shared.flush()
                    exit(0)
                }
            }
        }
    }
}
