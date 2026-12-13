import Foundation

package enum Lure: String, Codable, CaseIterable {
    case worm = "Red worm", fly = "Mayfly", spoon = "Sun spoon"
    package var cost: Int {
        switch self { case .worm: 0; case .fly: 45; case .spoon: 110 }
    }
    package var color: Int {
        switch self { case .worm: 0xff6452; case .fly: 0x91ffe5; case .spoon: 0xffcb35 }
    }
}

package enum Reel: String, Codable, CaseIterable {
    case pine = "Pine", brass = "Brass", tide = "Tide"
    package var cost: Int {
        switch self { case .pine: 0; case .brass: 85; case .tide: 190 }
    }
    package var takeUp: Float {
        switch self { case .pine: 0.46; case .brass: 0.69; case .tide: 0.85 }
    }
    package var relief: Int {
        switch self { case .pine: 0; case .brass: 15; case .tide: 30 }
    }
}

package enum Rarity: String, Codable {
    case common = "Common", rare = "Rare", legendary = "Legendary"

    var multiplier: Int {
        switch self { case .common: 1; case .rare: 2; case .legendary: 4 }
    }
}

package struct Species: Equatable {
    package let name: String
    package let rarity: Rarity
    package let favorite: Lure
    package let color: Int
    let lengths: ClosedRange<Int>

    init(_ name: String, _ rarity: Rarity, _ favorite: Lure, _ color: Int, _ lengths: ClosedRange<Int>) {
        self.name = name
        self.rarity = rarity
        self.favorite = favorite
        self.color = color
        self.lengths = lengths
    }
}

package struct Fish: Equatable {
    package let species: Species
    package let cm: Int
    package var value: Int { cm * species.rarity.multiplier }
}

package enum Pond: String, Codable, CaseIterable {
    case garden = "Lily Garden", brook = "Maple Brook", moon = "Moon Spring"
    package var cost: Int {
        switch self { case .garden: 0; case .brook: 140; case .moon: 390 }
    }
    package var level: Int {
        switch self { case .garden: 1; case .brook: 2; case .moon: 3 }
    }
    package var stock: [Species] {
        switch self {
        case .garden:
            [Species("Sunfish", .common, .worm, 0xff8b39, 16...27),
             Species("Bluegill", .rare, .fly, 0x44cacf, 21...32),
             Species("Honey koi", .legendary, .spoon, 0xffc328, 33...44)]
        case .brook:
            [Species("Ruby carp", .common, .fly, 0xf24056, 26...38),
             Species("Mint trout", .rare, .spoon, 0x38db9d, 28...44),
             Species("Plum bass", .legendary, .worm, 0xae75fb, 39...53)]
        case .moon:
            [Species("Dusk perch", .common, .spoon, 0x528cff, 34...46),
             Species("Peach salmon", .rare, .worm, 0xff7796, 40...56),
             Species("Pearl koi", .legendary, .fly, 0xebf9ff, 48...68)]
        }
    }
}

package struct Creel: Codable, Equatable {
    package private(set) var gold = 0
    package private(set) var records: [String: Int] = [:]
    package private(set) var ponds: Set<Pond> = [.garden]
    package private(set) var reels: Set<Reel> = [.pine]
    package private(set) var lures: Set<Lure> = [.worm]
    package private(set) var pond = Pond.garden
    package private(set) var lure = Lure.worm
    package private(set) var reel = Reel.pine

    package init() {}

    mutating func land(_ fish: Fish) {
        records[fish.species.name] = max(records[fish.species.name] ?? 0, fish.cm)
        gold += fish.value
    }

    private mutating func pay(_ cost: Int) -> Bool {
        guard gold >= cost else { return false }
        gold -= cost
        return true
    }

    package mutating func choose(_ item: Lure) {
        guard lures.contains(item) || pay(item.cost) else { return }
        lures.insert(item)
        lure = item
    }

    package mutating func choose(_ item: Reel) {
        guard reels.contains(item) || pay(item.cost) else { return }
        reels.insert(item)
        reel = item
    }

    package mutating func choose(_ item: Pond) {
        guard ponds.contains(item) || pay(item.cost) else { return }
        ponds.insert(item)
        pond = item
    }
}
