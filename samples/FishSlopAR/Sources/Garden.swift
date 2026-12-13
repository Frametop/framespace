import RealityKit
import Fishery

typealias V = SIMD3<Float>
let up: V = [0, 1, 0]
let forward: V = [0, 0, 1]

@MainActor enum Garden {
    static let center: V = [0, 0, -1.78]
    // Share one light mesh across the stones, fish and flowers.
    static let sphere: MeshResource = {
        var normals = [V](), faces = [UInt32]()
        for row in 0...10 {
            let tilt = Float(row) * .pi / 10
            for col in 0..<20 {
                let a = Float(col) * .pi / 10
                normals.append([sin(tilt) * sin(a), cos(tilt), sin(tilt) * cos(a)])
                if row < 10 {
                    let i = UInt32(20 * row + col), j = UInt32(20 * row + (col + 1) % 20)
                    if row > 0 { faces += [i, i+20, j] }
                    if row < 9 { faces += [j, i+20, j+20] }
                }
            }
        }
        var mesh = MeshDescriptor()
        mesh.positions = MeshBuffers.Positions(normals.map { $0 * 0.5 })
        mesh.normals = MeshBuffers.Normals(normals)
        mesh.primitives = .triangles(faces)
        return try! MeshResource.generate(from: [mesh])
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
        root.addChild(basin)
        let water = [0x146a78, 0x19624e, 0x303f79][pond.level - 1]
        let bloom = [0xff8db6, 0xff8339, 0xcdadff][pond.level - 1]
        form(basin, cylinder, [0, 0.007, 0], [2.45, 0.024, 1.87], 0x335347)
        form(basin, cylinder, [0, 0.023, 0], [2.25, 0.015, 1.68], water, glow: true)
        form(basin, cylinder, [0, 0.155, 0], [2.23, 0.002, 1.66], 0x54e5e4, glow: true, alpha: 0.16)
        // Shallows around a deeper pool, with broken reflections near the edge.
        for i in 0..<3 {
            let size = Float(i) * 0.33
            form(basin, cylinder, [0, 0.033 + 0.003 * Float(i), 0],
                 [1.97 - size, 0.002, 1.46 - size * 0.75], 0x052347, glow: true, alpha: 0.17)
        }
        let glint = arc(inner: 0.989, sweep: 0.4)
        for i in 0..<10 {
            let r = 0.8 + sin(Float(i) * 5) * 0.15
            let sheen = form(basin, glint, [0, 0.157, 0], [r, 1, r * 0.73], 0xb6f9f4, glow: true, alpha: 0.48)
            sheen.orientation = simd_quatf(angle: Float(i) * 0.627, axis: up)
        }
        let stone = [0x72807d, 0xa8a698, 0x7a8f90, 0xb2bca8, 0x627471]
        for n in 0..<38 {
            let a = Float(n) * .pi / 19
            let p = V(1.155 * cos(a), 0.069, 0.867 * sin(a))
            let size = V(0.18 + 0.05 * cos(5*a), 0.185 + 0.028 * sin(7*a), 0.24)
            form(basin, sphere, p, size, stone[n % 5]).orientation = simd_quatf(angle: -a, axis: up)
            if n % 5 == 1 {
                for i in -2...2 {
                    let leaf = form(basin, sphere, p + [Float(i) * 0.026, 0.11, 0],
                                    [0.035, 0.23 - 0.032 * abs(Float(i)), 0.03], i % 2 == 0 ? 0x86bb54 : 0x4f9952)
                    leaf.orientation = simd_quatf(angle: -Float(i) * 0.32, axis: forward)
                }
            }
        }
        let pad = arc(inner: 0, sweep: 5.83)
        for (n, p) in [V(-0.81, 0.16, -0.31), V(-0.62, 0.16, -0.48), V(0.84, 0.16, 0.24),
                       V(0.72, 0.16, 0.44), V(0.32, 0.16, -0.64)].enumerated() {
            let r: Float = n % 2 == 0 ? 0.118 : 0.085
            let leaf = form(basin, pad, p, [r, 1, r], n % 2 == 0 ? 0x66ba60 : 0x94cf68)
            leaf.orientation = simd_quatf(angle: Float(n) * 2, axis: up)
            if n % 2 == 0 {
                for i in 0..<7 {
                    let a = Float(i) * 2 * .pi / 7
                    let petal = form(basin, sphere, p + [0.03 * cos(a), 0.029, 0.03 * sin(a)],
                                     [0.083, 0.027, 0.036], bloom)
                    petal.orientation = simd_quatf(angle: -a, axis: up) * simd_quatf(angle: 0.58, axis: forward)
                }
                form(basin, sphere, p + up * 0.04, [0.05, 0.04, 0.05], 0xffd340)
            }
        }
    }

    static func fish(_ root: Entity, _ fish: Fish) -> (body: Entity, tail: Entity) {
        let body = Entity(), tail = Entity()
        root.addChild(body)
        let color = fish.species.color
        form(body, sphere, .zero, [0.74, 0.39, 0.32], color)
        form(body, sphere, [0.045, -0.068, 0], [0.6, 0.286, 0.31], 0xffedc5)
        form(body, sphere, [-0.055, 0.17, 0], [0.32, 0.15, 0.057], color)
        body.addChild(tail)
        tail.position.x = -0.29
        for sign: Float in [-1, 1] {
            let fin = form(tail, sphere, [-0.112, sign * 0.073, 0], [0.28, 0.145, 0.075], color)
            fin.orientation = simd_quatf(angle: -sign * 0.61, axis: forward)
            form(body, sphere, [-0.018, -0.04, sign * 0.163], [0.19, 0.06, 0.11], color)
            let eye = V(0.218, 0.063, sign * 0.114)
            form(body, sphere, eye, V(repeating: 0.1), 0xfff9e7)
            form(body, sphere, eye + [0.016, 0.009, sign * 0.022], V(repeating: 0.074), 0x142338)
            form(body, sphere, eye + [0.023, 0.03, sign * 0.05], V(repeating: 0.022), 0xffffff, glow: true)
        }
        for n in 0..<3 {
            let x = Float(n) * 0.102 - 0.175
            form(body, sphere, [x, 0.127, 0], [0.046, 0.145, 0.207], fish.species.rarity == .legendary ? 0xffe07c : 0xfff6dc)
        }
        return (body, tail)
    }
}
