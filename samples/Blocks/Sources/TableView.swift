import FrameSpaceHands
import RealityKit
import SwiftUI

/// The table, the blocks and the hands that play with them (the kit's: FrameSpaceHands).
struct TableView: View {
    @Environment(Score.self) private var score
    @State private var root = Entity()
    @State private var hands = PlayHands(group: .fingers, meets: .blocks)
    @State private var session = SpatialTrackingSession()

    var body: some View {
        RealityView { content in
            Table.furnish(root)
            hands.add(to: root)
            hands.picked = { _ in print("picked up a block") }
            hands.dropped = { _ in
                score.thrown += 1
                print("let go of a block")
            }
            content.add(root)
            _ = content.subscribe(to: CollisionEvents.Began.self) { met($0) }
            _ = content.subscribe(to: SceneEvents.Update.self) { hands.update($0.deltaTime) }
        }
        .gesture(pickUp)
        .onChange(of: score.stacking) {
            hands.empty()
            Table.stack(root)
        }
        .task {
            let refused = await session.run(SpatialTrackingSession.Configuration(tracking: [.hand]))
            score.handsAllowed = refused == nil
        }
    }

    /// A pinch, or a laser's pull, carries a block; fingers that only touch it push it, as the
    /// physics has it, or close on it (the kit's PlayHands).
    private var pickUp: some Gesture {
        DragGesture()
            .handActivationBehavior(.pinch)
            .targetedToEntity(where: .has(BlockComponent.self))
            .onChanged { value in
                let block = value.entity
                guard var state = block.components[BlockComponent.self] else { return }
                let point = value.convert(value.location3D, from: .local, to: root)
                switch state.drag {
                case .none:
                    if hands.holds(block) {
                        state.drag = .refused   // a hand has it already
                    } else if hands.pinch(block, at: point) {
                        state.drag = .byHand
                    } else {
                        state.drag = .byLaser(block.position(relativeTo: root) - point)
                        block.components[PhysicsBodyComponent.self]?.mode = .kinematic
                    }
                    block.components.set(state)
                case .byLaser(let held):
                    block.setPosition(point + held, relativeTo: root)
                case .byHand, .refused:
                    break
                }
            }
            .onEnded { value in
                let block = value.entity
                let drag = block.components[BlockComponent.self]?.drag
                block.components[BlockComponent.self]?.drag = .none
                switch drag {
                case .byHand:
                    hands.letGo(block)
                case .byLaser:   // it goes on as fast as it was pulled
                    block.components[PhysicsBodyComponent.self]?.mode = .dynamic
                    score.thrown += 1
                default:
                    break
                }
            }
    }

    private func met(_ event: CollisionEvents.Began) {
        let finger = event.entityA.components.has(HandPartComponent.self) || event.entityB.components.has(HandPartComponent.self)
        let blocks = event.entityA.name == "block" && event.entityB.name == "block"
        if finger {
            score.pushed += 1
            print("pushed a block")
        } else if blocks, event.impulse > 0.01 {
            score.bumps += 1
        }
    }
}
