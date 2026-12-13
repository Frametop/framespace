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
                    VStack(spacing: 9) {
                        Text("Hold a fist or squeeze grip near the cork.")
                        Text("Flick forward to cast. Keep holding.")
                        Text("A small twitch tempts a cautious fish.")
                        Text("Turn your wrist with the fish to ease the line.")
                        Text("When it flops, circle the gold crank.")
                        Text("Grab the catch and let go to collect gold.")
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
