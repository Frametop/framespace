import AVFAudio
import Foundation
import Observation
import Fishery

@MainActor @Observable final class PondAudio {
    enum Cue: String, CaseIterable {
        case lily, grip, cast, landing, nibble, spook, hook, dart, strain
        case slap, flick, crank, lift, snap, gold, rare, shop
    }
    enum Level: String, CaseIterable {
        case off = "Off", soft = "Soft", full = "Full"
        var gain: Float { self == .full ? 1 : self == .soft ? 0.43 : 0 }
    }

    private static let musicKey = "FishSlopAR.music", effectsKey = "FishSlopAR.effects"
    var music = Level(rawValue: UserDefaults.standard.string(forKey: musicKey) ?? "") ?? .soft {
        didSet { save(music, Self.musicKey); updateMusic() }
    }
    var effects = Level(rawValue: UserDefaults.standard.string(forKey: effectsKey) ?? "") ?? .full {
        didSet {
            save(effects, Self.effectsKey)
            for (cue, player) in players where cue != .lily { player.stop() }
            play(.nibble)
        }
    }

    @ObservationIgnored private var players: [Cue: AVAudioPlayer] = [:]
    @ObservationIgnored private var bed: Float = 1
    private func save(_ level: Level, _ key: String) {
        UserDefaults.standard.set(level.rawValue, forKey: key)
        UserDefaults.standard.synchronize()
    }

    func start() {
        guard players.isEmpty else { return }
        #if SWIFT_PACKAGE
        let bundle = Bundle.module
        #else
        let bundle = Bundle.main
        #endif
        for cue in Cue.allCases {
            guard let url = bundle.url(forResource: cue.rawValue, withExtension: "flac", subdirectory: "Audio"),
                  let player = try? AVAudioPlayer(contentsOf: url) else {
                print("Audio unavailable: \(cue.rawValue)")
                continue
            }
            players[cue] = player
        }
        players[.lily]?.numberOfLoops = -1
        updateMusic()
    }

    private func updateMusic() {
        guard let player = players[.lily] else { return }
        player.volume = music.gain * bed * 0.62
        if music == .off { player.pause() }
        else if !player.isPlaying { player.play() }
    }

    func play(_ cue: Cue, pan: Float = 0, gain: Float = 1) {
        guard effects != .off, let player = players[cue] else { return }
        player.volume = gain * effects.gain * 0.79
        player.pan = pan
        player.currentTime = 0
        player.play()
    }

    func packUp() {
        for (cue, player) in players where cue != .lily { player.stop() }
        bed = 1
        updateMusic()
    }

    /// Duck under the line and splashes, then ease back to the same bar.
    func duck(_ fighting: Bool, dt: Float) {
        let target: Float = fighting ? 0.46 : 1
        guard bed != target else { return }
        bed += (target - bed) * min(1, dt * (fighting ? 6 : 2))
        if abs(target - bed) < 0.002 { bed = target }
        updateMusic()
    }

    func change(to phase: Phase, from previous: Phase, water: Fishery) {
        switch phase {
        case .casting: play(.cast)
        case .approach: play(.landing, pan: water.splash.x)
        case .watching: play(.nibble, pan: water.splash.x)
        case .spooked: play(.spook, pan: water.splash.x)
        case .fighting:
            if previous != .tired { play(.hook) }
        case .lifting: play(.lift)
        case .escaped: play(.snap)
        case .released: play(water.hooked.species.rarity == .common ? .gold : .rare)
        default: break
        }
    }
}
