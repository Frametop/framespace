import SwiftUI
import Fishery

struct TackleBox: View {
    @Environment(Game.self) private var game
    @Environment(\.openImmersiveSpace) private var openPond
    @Environment(\.dismissImmersiveSpace) private var closePond
    @State private var page = "Fish"
    private var gear: Creel { game.gear }

    var body: some View {
        VStack(spacing: 15) {
            if game.active {
                HStack(spacing: 18) {
                    Text("\(gear.gold) gold").font(.headline).foregroundStyle(.yellow)
                    Button("Pack up") {
                        Task {
                            await closePond()
                            game.active = false
                        }
                    }
                }
            } else {
                HStack(spacing: 32) {
                    Text("FishSlop AR").font(.largeTitle)
                    Text("\(gear.gold) gold").font(.title2).foregroundStyle(.yellow)
                }
                HStack(spacing: 8) {
                    ForEach(["Fish", "Ponds", "Lures", "Reels"], id: \.self) { name in
                        Button(name) { page = name }.disabled(page == name)
                    }
                }
                if page == "Fish" {
                    Text(gear.pond.rawValue).font(.title2).foregroundStyle(.mint)
                    Text("\(gear.lure.rawValue)   ·   \(gear.reel.rawValue) reel")
                    Button("Go fishing") {
                        Task {
                            if case .opened = await openPond(id: "pond") {
                                game.active = true
                            } else { game.unavailable = true }
                        }
                    }
                    .buttonStyle(.borderedProminent).tint(.teal)
                    Text(game.unavailable ? "Close the other immersive space and try again." : "Grasp the cork or aim and hold grip or trigger.")
                } else {
                    shop
                }
            }
        }
        .padding(16)
        .frame(width: game.active ? 225 : 520, height: game.active ? 78 : 350)
    }

    @ViewBuilder private var shop: some View {
        if page == "Ponds" {
            ForEach(Pond.allCases, id: \.self) { pond in
                row(pond.rawValue, "Level \(pond.level)", pond.cost, gear.pond == pond, gear.ponds.contains(pond)) {
                    game.gear.choose(pond)
                }
            }
        } else if page == "Lures" {
            ForEach(Lure.allCases, id: \.self) { lure in
                let species = gear.pond.stock.first { $0.favorite == lure }!
                let best = gear.records[species.name].map { " · \($0) cm" } ?? ""
                row(lure.rawValue, species.name + best, lure.cost, gear.lure == lure, gear.lures.contains(lure)) {
                    game.gear.choose(lure)
                }
            }
        } else {
            ForEach(Reel.allCases, id: \.self) { reel in
                let stats = "\(Int((reel.takeUp * 100).rounded())) cm/turn   -\(reel.relief)% strain"
                row(reel.rawValue, stats, reel.cost, gear.reel == reel, gear.reels.contains(reel)) {
                    game.gear.choose(reel)
                }
            }
        }
    }

    private func row(_ name: String, _ stats: String, _ cost: Int, _ equipped: Bool, _ owned: Bool,
                     _ buy: @escaping () -> Void) -> some View {
        HStack(spacing: 8) {
            Text(name).frame(width: 130, alignment: .leading)
            Text(stats).font(.subheadline).foregroundStyle(.mint).frame(width: 188)
            Button(equipped ? "In use" : owned ? "Select" : "\(cost) gold", action: buy)
                .disabled(equipped || (!owned && gear.gold < cost))
        }
    }
}
