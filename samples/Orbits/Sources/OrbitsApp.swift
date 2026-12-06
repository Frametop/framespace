import SwiftUI

@main
struct OrbitsApp: App {
    init() {
        OrbitComponent.registerComponent()
        OrbitSystem.registerSystem()
    }

    var body: some Scene {
        WindowGroup {
            OrbitsVolume()
        }
        .windowStyle(.volumetric)
        .defaultSize(width: 0.7, height: 0.5, depth: 0.7, in: .meters)
    }
}
