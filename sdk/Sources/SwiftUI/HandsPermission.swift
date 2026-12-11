// Whether the viewer lets this app know where their hands are, as visionOS has an app ask before
// ARKit tells it. A window of the app's asks, the first time, and the answer is kept for every
// app's next start in ~/.config/frametop/space-permissions.json ($FT_SPACE_PERMISSIONS: another
// file), which the viewer can edit. It's a courtesy between the viewer and an app that keeps to
// the SDK: ft-space itself tells the hands to any app that asks it.
import Foundation
import FTSpaceRuntime

@MainActor package final class HandsPermission {
    package static let shared = HandsPermission()

    /// Their answer, once they've given one.
    package private(set) var allowed: Bool?
    private var read = false
    private var waiting: [CheckedContinuation<Bool?, Never>] = []
    private var window: WindowHost?

    private init() {}

    private var file: URL {
        if let path = ProcessInfo.processInfo.environment["FT_SPACE_PERMISSIONS"], !path.isEmpty { return URL(fileURLWithPath: path) }
        return FileManager.default.homeDirectoryForCurrentUser.appendingPathComponent(".config/frametop/space-permissions.json")
    }
    private func saved() -> [String: [String: Bool]] {
        guard let data = try? Data(contentsOf: file) else { return [:] }
        return (try? JSONDecoder().decode([String: [String: Bool]].self, from: data)) ?? [:]
    }

    /// What they've answered before, without asking.
    package func known() -> Bool? {
        if !read {
            read = true
            allowed = saved()["hands"]?[Space.shared.appName]
        }
        return allowed
    }

    /// Their answer, asked for if they haven't given one: nil if they closed the window on it.
    package func ask() async -> Bool? {
        if let a = known() { return a }
        guard AppRuntime.shared != nil else { return nil }
        return await withCheckedContinuation { c in
            waiting.append(c)
            if window == nil { window = AppRuntime.shared?.open(spec()) }
            if window == nil { answer(nil) }
        }
    }

    private func spec() -> SceneSpec {
        let app = Space.shared.appName
        let why = Bundle.main.object(forInfoDictionaryKey: "NSHandsTrackingUsageDescription") as? String
        let s = SceneSpec(id: nil, title: app) { $0.build(HandsQuestion(app: app, why: why)) }
        s.defaultSize = Size3D(width: 520, height: 300, depth: 0)
        return s
    }

    /// The viewer's answer: nil when they closed the window, which is asked again another time.
    package func answer(_ yes: Bool?) {
        let asked = waiting
        waiting = []
        if let yes {
            allowed = yes
            var all = saved()
            all["hands", default: [:]][Space.shared.appName] = yes
            let coder = JSONEncoder()
            coder.outputFormatting = [.prettyPrinted, .sortedKeys]
            do {
                try FileManager.default.createDirectory(at: file.deletingLastPathComponent(), withIntermediateDirectories: true)
                try coder.encode(all).write(to: file, options: .atomic)
            } catch {
                fputs("\(Space.shared.appName): \(file.path): \(error.localizedDescription)\n", stderr)
            }
        }
        for c in asked { c.resume(returning: yes) }
        let w = window
        window = nil
        w?.dismiss()
    }

    /// Forgets what it read (the tests).
    package func reset() {
        allowed = nil
        read = false
        window = nil
        for c in waiting { c.resume(returning: nil) }
        waiting = []
    }
}

private struct HandsQuestion: View {
    let app: String
    let why: String?

    var body: some View {
        VStack(spacing: 18) {
            Text("“\(app)” would like to know where your hands are").font(.title3).multilineTextAlignment(.center)
            Text(why ?? "It can follow your fingers while its immersive space is open.").multilineTextAlignment(.center)
            HStack(spacing: 24) {
                Button("Don’t Allow") { HandsPermission.shared.answer(false) }
                Button("Allow") { HandsPermission.shared.answer(true) }
            }
        }
        .padding(32)
        .onDisappear { HandsPermission.shared.answer(nil) }
    }
}
