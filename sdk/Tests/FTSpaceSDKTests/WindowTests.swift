// Taps and drags on a window's 2D layers: a drag whose layer went (made again at a new size)
// goes on by how far it moved, to its end, without reading the freed layer; a gesture only for entities leaves the view it's
// on untappable; and an attachment that draws the same still runs this build's handlers.
import CFTSpace
import XCTest
@testable import FTSpaceRuntime
@testable import RealityKit
@testable import SwiftUI

@MainActor private final class Seen {
    static var values: [Int] = []
    static var locations: [CGPoint] = []
}

/// Wider once dragged: its layer (out in front, so a layer of its own) is made again.
private struct Grows: View {
    @State private var wide = false
    var body: some View {
        Color.red.frame(width: wide ? 300 : 200, height: 100)
            .gesture(DragGesture(minimumDistance: 0).onChanged {
                Seen.values.append(1)
                Seen.locations.append($0.location)
                wide = true
            }.onEnded {
                Seen.values.append(-1)
                Seen.locations.append($0.location)
            })
            .offset(z: 10)
    }
}

/// A ball taking taps only as an entity.
private struct Ball: View {
    var body: some View {
        RealityView { content in
            let ball = ModelEntity(mesh: .generateSphere(radius: 0.05), materials: [SimpleMaterial(color: .blue, isMetallic: false)])
            ball.name = "Ball"
            ball.generateCollisionShapes(recursive: false)
            ball.components.set(InputTargetComponent())
            content.add(ball)
        }
        .gesture(SpatialTapGesture().targetedToAnyEntity().onEnded { _ in Seen.values.append(1) })
    }
}

/// An attachment whose tap handler holds the count it was built with; its picture never changes.
private struct Tally: View {
    @State private var count = 0
    var body: some View {
        let built = count
        RealityView { content, attachments in
            if let label = attachments.entity(for: "label") { content.add(label) }
        } attachments: {
            Attachment(id: "label") {
                Text("Tap me").onTapGesture {
                    Seen.values.append(built)
                    count += 1
                }
            }
        }
    }
}

final class WindowTests: XCTestCase {
    override func tearDown() {
        MainActor.assumeIsolated {
            AppRuntime.shared = nil
            RealitySync.shared.reset()
            Space.shared.reset()
            Seen.values = []
            Seen.locations = []
        }
    }

    /// Opens `group` on a new fake and returns it once `ready` holds for what was sent.
    @MainActor private func open<S: SwiftUI.Scene>(_ group: S, until ready: ([Message]) -> Bool) -> (FakeSpace, [Message]) {
        let fake = FakeSpace()
        _ = fake.take()
        let rt = AppRuntime(app: (), specs: sceneSpecs(group))
        AppRuntime.shared = rt
        Space.shared.addFlusher(order: 0) { AppRuntime.shared?.flush() }
        rt.open(rt.specs[0])
        var sent: [Message] = []
        spin {
            sent += fake.take()
            return ready(sent)
        }
        return (fake, sent)
    }

    /// The ids sent FT_INPUT with FT_IN_TARGET: what ft-space will let be hit.
    private func targets(_ sent: [Message]) -> [UInt32] {
        var flags: [UInt32: UInt32] = [:]
        for m in sent where m.is(FT_INPUT) {
            let i = m.read(ft_input.self)
            flags[i.id] = i.flags
        }
        return flags.filter { $0.value & FT_IN_TARGET.rawValue != 0 }.map(\.key).sorted()
    }

    private func event(_ kind: ft_event_kind, scene: UInt32, entity: UInt32, gesture: UInt32) -> ft_ev_event {
        var e = ft_ev_event()
        e.scene = scene
        e.entity = entity
        e.kind = kind.rawValue
        e.source = FT_SRC_CONTROLLER.rawValue
        e.gesture = gesture
        return e
    }

    func testADragWhoseLayerWentGoesOn() {
        MainActor.assumeIsolated {
            var (fake, sent) = open(WindowGroup(id: "w") { Grows() }) { !targets($0).isEmpty }
            let scene = sent.first { $0.is(FT_SCENE) }!.read(ft_scene.self).id
            guard let layer = targets(sent).first else { return XCTFail("no layer takes the drag") }
            fake.send(FT_EV_EVENT, event(FT_DRAG_BEGIN, scene: scene, entity: layer, gesture: 7))
            spin { !Seen.values.isEmpty }
            XCTAssertEqual(Seen.values.count, 1)
            // wider now: the layer is made again, and the one the drag was on freed
            spin {
                sent = fake.take()
                return sent.contains { $0.is(FT_ENTITY_GONE) && $0.read(ft_id.self).id == layer }
            }
            XCTAssertTrue(sent.contains { $0.is(FT_ENTITY_GONE) && $0.read(ft_id.self).id == layer }, "the old layer went")
            // 1 cm right and 5 mm down in the scene a step: 10 points right, 5 down
            for k in 1...5 {
                var change = event(FT_DRAG_CHANGE, scene: scene, entity: layer, gesture: 7)
                change.translation = (0.01 * Float(k), -0.005 * Float(k), 0)
                fake.send(FT_EV_EVENT, change)
            }
            var end = event(FT_DRAG_END, scene: scene, entity: layer, gesture: 7)
            end.translation = (0.05, -0.025, 0)
            fake.send(FT_EV_EVENT, end)
            spin { Seen.values.last == -1 }
            XCTAssertEqual(Seen.values, [1, 1, 1, 1, 1, 1, -1], "every change told, then the end")
            guard let start = Seen.locations.first, let last = Seen.locations.last else { return }
            XCTAssertEqual(last.x - start.x, 50, accuracy: 0.01)
            XCTAssertEqual(last.y - start.y, 25, accuracy: 0.01)
        }
    }

    func testAGestureOnlyForEntitiesLeavesTheViewUntappable() {
        MainActor.assumeIsolated {
            let group = WindowGroup(id: "v") { Ball() }.windowStyle(.volumetric)
            let (_, sent) = open(group) { $0.contains { $0.is(FT_ENTITY) && text($0.read(ft_entity.self).name) == "Ball" } }
            let ball = sent.filter { $0.is(FT_ENTITY) }.map { $0.read(ft_entity.self) }.first { text($0.name) == "Ball" }!
            XCTAssertEqual(targets(sent), [ball.id], "only the ball can be hit: no layer in front of it")
        }
    }

    func testAnAttachmentRunsThisBuildsHandlers() {
        MainActor.assumeIsolated {
            let group = WindowGroup(id: "v") { Tally() }.windowStyle(.volumetric)
            let (fake, sent) = open(group) { !targets($0).isEmpty }
            let scene = sent.first { $0.is(FT_SCENE) }!.read(ft_scene.self).id
            guard let label = targets(sent).first else { return XCTFail("the attachment takes no taps") }
            fake.send(FT_EV_EVENT, event(FT_TAP, scene: scene, entity: label, gesture: 1))
            spin { Seen.values.count == 1 }
            spin { false }   // built again with the new count, drawn the same
            fake.send(FT_EV_EVENT, event(FT_TAP, scene: scene, entity: label, gesture: 2))
            spin { Seen.values.count == 2 }
            XCTAssertEqual(Seen.values, [0, 1])
        }
    }
}
