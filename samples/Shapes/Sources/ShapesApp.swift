import SwiftUI

@main
struct ShapesApp: App {
    var body: some Scene {
        WindowGroup {
            ContentView()
        }
        .defaultSize(width: 520, height: 320)

        WindowGroup(id: "shapes") {
            ShapesVolume()
        }
        .windowStyle(.volumetric)
        .defaultSize(width: 0.6, height: 0.6, depth: 0.6, in: .meters)
    }
}
