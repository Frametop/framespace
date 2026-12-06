import SwiftUI

struct ContentView: View {
    @Environment(\.openWindow) private var openWindow
    @State private var opened = 0

    var body: some View {
        VStack(spacing: 20) {
            Text("Shapes")
                .font(.largeTitle)
            Text(opened == 0 ? "Open the volume, then tap a shape or drag it." : "Opened \(opened) time\(opened == 1 ? "" : "s").")
                .font(.title3)
                .foregroundStyle(.secondary)
            Button("Open Volume") {
                openWindow(id: "shapes")
                opened += 1
            }
        }
        .padding(40)
        .glassBackgroundEffect()
    }
}
