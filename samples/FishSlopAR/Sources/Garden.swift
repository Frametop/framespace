import RealityKit
import Fishery

typealias V = SIMD3<Float>
let up: V = [0, 1, 0]
let forward: V = [0, 0, 1]

@MainActor enum Garden {
    static let center: V = [0, 0, -3.35]

    static let sprayDrop: MeshResource = {
        var shape = GardenMesh()
        shape.oval(.zero, [0.047, 0.093, 0.047], sides: 6)
        return shape.mesh()
    }()
    static let shadowDisc: MeshResource = {
        var shape = GardenMesh()
        shape.arc(inner: 0, sweep: 2 * .pi, [0.5, 1, 0.5], segments: 12)
        return shape.mesh()
    }()
    static let lineTube: MeshResource = {
        var shape = GardenMesh()
        shape.cylinder(.zero, [0.003, 1, 0.003], sides: 6, capped: false)
        return shape.mesh()
    }()
    static let knobMesh: MeshResource = {
        var shape = GardenMesh()
        shape.oval(.zero, [0.061, 0.038, 0.038], sides: 10)
        return shape.mesh()
    }()
    static let foamRing: MeshResource = {
        var shape = GardenMesh()
        shape.arc(inner: 0.84, sweep: 2 * .pi, segments: 24)
        return shape.mesh()
    }()
    static let rippleRing: MeshResource = {
        var shape = GardenMesh()
        shape.arc(inner: 0.96, sweep: 2 * .pi, segments: 24)
        return shape.mesh()
    }()

    static func tint(_ rgb: Int, _ alpha: CGFloat = 1) -> UIColor {
        UIColor(red: CGFloat(rgb >> 16) / 255, green: CGFloat((rgb >> 8) & 255) / 255,
                blue: CGFloat(rgb & 255) / 255, alpha: alpha)
    }

    static func material(_ color: Int, glow: Bool = false, alpha: CGFloat = 1) -> any Material {
        let c = tint(color, alpha)
        return glow ? UnlitMaterial(color: c) : SimpleMaterial(color: c, isMetallic: false)
    }

    @discardableResult static func form(_ parent: Entity, _ mesh: MeshResource, _ position: V,
                                        _ size: V, _ color: Int, glow: Bool = false, alpha: CGFloat = 1) -> Entity {
        let e = ModelEntity(mesh: mesh, materials: [material(color, glow: glow, alpha: alpha)])
        e.position = position
        e.scale = size
        parent.addChild(e)
        return e
    }

    static func span(_ e: Entity, _ a: V, _ b: V) {
        let axis = b - a
        let len = length(axis)
        var t = e.transform
        t.translation = (a + b) * 0.5
        t.scale.y = max(0.0001, len)
        if len > 0.0001 { t.rotation = simd_quatf(from: up, to: axis / len) }
        e.transform = t
    }

    // MARK: cached static pond

    private struct PondAssets {
        let opaque: MeshResource
        let opaqueMaterials: [any Material]
        let surface: MeshResource
        let glints: MeshResource
    }
    private static var pondCache: [Pond: PondAssets] = [:]

