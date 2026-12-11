import SwiftUI

/// What the board has been told: which keys are down, the most at once, and every press.
struct Tally {
    var down: Set<Int> = []
    var most = 0
    var pressed: [Int: Int] = [:]
    var total: Int { pressed.values.reduce(0, +) }

    mutating func change(_ key: Int, down now: Bool) {
        if now { down.insert(key) } else { down.remove(key) }
        most = max(most, down.count)
    }
    mutating func tap(_ key: Int) { pressed[key, default: 0] += 1 }
}

/// Ten keys, five for each hand, and a row of buttons from a fingertip's width up. Each shows how
/// often it was pressed, and lights up while it's held down.
struct BoardView: View {
    @State private var tally = Tally()

    private let keyColours: [Color] = [.red, .orange, .yellow, .green, .cyan, .blue, .indigo, .purple, .pink, .brown]
    private let sizes: [CGFloat] = [24, 36, 48, 64, 84]

    var body: some View {
        VStack(spacing: 24) {
            HStack(spacing: 28) {
                Text("Down: \(tally.down.count)")
                Text("Most at once: \(tally.most)")
                Text("Presses: \(tally.total)")
                Button("Reset") { tally = Tally() }
            }
            .font(.title3)

            HStack(spacing: 60) {
                hand(0..<5)
                hand(5..<10)
            }

            HStack(spacing: 18) {
                ForEach(0..<sizes.count, id: \.self) { i in
                    button(100 + i, width: sizes[i], height: sizes[i], colour: .teal)
                }
            }
        }
        .padding(32)
    }

    /// One hand's keys, as far apart as fingers are.
    private func hand(_ keys: Range<Int>) -> some View {
        HStack(spacing: 3) {
            ForEach(keys, id: \.self) { key in
                button(key, width: 24, height: 130, colour: keyColours[key])
            }
        }
    }

    private func button(_ key: Int, width: CGFloat, height: CGFloat, colour: Color) -> some View {
        Button { tally.tap(key) } label: {
            Text("\(tally.pressed[key, default: 0])")
                .font(width < 40 ? .caption : .title3)
                .foregroundStyle(.white)
                .frame(width: width, height: height)
        }
        .buttonStyle(KeyStyle(colour: colour) { tally.change(key, down: $0) })
    }
}

/// A key: its own colour, white while a finger holds it down.
struct KeyStyle: ButtonStyle {
    let colour: Color
    let changed: (Bool) -> Void

    func makeBody(configuration: Configuration) -> some View {
        configuration.label
            .background(configuration.isPressed ? Color.white : colour.opacity(0.75), in: RoundedRectangle(cornerRadius: 10))
            .onChange(of: configuration.isPressed) { _, now in changed(now) }
    }
}
