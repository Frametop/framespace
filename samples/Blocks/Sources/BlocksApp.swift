import SwiftUI

@main
struct BlocksApp: App {
    @State private var score = Score()

    var body: some Scene {
        WindowGroup {
            PanelView()
                .environment(score)
        }
        .defaultSize(width: 460, height: 340)

        // an app sees hands only in an immersive space
        ImmersiveSpace(id: "table") {
            TableView()
                .environment(score)
        }
    }
}
