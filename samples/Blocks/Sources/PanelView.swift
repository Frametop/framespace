import SwiftUI

/// Brings the table out and puts it away, and says what's happened on it.
struct PanelView: View {
    @Environment(Score.self) private var score
    @Environment(\.openImmersiveSpace) private var openImmersiveSpace
    @Environment(\.dismissImmersiveSpace) private var dismissImmersiveSpace
    @State private var out = false

    var body: some View {
        VStack(spacing: 20) {
            Text("Blocks")
                .font(.largeTitle)
            if out {
                Text(score.handsAllowed ? "Push with your hands. Take one between your thumb and a finger, and let go to throw it."
                                        : "Without your hands, pull a block along with the laser.")
                HStack(spacing: 28) {
                    Text("Pushed: \(score.pushed)")
                    Text("Bumps: \(score.bumps)")
                    Text("Thrown: \(score.thrown)")
                }
                .font(.title3)
                HStack(spacing: 16) {
                    Button("Stack Again") { score.stackAgain() }
                    Button("Put Away") {
                        out = false
                        Task { await dismissImmersiveSpace() }
                    }
                }
            } else {
                Text("A table of blocks, half a metre in front of you.")
                Button("Bring Out the Table") {
                    Task {
                        if case .opened = await openImmersiveSpace(id: "table") { out = true }
                    }
                }
            }
        }
        .padding(32)
    }
}