    private static func assets(for pond: Pond) -> PondAssets {
        if let cached = pondCache[pond] { return cached }
        let water = [[0x146a78, 0x115e70, 0x0e546a, 0x0c4b64],
                     [0x19624e, 0x15574d, 0x124e4c, 0x10474b],
                     [0x303f79, 0x293a70, 0x243669, 0x1f3262]][pond.level - 1]
        let bloom = [0xff8db6, 0xff8339, 0xcdadff][pond.level - 1]

        var parts: [GardenMesh] = []
        var mats: [any Material] = []
        func add(_ mesh: GardenMesh, _ color: Int, glow: Bool = false) {
            guard !mesh.isEmpty else { return }
            parts.append(mesh)
            mats.append(material(color, glow: glow))
        }

        // Outer basin rim (only the ring outside the water bands is visible).
        var rim = GardenMesh()
        rim.arc([0, 0.019, 0], inner: 0.89, sweep: 2 * .pi, [1.225, 1, 0.935], segments: 32)
        rim.cylinder([0, 0.007, 0], [2.45, 0.024, 1.87], sides: 32, capped: false)
        add(rim, 0x335347, glow: true)

        // Concentric water floor bands.
        for i in water.indices {
            let r = 1.125 - Float(i) * 0.16
            let inner = i == water.count - 1 ? 0 : (r - 0.16) / r
            var band = GardenMesh()
            band.arc([0, 0.03, 0], inner: inner, sweep: 2 * .pi, [r, 1, r * 0.747], segments: 32)
            add(band, water[i], glow: true)
        }

        // Stones, reeds, lily pads, petals, and flower centers baked by color.
        var beds: [Int: GardenMesh] = [:]
        var order: [Int] = []
        func bed(_ color: Int, _ build: (inout GardenMesh) -> Void) {
            if beds[color] == nil { order.append(color) }
            build(&beds[color, default: GardenMesh()])
        }
        let stone = [0x72807d, 0xa8a698, 0x7a8f90, 0xb2bca8, 0x627471]
        for n in 0..<76 {
            let a = Float(n) * .pi / 38
            let p = V(1.155 * cos(a), 0.069, 0.867 * sin(a))
            let size = V(0.11 + 0.03 * cos(5 * a), 0.20 + 0.032 * sin(7 * a), 0.135)
            bed(stone[n % 5]) { $0.oval(p, size, simd_quatf(angle: -a, axis: up), sides: 10) }
            if n % 7 == 1 {
                for i in -2...2 {
                    let color = i % 2 == 0 ? 0x86bb54 : 0x4f9952
                    bed(color) {
                        $0.oval(p + [Float(i) * 0.014, 0.11, 0],
                                [0.021, 0.33 - 0.042 * abs(Float(i)), 0.018],
                                simd_quatf(angle: -Float(i) * 0.16, axis: forward), sides: 6)
                    }
                }
            }
        }
        for (n, p) in [V(-0.81, 0.16, -0.31), V(-0.62, 0.16, -0.48), V(0.84, 0.16, 0.24),
                       V(0.72, 0.16, 0.44), V(0.32, 0.16, -0.64), V(-0.95, 0.16, 0.09), V(-0.85, 0.16, 0.24),
                       V(0.62, 0.16, -0.51), V(0.77, 0.16, -0.39), V(-0.20, 0.16, -0.69)].enumerated() {
            let r: Float = n % 2 == 0 ? 0.079 : 0.057
            let padColor = n % 2 == 0 ? 0x66ba60 : 0x94cf68
            bed(padColor) { $0.arc(p, inner: 0, sweep: 5.83, [r, 1, r], simd_quatf(angle: Float(n) * 2, axis: up), segments: 20) }
            if n % 2 == 0 {
                for i in 0..<7 {
                    let a = Float(i) * 2 * .pi / 7
                    let spin = simd_quatf(angle: -a, axis: up) * simd_quatf(angle: 0.58, axis: forward)
                    bed(bloom) {
                        $0.oval(p + [0.019 * cos(a), 0.036, 0.019 * sin(a)],
                                [0.054, 0.044, 0.025], spin, sides: 6)
                    }
                }
                bed(0xffd340) { $0.oval(p + up * 0.04, [0.035, 0.055, 0.035], sides: 8) }
            }
        }
        for color in order { add(beds[color]!, color) }

        var surface = GardenMesh()
        surface.arc([0, 0.155, 0], inner: 0, sweep: 2 * .pi, [1.115, 1, 0.83], segments: 32)
        var glints = GardenMesh()
        for i in 0..<10 {
            let r = 0.8 + sin(Float(i) * 5) * 0.15
            glints.arc([0, 0.157, 0], inner: 0.989, sweep: 0.4, [r, 1, r * 0.73],
                       simd_quatf(angle: Float(i) * 0.627, axis: up), segments: 8)
        }
        let built = PondAssets(opaque: GardenMesh.combine(parts), opaqueMaterials: mats,
                               surface: surface.mesh(), glints: glints.mesh())
        pondCache[pond] = built
        return built
    }

