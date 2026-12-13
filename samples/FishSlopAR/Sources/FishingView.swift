import SwiftUI
import RealityKit

struct FishingView: View {
    @Environment(Game.self) private var game
    @State private var rig = Rig()

    var body: some View {
        RealityView { content, attachments in
            rig.prepare(game)
            content.add(rig.root)
            if let prompt = attachments.entity(for: "cue") {
                rig.sign.addChild(prompt)
            }
            _ = content.subscribe(to: SceneEvents.Update.self) { event in
                rig.step(Float(event.deltaTime), game)
            }
        } update: { _, _ in
        } attachments: {
            Attachment(id: "cue") {
                VStack(spacing: 6) {
                    Text(game.cue).font(.title).foregroundStyle(.mint)
                    Text(game.detail).font(.headline)
                }
                .padding(14).glassBackgroundEffect()
            }
        }
        .gesture(DragGesture(minimumDistance: 0).handActivationBehavior(.pinch)
            .targetedToAnyEntity()
            .onChanged { value in
                rig.drag(value.entity, delta: value.convert(value.translation3D, from: .local, to: rig.root),
                         point: value.convert(value.location3D, from: .local, to: rig.root))
            }
            .onEnded { value in
                rig.end(value.entity, game)
            })
        .onDisappear { game.active = false }
    }
}
