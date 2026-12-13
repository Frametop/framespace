import SwiftUI
import Fishery

@main
struct FishSlopARApp: App {
    @State private var game = Game()

    var body: some Scene {
        WindowGroup {
            TackleBox().environment(game)
        }
        .defaultSize(width: 520, height: 350)
        .windowResizability(.contentSize)

        ImmersiveSpace(id: "pond") {
            FishingView().environment(game)
        }
    }
}
