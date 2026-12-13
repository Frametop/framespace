import RealityKit
import Fishery

typealias V = SIMD3<Float>
let up: V = [0, 1, 0]
let forward: V = [0, 0, 1]

@MainActor enum Garden {
    static let center: V = [0, 0, -3.35]
    static let sphere: MeshResource = {
        var shape = GardenMesh()
        shape.oval(.zero, .one, sides: 12)
        return shape.mesh()
    }()
    static let cylinder = MeshResource.generateCylinder(height: 1, radius: 0.5)
    static let cube = MeshResource.generateBox(size: 1)

    static func tint(_ rgb: Int, _ alpha: CGFloat = 1) -> UIColor {
        UIColor(red: CGFloat(rgb >> 16) / 255, green: CGFloat((rgb >> 8) & 255) / 255,
                blue: CGFloat(rgb & 255) / 255, alpha: alpha)
    }

    @discardableResult static func form(_ parent: Entity, _ mesh: MeshResource, _ position: V,
                                       _ size: V, _ color: Int, glow: Bool = false, alpha: CGFloat = 1) -> Entity {
        let c = tint(color, alpha)
        let material: any Material = glow ? UnlitMaterial(color: c) : SimpleMaterial(color: c, isMetallic: false)
        let e = ModelEntity(mesh: mesh, materials: [material])
        e.position = position
        e.scale = size
        parent.addChild(e)
        return e
    }

    static func span(_ e: Entity, _ a: V, _ b: V) {
        let axis = b - a
        e.position = (a + b) / 2
        e.scale.y = max(0.0001, length(axis))
        if length(axis) > 0.0001 { e.orientation = simd_quatf(from: up, to: normalize(axis)) }
    }

    /// A flat annulus for ripples, or a notched disc for a lily pad.
    static func arc(inner: Float, sweep: Float) -> MeshResource {
        var vertices = [V](), triangles = [UInt32]()
        for i in 0...40 {
            let a = sweep * Float(i) / 40
            let p = V(cos(a), 0, sin(a))
            vertices += [p, p * inner]
            let j = UInt32(i * 2)
            if i > 0 { triangles += [j-2, j-1, j, j, j-1, j+1] }
        }
        var descriptor = MeshDescriptor()
        descriptor.positions = MeshBuffers.Positions(vertices)
        descriptor.primitives = .triangles(triangles)
        return try! MeshResource.generate(from: [descriptor])
    }

