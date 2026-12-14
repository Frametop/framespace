import SwiftUI
import Fishery

struct TackleBox: View {
    @Environment(Game.self) private var game
    @Environment(\.openImmersiveSpace) private var openPond
    @Environment(\.dismissImmersiveSpace) private var closePond
    @State private var page = "Fish"
    private var gear: Creel { game.gear }

    var body: some View {
        VStack(spacing: game.active && game.catchInfo == nil ? 0 : 15) {
            if game.active {
                if let info = game.catchInfo {
                    Text(info).font(.headline).foregroundStyle(.yellow)
                }
                Button {
                    Task {
                        await closePond()
                        game.active = false
                    }
                } label: {
                    Text("Pack up").font(.headline).frame(width: 108, height: 28)
                }
                .buttonStyle(.borderedProminent).tint(.teal)
            } else {
                HStack(spacing: 32) {
                    Text("FishSlop AR").font(.largeTitle)
                    Button("Sound") { page = "Sound" }.disabled(page == "Sound")
                    Text("\(gear.gold) gold").font(.title2).foregroundStyle(.yellow)
                }
                HStack(spacing: 8) {
                    ForEach(["Fish", "Ponds", "Lures", "Reels", "Tips"], id: \.self) { name in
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
                    Text(game.unavailable ? "Close the other immersive space and try again." : "Close a fist around the cork or squeeze grip.")
                } else if page == "Sound" {
                    levels("Music", game.audio.music) { game.audio.music = $0 }
                    levels("Effects", game.audio.effects) { game.audio.effects = $0 }
                } else if page == "Tips" {
                    VStack(alignment: .leading, spacing: 4) {
                        Text("1. Close a fist or squeeze the grip near the cork.")
                        Text("2. Raise the rod, then flick it forward to cast.")
                        Text("3. Bold fish bite at once. Wary ones need a gentle twitch.")
                        Text("4. In the fight, point the rod the way the fish darts.")
                        Text("5. The wrong way strains the line. Listen for the splash.")
                        Text("6. When it flops, circle the gold crank to reel it in.")
                        Text("7. Reel fast: it fights again after a few seconds.")
                        Text("8. Grab the fish beside you and let go for gold.")
                        Text("9. Each fish has a favourite lure. Gold buys gear and ponds.")
                    }
                    .font(.subheadline)
                } else {
                    shop
                }
            }
        }
        .onAppear { game.audio.start() }
        .padding(16)
        .frame(width: game.active ? (game.catchInfo == nil ? 184 : 440) : 520,
               height: game.active ? (game.catchInfo == nil ? 92 : 136) : 350)
    }

    private func levels(_ label: String, _ current: PondAudio.Level,
                        select: @escaping (PondAudio.Level) -> Void) -> some View {
        HStack(spacing: 10) {
            Text(label).font(.headline).frame(width: 85)
            ForEach(PondAudio.Level.allCases, id: \.self) { level in
                Button(level.rawValue) { select(level) }
                    .buttonStyle(.borderedProminent)
                    .tint(level == current ? .teal : .gray)
            }
        }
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
            Button(equipped ? "In use" : owned ? "Select" : "\(cost) gold") {
                buy()
                game.audio.play(owned ? .grip : .shop)
            }
            .disabled(equipped || (!owned && gear.gold < cost))
        }
    }
}
