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
    let audio = PondAudio()
    var catchInfo: String?
    var active = false
    var unavailable = false

    init() {
        let data = UserDefaults.standard.data(forKey: Self.key)
        gear = data.flatMap { try? JSONDecoder().decode(Creel.self, from: $0) } ?? Creel()
    }
}