    static func plant(_ root: Entity, _ pond: Pond) {
        let basin = Entity()
        basin.position = center
        basin.scale = [Fishery.metres, 1, Fishery.metres]
        root.addChild(basin)
        let water = [[0x146a78, 0x115e70, 0x0e546a, 0x0c4b64],
                     [0x19624e, 0x15574d, 0x124e4c, 0x10474b],
                     [0x303f79, 0x293a70, 0x243669, 0x1f3262]][pond.level - 1]
        let bloom = [0xff8db6, 0xff8339, 0xcdadff][pond.level - 1]
        // The concentric bands meet at their rims. Only the surface above
        // the swimming fish needs to blend with what's underneath.
        form(basin, cylinder, [0, 0.007, 0], [2.45, 0.024, 1.87], 0x335347, glow: true)
        for i in water.indices {
            let r = 1.125 - Float(i) * 0.16
            let inner = i == water.count - 1 ? 0 : (r - 0.16) / r
            form(basin, arc(inner: inner, sweep: 2 * .pi), [0, 0.03, 0], [r, 1, r * 0.747], water[i], glow: true)
        }
        form(basin, arc(inner: 0, sweep: 2 * .pi), [0, 0.155, 0], [1.115, 1, 0.83],
             0x54e5e4, glow: true, alpha: 0.16)
        let glint = arc(inner: 0.989, sweep: 0.4)
        for i in 0..<10 {
            let r = 0.8 + sin(Float(i) * 5) * 0.15
            let sheen = form(basin, glint, [0, 0.157, 0], [r, 1, r * 0.73], 0xb6f9f4, glow: true, alpha: 0.48)
            sheen.orientation = simd_quatf(angle: Float(i) * 0.627, axis: up)
        }
        var beds: [Int: GardenMesh] = [:]
        let stone = [0x72807d, 0xa8a698, 0x7a8f90, 0xb2bca8, 0x627471]
        for n in 0..<76 {
            let a = Float(n) * .pi / 38
            let p = V(1.155 * cos(a), 0.069, 0.867 * sin(a))
            let size = V(0.11 + 0.03 * cos(5*a), 0.20 + 0.032 * sin(7*a), 0.135)
            beds[stone[n % 5], default: GardenMesh()].oval(p, size, simd_quatf(angle: -a, axis: up), sides: 12)
            if n % 7 == 1 {
                for i in -2...2 {
                    let color = i % 2 == 0 ? 0x86bb54 : 0x4f9952
                    beds[color, default: GardenMesh()].oval(p + [Float(i) * 0.014, 0.11, 0],
                        [0.021, 0.33 - 0.042 * abs(Float(i)), 0.018], simd_quatf(angle: -Float(i) * 0.16, axis: forward))
                }
            }
        }
        let pad = arc(inner: 0, sweep: 5.83)
        for (n, p) in [V(-0.81, 0.16, -0.31), V(-0.62, 0.16, -0.48), V(0.84, 0.16, 0.24),
                       V(0.72, 0.16, 0.44), V(0.32, 0.16, -0.64), V(-0.95, 0.16, 0.09), V(-0.85, 0.16, 0.24),
                       V(0.62, 0.16, -0.51), V(0.77, 0.16, -0.39), V(-0.20, 0.16, -0.69)].enumerated() {
            let r: Float = n % 2 == 0 ? 0.079 : 0.057
            let leaf = form(basin, pad, p, [r, 1, r], n % 2 == 0 ? 0x66ba60 : 0x94cf68)
            leaf.orientation = simd_quatf(angle: Float(n) * 2, axis: up)
            if n % 2 == 0 {
                for i in 0..<7 {
                    let a = Float(i) * 2 * .pi / 7
                    let spin = simd_quatf(angle: -a, axis: up) * simd_quatf(angle: 0.58, axis: forward)
                    beds[bloom, default: GardenMesh()].oval(p + [0.019 * cos(a), 0.036, 0.019 * sin(a)],
                                                          [0.054, 0.044, 0.025], spin)
                }
                form(basin, sphere, p + up * 0.04, [0.035, 0.055, 0.035], 0xffd340)
            }
        }
        for (color, bed) in beds { form(basin, bed.mesh(), .zero, .one, color) }
    }

    // Keep the tail separate for animation. The fish share the
    // remaining meshes, even when their sizes and markings differ.
    private static let fishParts: (flank: MeshResource, tail: MeshResource, belly: MeshResource,
                                   pupils: MeshResource, glints: MeshResource, stripes: MeshResource) = {
        var flank = GardenMesh(), tail = GardenMesh(), belly = GardenMesh()
        var pupils = GardenMesh(), glints = GardenMesh(), stripes = GardenMesh()
        flank.oval(.zero, [0.74, 0.39, 0.32], sides: 16)
        flank.oval([-0.055, 0.17, 0], [0.32, 0.15, 0.057])
        belly.oval([0.045, -0.068, 0], [0.6, 0.286, 0.31], sides: 14)
        for sign: Float in [-1, 1] {
            tail.oval([-0.112, sign * 0.073, 0], [0.28, 0.145, 0.075], simd_quatf(angle: -sign * 0.61, axis: forward))
            flank.oval([-0.018, -0.04, sign * 0.163], [0.19, 0.06, 0.11])
            let eye = V(0.218, 0.063, sign * 0.114)
            belly.oval(eye, V(repeating: 0.1))
            pupils.oval(eye + [0.016, 0.009, sign * 0.022], V(repeating: 0.074))
            glints.oval(eye + [0.023, 0.03, sign * 0.05], V(repeating: 0.022), sides: 8)
        }
        for n in 0..<3 {
            let x = Float(n) * 0.102 - 0.175
            stripes.oval([x, 0.127, 0], [0.046, 0.145, 0.207])
        }
        return (flank.mesh(), tail.mesh(), belly.mesh(), pupils.mesh(), glints.mesh(), stripes.mesh())
    }()

    static func fish(_ root: Entity, _ fish: Fish) -> (body: Entity, tail: Entity) {
        let color = fish.species.color
        let body = form(root, fishParts.flank, .zero, .one, color)
        let tail = form(body, fishParts.tail, [-0.29, 0, 0], .one, color)
        form(body, fishParts.belly, .zero, .one, 0xffedc5)
        form(body, fishParts.pupils, .zero, .one, 0x142338)
        form(body, fishParts.glints, .zero, .one, 0xffffff, glow: true)
        form(body, fishParts.stripes, .zero, .one, fish.species.rarity == .legendary ? 0xffe07c : 0xfff6dc)
        return (body, tail)
    }
}
