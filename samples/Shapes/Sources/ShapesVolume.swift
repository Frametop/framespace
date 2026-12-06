import SwiftUI
import RealityKit

/// Three shapes on a shelf. A tap changes a shape's colour; a drag moves it.
struct ShapesVolume: View {
    private static let palette: [UIColor] = [.systemRed, .systemOrange, .systemYellow, .systemGreen, .systemBlue, .systemPurple]
    @State private var taps = 0

    var body: some View {
        RealityView { content in
            let shelf = ModelEntity(mesh: .generateBox(width: 0.5, height: 0.02, depth: 0.3, cornerRadius: 0.005),
                                    materials: [SimpleMaterial(color: .gray, roughness: 0.6, isMetallic: false)])
            shelf.name = "shelf"
            shelf.position = [0, -0.2, 0]
            content.add(shelf)

            let shapes: [(String, MeshResource, UIColor, Float)] = [
                ("box", .generateBox(size: 0.1, cornerRadius: 0.01), .systemRed, -0.15),
                ("ball", .generateSphere(radius: 0.06), .systemBlue, 0),
                ("cone", .generateCone(height: 0.12, radius: 0.06), .systemGreen, 0.15),
            ]
            for (name, mesh, colour, x) in shapes {
                let e = ModelEntity(mesh: mesh, materials: [SimpleMaterial(color: colour, isMetallic: false)])
                e.name = name
                e.position = [x, -0.12, 0]
                e.generateCollisionShapes(recursive: false)
                e.components.set(InputTargetComponent())
                e.components.set(HoverEffectComponent())
                content.add(e)
            }
        }
        .gesture(SpatialTapGesture().targetedToAnyEntity().onEnded { value in
            guard let model = value.entity as? ModelEntity else { return }
            taps += 1
            let colour = Self.palette[taps % Self.palette.count]
            model.model?.materials = [SimpleMaterial(color: colour, isMetallic: false)]
        })
        .gesture(DragGesture().targetedToAnyEntity().onChanged { value in
            guard let parent = value.entity.parent else { return }
            value.entity.position = value.convert(value.location3D, from: .local, to: parent)
        })
    }
}