    static func plant(_ root: Entity, _ pond: Pond) {
        let basin = Entity()
        basin.position = center
        basin.scale = [Fishery.metres, 1, Fishery.metres]
        root.addChild(basin)
        let a = assets(for: pond)
        basin.addChild(ModelEntity(mesh: a.opaque, materials: a.opaqueMaterials))
        form(basin, a.surface, .zero, .one, 0x54e5e4, glow: true, alpha: 0.16)
        form(basin, a.glints, .zero, .one, 0xb6f9f4, glow: true, alpha: 0.48)
    }

    // MARK: cached multi-material fish and float

    // Keep the tail separate for animation. The five body materials share one mesh.
    private static let fishMeshes: (body: MeshResource, tail: MeshResource) = {
        var flank = GardenMesh(), tail = GardenMesh(), belly = GardenMesh()
        var pupils = GardenMesh(), glints = GardenMesh(), stripes = GardenMesh()
        flank.oval(.zero, [0.74, 0.39, 0.32], sides: 12)
        flank.oval([-0.055, 0.17, 0], [0.32, 0.15, 0.057], sides: 8)
        belly.oval([0.045, -0.068, 0], [0.6, 0.286, 0.31], sides: 10)
        for sign: Float in [-1, 1] {
            tail.oval([-0.112, sign * 0.073, 0], [0.28, 0.145, 0.075], simd_quatf(angle: -sign * 0.61, axis: forward), sides: 8)
            flank.oval([-0.018, -0.04, sign * 0.163], [0.19, 0.06, 0.11], sides: 8)
            let eye = V(0.218, 0.063, sign * 0.114)
            belly.oval(eye, V(repeating: 0.1), sides: 8)
            pupils.oval(eye + [0.016, 0.009, sign * 0.022], V(repeating: 0.074), sides: 6)
            glints.oval(eye + [0.023, 0.03, sign * 0.05], V(repeating: 0.022), sides: 6)
        }
        for n in 0..<3 {
            let x = Float(n) * 0.102 - 0.175
            stripes.oval([x, 0.127, 0], [0.046, 0.145, 0.207], sides: 6)
        }
        return (GardenMesh.combine([flank, belly, pupils, glints, stripes]), tail.mesh())
    }()

    private static let sharedBelly = material(0xffedc5)
    private static let sharedPupils = material(0x142338)
    private static let sharedGlints = material(0xffffff, glow: true)
    private static let commonStripes = material(0xfff6dc)
    private static let legendStripes = material(0xffe07c)

    static func fish(_ root: Entity, _ fish: Fish) -> (body: Entity, tail: Entity) {
        let flankMat = material(fish.species.color)
        let stripeMat = fish.species.rarity == .legendary ? legendStripes : commonStripes
        let body = ModelEntity(mesh: fishMeshes.body,
                               materials: [flankMat, sharedBelly, sharedPupils, sharedGlints, stripeMat])
        root.addChild(body)
        let tail = ModelEntity(mesh: fishMeshes.tail, materials: [flankMat])
        tail.position = [-0.29, 0, 0]
        body.addChild(tail)
        return (body, tail)
    }

    private static let floatMesh: MeshResource = {
        var base = GardenMesh(), top = GardenMesh(), antenna = GardenMesh()
        base.oval(.zero, V(repeating: 0.059), sides: 10)
        top.oval(up * (0.32 * 0.059), [0.81, 0.68, 0.81] * 0.059, sides: 10)
        antenna.cylinder(up * (0.84 * 0.059), [0.14, 0.66, 0.14] * 0.059, sides: 8)
        return GardenMesh.combine([base, top, antenna])
    }()

    static func bobber(_ root: Entity, lure: Lure) -> Entity {
        let e = ModelEntity(mesh: floatMesh,
                            materials: [material(lure.color, glow: true), material(0xfffae6), material(0xff492a)])
        root.addChild(e)
        return e
    }
}
