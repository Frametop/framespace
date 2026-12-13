import Foundation
import Observation
import Fishery

@MainActor @Observable final class Game {
    private static let key = "FishSlopAR.creel.v1"
    var gear: Creel {
        didSet {
            if let data = try? JSONEncoder().encode(gear) {
                UserDefaults.standard.set(data, forKey: Self.key)
                // The launcher can stop the app immediately after a catch.
                UserDefaults.standard.synchronize()
            }
        }
    }
    var cue = ""
    var detail = ""
    var tired = false
    var active = false
    var unavailable = false

    init() {
        let data = UserDefaults.standard.data(forKey: Self.key)
        gear = data.flatMap { try? JSONDecoder().decode(Creel.self, from: $0) } ?? Creel()
    }

    func describe(_ water: Fishery) {
        let message: (String, String)
        switch water.phase {
        case .ready: message = ("Cast your line", "Hold the cork and flick forward. Keep your grip.")
        case .casting: message = ("Casting", "Watch the float")
        case .approach: message = ("A fish is coming", "Keep the rod still")
        case .watching: message = ("It's watching", "Twitch the rod or turn the crank a quarter turn")
        case .biting: message = ("Easy now", "Hold still while it bites")
        case .spooked: message = ("Spooked", "Try one small twitch next time")
        case .fighting:
            let side = water.direction < 0 ? "←  Turn wrist left" : "Turn wrist right  →"
            message = (side, "Tension  \(Int(water.tension * 10) * 10)%     Fatigue  \(Int(water.fatigue * 10) * 10)%")
        case .tired:
            message = ("Tired! Turn the gold crank", "\(Int(ceil(water.tiredTime - water.age)))s left     \(Int(water.progress * 100))% reeled in")
        case .lifting: message = ("Here it comes", "Let go of the crank")
        case .reachable: message = ("Grab the fish", "Pinch or hold the trigger")
        case .held, .released:
            let fish = water.hooked
            let action = water.phase == .held ? "Release for" : "Earned"
            message = ("\(fish.species.name)   ·   \(fish.cm) cm", "\(fish.species.rarity.rawValue)    \(action) \(fish.value) gold")
        case .escaped: message = ("Line snapped", "Follow the next fish to ease tension")
        }
        if tired != (water.phase == .tired) { tired = water.phase == .tired }
        if cue != message.0 { cue = message.0 }
        if detail != message.1 { detail = message.1 }
    }
}
