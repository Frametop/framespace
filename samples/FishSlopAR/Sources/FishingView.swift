import SwiftUI
import RealityKit

struct FishingView: View {
    @Environment(Game.self) private var game
    @State private var session = SpatialTrackingSession()
    @State private var rig = Rig()

    var body: some View {
        RealityView { content in
            rig.prepare(game)
            content.add(rig.root)
            _ = content.subscribe(to: SceneEvents.Update.self) { event in
                rig.step(Float(event.deltaTime), game)
            }
        }
        .gesture(DragGesture(minimumDistance: 0).handActivationBehavior(.pinch)
            .targetedToAnyEntity()
            .onChanged { value in
                let pose = value.inputDevicePose3D
                rig.drag(value.entity, delta: value.convert(value.translation3D, from: .local, to: rig.root),
                         point: value.convert(value.location3D, from: .local, to: rig.root),
                         device: pose.map { value.convert($0.position, from: .local, to: rig.root) },
                         rotation: pose.map { value.convert(rotation: $0.rotation, from: .local, to: rig.root) })
            }
            .onEnded { value in
                rig.end(value.entity, game)
            })
        .task {
            _ = await session.run(SpatialTrackingSession.Configuration(tracking: [.hand]))
        }
        .onDisappear { rig.stop(); game.audio.packUp(); game.catchInfo = nil; game.active = false }
    }
}
