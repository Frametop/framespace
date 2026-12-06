import SwiftUI
import RealityKit

struct ContentView: View {
    @Environment(\.openWindow) private var openWindow

    var body: some View {
        VStack(spacing: 16) {
            Model3D(named: "Lantern") { model in
                model
                    .resizable()
                    .scaledToFit()
            } placeholder: {
                ProgressView()
            }
            .frame(width: 220, height: 220)

            Text("Lantern.usdz")
                .font(.title2)
            Button("Open in a Volume") {
                openWindow(id: "lantern")
            }
        }
        .padding(32)
        .glassBackgroundEffect()
    }
}
