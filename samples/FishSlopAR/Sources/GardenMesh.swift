import RealityKit

/// Static geometry that never moves relative to a parent gets baked into
/// multi-material meshes so each eye, detail crop, and hand-occlusion pass
/// draws and culls it together.
struct GardenMesh {
    private var vertices: [V] = []
    private var normals: [V] = []
    private var faces: [UInt32] = []

    var isEmpty: Bool { faces.isEmpty }

    mutating func oval(_ center: V, _ size: V, _ rotation: simd_quatf = simd_quatf(angle: 0, axis: up),
                       sides: Int = 10) {
        let rings = max(2, sides / 2)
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
                    if row > 0 { faces += [i, i + next, j] }
                    if row < rings - 1 { faces += [j, i + next, j + next] }
                }
            }
        }
    }

    /// A cylinder along local +Y of diameter `(size.x, size.z)` and height `size.y`.
    mutating func cylinder(_ center: V, _ size: V, _ rotation: simd_quatf = simd_quatf(angle: 0, axis: up),
                           sides: Int = 12, capped: Bool = true) {
        let rx = size.x * 0.5, ry = size.y * 0.5, rz = size.z * 0.5
        let base = UInt32(vertices.count)
        for i in 0..<sides {
            let a = Float(i) * 2 * .pi / Float(sides)
            let ca = cos(a), sa = sin(a)
            let n = rotation.act(normalize(V(ca / max(rx, 1e-5), 0, sa / max(rz, 1e-5))))
            let top = center + rotation.act(V(ca * rx, ry, sa * rz))
            let bot = center + rotation.act(V(ca * rx, -ry, sa * rz))
            vertices += [top, bot]
            normals += [n, n]
            let j = UInt32((i + 1) % sides)
            let t0 = base + UInt32(i) * 2, b0 = t0 + 1
            let t1 = base + j * 2, b1 = t1 + 1
            // Outward counter-clockwise winding when viewed from outside (+X/+Z).
            faces += [t0, t1, b0, b0, t1, b1]
        }
        guard capped else { return }
        for sign: Float in [1, -1] {
            let capNormal = rotation.act(V(0, sign, 0))
            let cIdx = UInt32(vertices.count)
            vertices.append(center + rotation.act(V(0, sign * ry, 0)))
            normals.append(capNormal)
            for i in 0..<sides {
                let a = Float(i) * 2 * .pi / Float(sides)
                vertices.append(center + rotation.act(V(cos(a) * rx, sign * ry, sin(a) * rz)))
                normals.append(capNormal)
            }
            for i in 0..<sides {
                let a = cIdx + 1 + UInt32(i)
                let b = cIdx + 1 + UInt32((i + 1) % sides)
                if sign > 0 { faces += [cIdx, b, a] } else { faces += [cIdx, a, b] }
            }
        }
    }

    /// A box of extents `size`, rotated by `rotation` around `center`.
    mutating func box(_ center: V, _ size: V, _ rotation: simd_quatf = simd_quatf(angle: 0, axis: up)) {
        let h = size * 0.5
        let quads: [(V, V, V, V, V)] = [
            ([0, 0, 1], [-h.x, -h.y, h.z], [h.x, -h.y, h.z], [h.x, h.y, h.z], [-h.x, h.y, h.z]),
            ([0, 0, -1], [h.x, -h.y, -h.z], [-h.x, -h.y, -h.z], [-h.x, h.y, -h.z], [h.x, h.y, -h.z]),
            ([1, 0, 0], [h.x, -h.y, h.z], [h.x, -h.y, -h.z], [h.x, h.y, -h.z], [h.x, h.y, h.z]),
            ([-1, 0, 0], [-h.x, -h.y, -h.z], [-h.x, -h.y, h.z], [-h.x, h.y, h.z], [-h.x, h.y, -h.z]),
            ([0, 1, 0], [-h.x, h.y, h.z], [h.x, h.y, h.z], [h.x, h.y, -h.z], [-h.x, h.y, -h.z]),
            ([0, -1, 0], [-h.x, -h.y, -h.z], [h.x, -h.y, -h.z], [h.x, -h.y, h.z], [-h.x, -h.y, h.z]),
        ]
        for (n, p0, p1, p2, p3) in quads {
            let base = UInt32(vertices.count)
            let wn = rotation.act(n)
            vertices += [center + rotation.act(p0), center + rotation.act(p1),
                         center + rotation.act(p2), center + rotation.act(p3)]
            normals += [wn, wn, wn, wn]
            faces += [base, base + 1, base + 2, base, base + 2, base + 3]
        }
    }

    /// A flat annulus or notched disc in local XZ facing +Y.
    mutating func arc(_ center: V = .zero, inner: Float, sweep: Float, _ size: V = .one,
                      _ rotation: simd_quatf = simd_quatf(angle: 0, axis: up), segments: Int = 24) {
        let wn = rotation.act(up)
        if inner <= 1e-5 {
            let cIdx = UInt32(vertices.count)
            vertices.append(center)
            normals.append(wn)
            for i in 0...segments {
                let a = sweep * Float(i) / Float(segments)
                let p = V(cos(a) * size.x, 0, sin(a) * size.z)
                vertices.append(center + rotation.act(p))
                normals.append(wn)
                if i > 0 {
                    let prev = cIdx + UInt32(i), cur = prev + 1
                    faces += [prev, cIdx, cur]
                }
            }
            return
        }
        let base = UInt32(vertices.count)
        for i in 0...segments {
            let a = sweep * Float(i) / Float(segments)
            let p = V(cos(a) * size.x, 0, sin(a) * size.z)
            vertices += [center + rotation.act(p), center + rotation.act(p * inner)]
            normals += [wn, wn]
            if i > 0 {
                let j = base + UInt32(i * 2)
                faces += [j - 2, j - 1, j, j, j - 1, j + 1]
            }
        }
    }

    /// A cylinder spanning from `a` to `b` with diameter `diameter`.
    mutating func span(_ a: V, _ b: V, diameter: Float, sides: Int = 6, capped: Bool = false) {
        let axis = b - a
        let len = length(axis)
        guard len > 0.0001 else { return }
        let rot = simd_quatf(from: up, to: axis / len)
        cylinder((a + b) * 0.5, [diameter, len, diameter], rot, sides: sides, capped: capped)
    }

    func descriptor(materialIndex: UInt32 = 0) -> MeshDescriptor {
        var mesh = MeshDescriptor()
        mesh.positions = MeshBuffers.Positions(vertices)
        mesh.normals = MeshBuffers.Normals(normals)
        mesh.primitives = .triangles(faces)
        mesh.materials = .allFaces(materialIndex)
        return mesh
    }

    func mesh() -> MeshResource {
        try! MeshResource.generate(from: [descriptor()])
    }

    static func combine(_ parts: [GardenMesh]) -> MeshResource {
        let descriptors = parts.enumerated().map { $0.element.descriptor(materialIndex: UInt32($0.offset)) }
        return try! MeshResource.generate(from: descriptors)
    }
}
