// Taps and drags on a window's 2D layers: a drag whose layer went (made again at a new size)
// goes on by how far it moved, to its end, without reading the freed layer; one on an attachment
// turned and scaled moves as far along the view as the hand does; a gesture only for entities
// leaves the view it's on untappable; and an attachment that draws the same still runs this
// build's handlers.
import CFTSpace
import XCTest
import simd
@testable import FTSpaceRuntime
@testable import RealityKit
@testable import SwiftUI

@MainActor private final class Seen {
    static var values: [Int] = []
    static var locations: [CGPoint] = []
    static var ended = false
}

/// A pad in an attachment, turned side on and drawn twice the size.
private struct Pad: View {
    static let turn = simd_quatf(angle: .pi / 2, axis: SIMD3<Float>(0, 1, 0))
    var body: some View {
        RealityView { content, attachments in
            if let pad = attachments.entity(for: "pad") {
                pad.scale = SIMD3<Float>(repeating: 2)
                pad.orientation = Pad.turn
                content.add(pad)
            }
        } attachments: {
            Attachment(id: "pad") {
                Color.red.frame(width: 200, height: 100)
                    .gesture(DragGesture(minimumDistance: 0).onChanged { Seen.locations.append($0.location) }
                        .onEnded { Seen.locations.append($0.location); Seen.ended = true })
            }
        }
    }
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

/// A button, 200 x 100 points, out in front so it's a layer of its own.
private struct Press: View {
    var body: some View {
        Color.red.frame(width: 200, height: 100).onTapGesture { Seen.values.append(1) }.offset(z: 10)
    }
}

/// A button of the app's own style, which says whether it's drawn pressed, and is wider then.
private struct Squash: ButtonStyle {
    func makeBody(configuration: Configuration) -> some View {
        Seen.values.append(configuration.isPressed ? 1 : 0)
        return configuration.label.frame(width: configuration.isPressed ? 220 : 200, height: 60)
    }
}
/// Two of them, side by side, each saying its own number when tapped.
private struct Keys: View {
    var body: some View {
        HStack(spacing: 20) {
            Button("One") { Seen.values.append(11) }.buttonStyle(Squash())
            Button("Two") { Seen.values.append(12) }.buttonStyle(Squash())
        }
    }
}
private struct Styled: View {
    var body: some View { Button("Go") { Seen.values.append(7) }.buttonStyle(Squash()) }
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
            Seen.ended = false
        }
    }

    /// Opens `group` on a new fake and returns it once `ready` holds for what was sent.
    @MainActor private func open<S: SwiftUI.Scene>(_ group: S, capabilities: UInt16 = 0, until ready: ([Message]) -> Bool) -> (FakeSpace, [Message]) {
        let fake = FakeSpace(capabilities: capabilities)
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

    /// The ids sent FT_INPUT with FT_IN_TARGET: what framespace will let be hit.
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

    private func checkLabel(capabilities: UInt16, expected: Bool) {
        MainActor.assumeIsolated {
            let (_, sent) = open(WindowGroup(id: "w") { Text("Read me") }, capabilities: capabilities) {
                $0.contains { $0.is(FT_MATERIAL) }
            }
            let flags = sent.filter { $0.is(FT_MATERIAL) }.map { $0.read(ft_material.self).flags }
            XCTAssertFalse(flags.isEmpty)
            XCTAssertEqual(flags.contains { $0 & FT_MAT_TEXT.rawValue != 0 }, expected)
        }
    }

    func testLabelHint() { checkLabel(capabilities: UInt16(FT_CAP_TEXT), expected: true) }
    func testLabelOnOldServer() { checkLabel(capabilities: 0, expected: false) }

    func testPressStartsZeroDistanceDragOnce() {
        MainActor.assumeIsolated {
            let (fake, sent) = open(WindowGroup(id: "w") { Grows() }) { !targets($0).isEmpty }
            let scene = sent.first { $0.is(FT_SCENE) }!.read(ft_scene.self).id
            guard let layer = targets(sent).first else { return XCTFail("no layer") }
            fake.send(FT_EV_EVENT, event(FT_PRESS, scene: scene, entity: layer, gesture: 1))
            spin { !Seen.values.isEmpty }
            XCTAssertEqual(Seen.values, [1])
            for kind in [FT_RELEASE, FT_TAP] {
                fake.send(FT_EV_EVENT, event(kind, scene: scene, entity: layer, gesture: 1))
            }
            spin { Seen.values.last == -1 }
            XCTAssertEqual(Seen.values, [1, -1])
        }
    }

    func testSpringRetargetsFromCurrentPoseAndStops() {
        let track = SpatialTrack(0)
        track.set(720, animation: .bouncy(duration: 2), now: 1)
        XCTAssertEqual(track.sample(1), 0)
        XCTAssertGreaterThan(track.sample(1.9), 720)
        XCTAssertLessThan(track.sample(1.9), 760)
        let middle = track.sample(1.95)
        track.set(0, animation: .bouncy(duration: 1), now: 1.95)
        XCTAssertEqual(track.sample(1.95), middle)
        XCTAssertFalse(track.moving(3))
        XCTAssertEqual(track.sample(3), 0)
        track.set(720, animation: .bouncy(duration: 1, extraBounce: -0.3), now: 4)
        XCTAssertEqual(track.sample(4.9999), 720, accuracy: 0.001)
    }

    func testADragWhoseLayerWentGoesOn() {
        MainActor.assumeIsolated {
            var (fake, sent) = open(WindowGroup(id: "w") { Grows() }) { !targets($0).isEmpty }
            let scene = sent.first { $0.is(FT_SCENE) }!.read(ft_scene.self).id
            guard let layer = targets(sent).first else { return XCTFail("no layer takes the drag") }
            // as framespace begins one: once it's gone 1 cm, there, with its translation from the press
            var begin = event(FT_DRAG_BEGIN, scene: scene, entity: layer, gesture: 7)
            begin.local = (0.01, 0, 0)
            begin.translation = (0.01, 0, 0)
            fake.send(FT_EV_EVENT, begin)
            spin { !Seen.values.isEmpty }
            XCTAssertEqual(Seen.values.count, 1)
            // wider now: the layer is made again, and the one the drag was on freed
            spin {
                sent = fake.take()
                return sent.contains { $0.is(FT_ENTITY_GONE) && $0.read(ft_id.self).id == layer }
            }
            XCTAssertTrue(sent.contains { $0.is(FT_ENTITY_GONE) && $0.read(ft_id.self).id == layer }, "the old layer went")
            // 1 cm right and 5 mm down along the layer a step: 10 points right, 5 down
            for k in 1...5 {
                var change = event(FT_DRAG_CHANGE, scene: scene, entity: layer, gesture: 7)
                change.local = (0.01 + 0.01 * Float(k), -0.005 * Float(k), 0)
                change.translation = change.local
                fake.send(FT_EV_EVENT, change)
            }
            var end = event(FT_DRAG_END, scene: scene, entity: layer, gesture: 7)
            end.local = (0.06, -0.025, 0)
            end.translation = end.local
            fake.send(FT_EV_EVENT, end)
            spin { Seen.values.last == -1 }
            XCTAssertEqual(Seen.values, [1, 1, 1, 1, 1, 1, -1], "every change told, then the end")
            guard let start = Seen.locations.first, let last = Seen.locations.last else { return }
            XCTAssertEqual(last.x - start.x, 50, accuracy: 0.01)
            XCTAssertEqual(last.y - start.y, 25, accuracy: 0.01)
        }
    }

    func testControllerPoseInAnImmersiveDrag() {
        MainActor.assumeIsolated {
            let target = Entity()
            target.components.set(InputTargetComponent())
            var start: SIMD3<Float>?, latest: SIMD3<Float>?, up: SIMD3<Float>?
            let space = ImmersiveSpace(id: "room") {
                RealityView { content in content.add(target) }
                    .gesture(DragGesture(minimumDistance: 0).targetedToAnyEntity().onChanged { value in
                        guard let first = value.startInputDevicePose3D, let pose = value.inputDevicePose3D else { return }
                        start = value.convert(first.position, from: .local, to: target)
                        latest = value.convert(pose.position, from: .local, to: target)
                        let turn = value.convert(rotation: pose.rotation, from: .local, to: target)
                        up = turn.act([0, 1, 0])
                    })
            }
            let (fake, sent) = open(space, capabilities: UInt16(FT_CAP_DRAG_POSES)) { !targets($0).isEmpty }
            guard let id = targets(sent).first else { return XCTFail("missing controller target") }
            let scene = sent.first { $0.is(FT_SCENE) }!.read(ft_scene.self).id
            var press = event(FT_PRESS, scene: scene, entity: id, gesture: 1)
            press.device = (1, 0, 0, 0.1, 0, 1, 0, 1.2, 0, 0, 1, -0.5)
            fake.send(FT_EV_EVENT, press)
            var change = event(FT_DRAG_CHANGE, scene: scene, entity: id, gesture: 1)
            change.device = (0, -1, 0, 0.3, 1, 0, 0, 1.3, 0, 0, 1, -0.6)
            fake.send(FT_EV_EVENT, change)
            spin { (latest?.x ?? 0) > 0.2 }
            guard let start, let latest, let up else { return XCTFail("missing drag poses") }
            XCTAssertLessThan(length(start - [0.1, 1.2, -0.5]), 0.001)
            XCTAssertLessThan(length(latest - [0.3, 1.3, -0.6]), 0.001)
            XCTAssertLessThan(length(up - [-1, 0, 0]), 0.001)
        }
    }

    func testADragOnATurnedScaledAttachmentFollowsTheView() {
        MainActor.assumeIsolated {
            let (fake, sent) = open(WindowGroup(id: "v") { Pad() }.windowStyle(.volumetric)) { !targets($0).isEmpty }
            let scene = sent.first { $0.is(FT_SCENE) }!.read(ft_scene.self).id
            guard let pad = targets(sent).first else { return XCTFail("the attachment takes no drag") }
            // as framespace tells it (input.cpp Input::Send): `local` along the pad, the rest in the scene
            func at(_ kind: ft_event_kind, _ x: Float) -> ft_ev_event {
                var e = event(kind, scene: scene, entity: pad, gesture: 9)
                let s = Pad.turn.act(SIMD3(x, 0, 0) * 2)
                e.local = (x, 0, 0)
                e.point = (s.x, s.y, s.z)
                e.translation = (s.x, s.y, s.z)
                return e
            }
            fake.send(FT_EV_EVENT, at(FT_DRAG_BEGIN, 0))
            for k in 1...5 { fake.send(FT_EV_EVENT, at(FT_DRAG_CHANGE, 0.01 * Float(k))) }
            fake.send(FT_EV_EVENT, at(FT_DRAG_END, 0.05))
            spin { Seen.ended }
            guard let start = Seen.locations.first, let last = Seen.locations.last else { return XCTFail("no drag told") }
            XCTAssertEqual(last.x - start.x, 50, accuracy: 0.01, "5 cm along the pad is 50 of its points, turned and scaled")
            XCTAssertEqual(last.y - start.y, 0, accuracy: 0.01)
        }
    }

    func testAPressThatMovedStillPressesAButton() {
        MainActor.assumeIsolated {
            let (fake, sent) = open(WindowGroup(id: "w") { Press() }) { !targets($0).isEmpty }
            let scene = sent.first { $0.is(FT_SCENE) }!.read(ft_scene.self).id
            guard let button = targets(sent).first else { return XCTFail("the button takes no taps") }
            @MainActor func drag(to x: Float, gesture: UInt32) {
                fake.send(FT_EV_EVENT, event(FT_DRAG_BEGIN, scene: scene, entity: button, gesture: gesture))
                for (kind, at) in [(FT_DRAG_CHANGE, x / 2), (FT_DRAG_END, x)] {
                    var e = event(kind, scene: scene, entity: button, gesture: gesture)
                    e.local = (at, 0, 0)
                    e.translation = e.local
                    fake.send(FT_EV_EVENT, e)
                }
            }
            drag(to: 0.05, gesture: 3)   // 5 cm along it, half its width to its edge
            spin { !Seen.values.isEmpty }
            XCTAssertEqual(Seen.values, [1], "let go on the button: pressed")
            drag(to: 0.2, gesture: 4)    // 10 cm past its edge
            fake.send(FT_EV_EVENT, event(FT_TAP, scene: scene, entity: button, gesture: 5))
            spin { Seen.values.count == 2 }
            spin { false }
            XCTAssertEqual(Seen.values, [1, 1], "let go off it: only the tap after")
        }
    }

    func testAButtonStyleIsToldItsPressed() {
        MainActor.assumeIsolated {
            let (fake, sent) = open(WindowGroup(id: "w") { Styled() }) { !targets($0).isEmpty }
            let scene = sent.first { $0.is(FT_SCENE) }!.read(ft_scene.self).id
            guard let button = targets(sent).first else { return XCTFail("the button takes no taps") }
            spin { false }
            XCTAssertEqual(Seen.values.last, 0)
            Seen.values = []
            fake.send(FT_EV_EVENT, event(FT_PRESS, scene: scene, entity: button, gesture: 3))
            spin { Seen.values.contains(1) }
            XCTAssertEqual(Seen.values, [1], "drawn pressed")
            spin { false }
            // it's on a new layer now, being bigger: the tap is still its own
            fake.send(FT_EV_EVENT, event(FT_RELEASE, scene: scene, entity: button, gesture: 3))
            fake.send(FT_EV_EVENT, event(FT_TAP, scene: scene, entity: button, gesture: 3))
            spin { Seen.values.contains(7) && Seen.values.last == 0 }
            XCTAssertEqual(Seen.values.filter { $0 == 7 }, [7], "tapped")
            XCTAssertEqual(Seen.values.last, 0, "and drawn let go")
        }
    }

    func testTwoButtonsAreHeldDownAtOnce() {
        MainActor.assumeIsolated {
            let (fake, sent) = open(WindowGroup(id: "w") { Keys() }) { targets($0).count == 2 }
            let scene = sent.first { $0.is(FT_SCENE) }!.read(ft_scene.self).id
            let keys = targets(sent)
            guard keys.count == 2 else { return XCTFail("two buttons take taps, not \(keys.count)") }
            spin { false }
            Seen.values = []
            fake.send(FT_EV_EVENT, event(FT_PRESS, scene: scene, entity: keys[0], gesture: 3))
            fake.send(FT_EV_EVENT, event(FT_PRESS, scene: scene, entity: keys[1], gesture: 4))
            spin { Seen.values.suffix(2) == [1, 1] }
            XCTAssertEqual(Seen.values.suffix(2), [1, 1], "both drawn pressed")
            Seen.values = []
            for g: UInt32 in [3, 4] {
                fake.send(FT_EV_EVENT, event(FT_RELEASE, scene: scene, entity: keys[Int(g) - 3], gesture: g))
                fake.send(FT_EV_EVENT, event(FT_TAP, scene: scene, entity: keys[Int(g) - 3], gesture: g))
            }
            spin { Seen.values.filter { $0 > 10 }.count == 2 && Seen.values.suffix(2) == [0, 0] }
            XCTAssertEqual(Seen.values.filter { $0 > 10 }.sorted(), [11, 12], "each tapped")
            XCTAssertEqual(Seen.values.suffix(2), [0, 0], "and both let go")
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
