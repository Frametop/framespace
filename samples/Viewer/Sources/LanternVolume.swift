import SwiftUI
import RealityKit

/// The lantern, turning slowly. A tap on it puts its light out, or lights it again.
struct LanternVolume: View {
    @State private var lit = true

    var body: some View {
        RealityView { content in
            guard let lantern = try? await Entity(named: "Lantern") else { return }
            lantern.name = "lantern"
            lantern.position = [0, -0.1, 0]
            lantern.generateCollisionShapes(recursive: true)
            lantern.components.set(InputTargetComponent())
            content.add(lantern)

            let spin = OrbitAnimation(duration: 12, axis: [0, 1, 0], startTransform: lantern.transform,
                                      orientToPath: true, bindTarget: .transform, repeatMode: .repeat)
            if let animation = try? AnimationResource.generate(with: spin) {
                lantern.playAnimation(animation)
            }
        } update: { content in
            guard let light = content.entities.first?.findEntity(named: "Light") as? ModelEntity else { return }
            light.model?.materials = lit
                ? [UnlitMaterial(color: UIColor(red: 1, green: 0.75, blue: 0.35, alpha: 1))]
                : [SimpleMaterial(color: .darkGray, roughness: 0.3, isMetallic: false)]
        }
        .gesture(TapGesture().targetedToAnyEntity().onEnded { _ in
            lit.toggle()
        })
    }
}
