import SwiftUI
import RealityKit

/// A sun with planets going round it. A panel above adds planets; a tap on one shows its name over it.
struct OrbitsVolume: View {
    static let most = 6
    @State private var count = 3
    @State private var picked: String?

    var body: some View {
        RealityView { content, attachments in
            let sun = ModelEntity(mesh: .generateSphere(radius: 0.06), materials: [UnlitMaterial(color: .systemYellow)])
            sun.name = "Sun"
            content.add(sun)
            if let panel = attachments.entity(for: "panel") {
                panel.position = [0, 0.17, 0]   // its top inside the volume's, which clips what goes past it
                content.add(panel)
            }
        } update: { content, attachments in
            guard let sun = content.entities.first(where: { $0.name == "Sun" }) else { return }
            while sun.children.count < count {
                sun.addChild(Self.planet(sun.children.count))
            }
            if let label = attachments.entity(for: "label"), let picked, let planet = sun.findEntity(named: picked) {
                planet.addChild(label)
                label.position = [0, 0.06, 0]
            }
        } attachments: {
            Attachment(id: "panel") {
                VStack(spacing: 10) {
                    Text("\(count) planets")
                        .font(.title)
                    Button("Add a Planet") {
                        count += 1
                    }
                    .disabled(count >= Self.most)
                }
                .padding(24)
                .glassBackgroundEffect()
            }
            if let picked {
                Attachment(id: "label") {
                    Text(picked)
                        .font(.headline)
                        .padding(12)
                        .glassBackgroundEffect()
                }
            }
        }
        .gesture(SpatialTapGesture().targetedToAnyEntity().onEnded { value in
            guard value.entity.components.has(OrbitComponent.self) else { return }
            picked = value.entity.name
        })
    }

    static func planet(_ i: Int) -> ModelEntity {
        let colours: [UIColor] = [.systemBlue, .systemRed, .systemGreen, .systemPurple, .systemOrange, .systemTeal]
        let names = ["Aster", "Brim", "Cobalt", "Dune", "Ember", "Frost"]
        let planet = ModelEntity(mesh: .generateSphere(radius: 0.018 + 0.006 * Float(i % 3)),
                                 materials: [SimpleMaterial(color: colours[i % colours.count], isMetallic: false)])
        planet.name = names[i % names.count]
        planet.components.set(OrbitComponent(radius: 0.12 + 0.04 * Float(i), speed: 1.4 / (1 + 0.6 * Float(i)), angle: Float(i) * 2.1))
        planet.generateCollisionShapes(recursive: false)
        planet.components.set(InputTargetComponent())
        planet.components.set(HoverEffectComponent())
        return planet
    }
}
