import RealityKit

/// Stones and petals never move relative to one another. Bake their shape
/// into one mesh per color so each eye and detail crop draws them together.
struct GardenMesh {
    private var vertices: [V] = []
    private var normals: [V] = []
    private var faces: [UInt32] = []

    mutating func oval(_ center: V, _ size: V, _ rotation: simd_quatf = simd_quatf(angle: 0, axis: up),
                       sides: Int = 10) {
        let rings = sides / 2
        let base = vertices.count
        for row in 0...rings {
            let tilt = Float(row) * .pi / Float(rings)
            for col in 0..<sides {
                let a = Float(col) * 2 * .pi / Float(sides)
                let n = V(sin(tilt) * sin(a), cos(tilt), sin(tilt) * cos(a))
                vertices.append(center + rotation.act(n * size * 0.5))
                normals.append(rotation.act(normalize(n / size)))
                if row < rings {
                    let i = UInt32(base + row * sides + col)
                    let j = UInt32(base + row * sides + (col + 1) % sides)
                    let next = UInt32(sides)
                    if row > 0 { faces += [i, i+next, j] }
                    if row < rings - 1 { faces += [j, i+next, j+next] }
                }
            }
        }
    }

    func mesh() -> MeshResource {
        var mesh = MeshDescriptor()
        mesh.positions = MeshBuffers.Positions(vertices)
        mesh.normals = MeshBuffers.Normals(normals)
        mesh.primitives = .triangles(faces)
        return try! MeshResource.generate(from: [mesh])
    }
}
