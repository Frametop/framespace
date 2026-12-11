import RealityKit
import SwiftUI

/// The table, the blocks and the hands that play with them.
struct TableView: View {
    @Environment(Score.self) private var score
    @State private var root = Entity()
    @State private var fingers = Fingers()
    @State private var session = SpatialTrackingSession()

    var body: some View {
        RealityView { content in
            Table.furnish(root)
            fingers.add(to: root)
            content.add(root)
            _ = content.subscribe(to: CollisionEvents.Began.self) { met($0) }
            _ = content.subscribe(to: SceneEvents.Update.self) { _ in fingers.update() }
        }
        .gesture(pickUp)
        .onChange(of: score.stacking) { Table.stack(root) }
        .task {
            let refused = await session.run(SpatialTrackingSession.Configuration(tracking: [.hand]))
            score.handsAllowed = refused == nil
        }
    }

    /// A pinch (or a laser's pull) carries a block; a fingertip only pushes it, as the physics has it.
    private var pickUp: some Gesture {
        DragGesture()
            .handActivationBehavior(.pinch)
            .targetedToEntity(where: .has(BlockComponent.self))
            .onChanged { value in
                let block = value.entity
                let hand = value.convert(value.location3D, from: .local, to: root)
                guard var state = block.components[BlockComponent.self] else { return }
                if state.held == nil {
                    state.held = block.position(relativeTo: root) - hand
                    block.components.set(state)
                    block.components[PhysicsBodyComponent.self]?.mode = .kinematic
                    print("picked up a block")
                }
                if let held = state.held { block.setPosition(hand + held, relativeTo: root) }
            }
            .onEnded { value in
                // it goes on as fast as the hand was going
                value.entity.components[BlockComponent.self]?.held = nil
                value.entity.components[PhysicsBodyComponent.self]?.mode = .dynamic
                score.thrown += 1
                print("let go of a block")
            }
    }

    private func met(_ event: CollisionEvents.Began) {
        let finger = event.entityA.name == "finger" || event.entityB.name == "finger"
        let blocks = event.entityA.name == "block" && event.entityB.name == "block"
        if finger {
            score.pushed += 1
            print("pushed a block")
        } else if blocks, event.impulse > 0.01 {
            score.bumps += 1
        }
    }
}
