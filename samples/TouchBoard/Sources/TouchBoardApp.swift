import SwiftUI

@main
struct TouchBoardApp: App {
    var body: some Scene {
        WindowGroup {
            BoardView()
        }
        .defaultSize(width: 620, height: 470)
    }
}
