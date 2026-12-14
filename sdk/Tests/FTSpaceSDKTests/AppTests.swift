// A visionOS-style scene through the whole SDK: a volumetric WindowGroup with a RealityView opens
// as a volume, its entities go out once it's laid out, and a tap framespace sends on an entity
// reaches the view's SpatialTapGesture with that entity.
import CFTSpace
import XCTest
@testable import FTSpaceRuntime
@testable import RealityKit
@testable import SwiftUI

@MainActor private final class Taps {
    static var names: [String] = []
}

private struct BallView: View {
    var body: some View {
        RealityView { content in
            let ball = ModelEntity(mesh: .generateSphere(radius: 0.05), materials: [SimpleMaterial(color: .blue, isMetallic: false)])
            ball.name = "Ball"
            ball.generateCollisionShapes(recursive: false)
            ball.components.set(InputTargetComponent())
            content.add(ball)
        }
        .gesture(SpatialTapGesture().targetedToAnyEntity().onEnded { value in
            Taps.names.append(value.entity.name)
        })
    }
}

final class AppTests: XCTestCase {
    override func tearDown() {
        MainActor.assumeIsolated {
            AppRuntime.shared = nil
            RealitySync.shared.reset()
            Space.shared.reset()
            Taps.names = []
        }
    }

    func testAVolumeOpensAndTakesATap() {
        MainActor.assumeIsolated {
            let fake = FakeSpace()
            _ = fake.take()
            let group = WindowGroup(id: "ball") { BallView() }.windowStyle(.volumetric).defaultSize(width: 0.4, height: 0.3, depth: 0.2, in: .meters)
            let rt = AppRuntime(app: (), specs: sceneSpecs(group))
            AppRuntime.shared = rt
            Space.shared.addFlusher(order: 0) { AppRuntime.shared?.flush() }
            rt.open(id: "ball")

            var sent: [Message] = []
            spin {
                sent += fake.take()
                return sent.contains { $0.is(FT_ENTITY) && text($0.read(ft_entity.self).name) == "Ball" }
            }
            let scene = sent.first { $0.is(FT_SCENE) }!.read(ft_scene.self)
            XCTAssertEqual(scene.kind, FT_VOLUME.rawValue)
            XCTAssertEqual(floats(scene.size), [0.4, 0.3, 0.2])
            let ball = sent.filter { $0.is(FT_ENTITY) }.map { $0.read(ft_entity.self) }.first { text($0.name) == "Ball" }
            XCTAssertNotNil(ball, "the RealityView's ball went out")
            guard let ball else { return }
            XCTAssertEqual(ball.scene, scene.id)

            var tap = ft_ev_event()
            tap.scene = scene.id
            tap.entity = ball.id
            tap.kind = FT_TAP.rawValue
            tap.source = FT_SRC_CONTROLLER.rawValue
            tap.gesture = 1
            fake.send(FT_EV_EVENT, tap)
            spin { !Taps.names.isEmpty }
            XCTAssertEqual(Taps.names, ["Ball"])
        }
    }

    func testATapOffAnyEntityDoesNothing() {
        MainActor.assumeIsolated {
            let fake = FakeSpace()
            let rt = AppRuntime(app: (), specs: sceneSpecs(WindowGroup(id: "ball") { BallView() }.windowStyle(.volumetric)))
            AppRuntime.shared = rt
            Space.shared.addFlusher(order: 0) { AppRuntime.shared?.flush() }
            rt.open(id: "ball")
            var sent: [Message] = []
            spin {
                sent += fake.take()
                return sent.contains { $0.is(FT_ENTITY) && text($0.read(ft_entity.self).name) == "Ball" }
            }
            let scene = sent.first { $0.is(FT_SCENE) }!.read(ft_scene.self)
            var tap = ft_ev_event()
            tap.scene = scene.id
            tap.entity = 9999
            tap.kind = FT_TAP.rawValue
            fake.send(FT_EV_EVENT, tap)
            spin { false }
            XCTAssertEqual(Taps.names, [])
        }
    }

    func testImmersiveRootStateLivesForOnePresentation() {
        struct Room: View {
            @State private var root = Entity()
            let visit: (Entity) -> Void

            var body: some View {
                let _ = visit(root)
                return EmptyView()
            }
        }
        MainActor.assumeIsolated {
            let fake = FakeSpace()
            defer { _ = fake.take() }
            var visits: [Entity] = []
            let rt = AppRuntime(app: (), specs: sceneSpecs(WindowGroup(id: "main") { Text("Shop") })
                + sceneSpecs(ImmersiveSpace(id: "room") { Room { visits.append($0) } }))
            AppRuntime.shared = rt
            rt.open(id: "main")
            XCTAssertEqual(rt.openImmersive(id: "room"), .opened)
            rt.flush()
            rt.windows.last?.invalidate()
            rt.flush()
            rt.dismissImmersive()
            XCTAssertEqual(rt.openImmersive(id: "room"), .opened)
            rt.flush()
            guard visits.count == 3 else { return XCTFail("Expected two draws and a reopen") }
            XCTAssertTrue(visits[0] === visits[1])
            XCTAssertFalse(visits[0] === visits[2])
        }
    }

    func testAnImmersiveSpaceOpensAndCloses() {
        MainActor.assumeIsolated {
            let fake = FakeSpace()
            let rt = AppRuntime(app: (), specs: sceneSpecs(WindowGroup(id: "ball") { BallView() }.windowStyle(.volumetric))
                + sceneSpecs(ImmersiveSpace(id: "space") { BallView() }))
            AppRuntime.shared = rt
            Space.shared.addFlusher(order: 0) { AppRuntime.shared?.flush() }
            rt.open(id: "ball")
            XCTAssertEqual(rt.openImmersive(id: "nowhere"), .error)
            XCTAssertEqual(rt.openImmersive(id: "space"), .opened)
            XCTAssertEqual(rt.openImmersive(id: "space"), .error, "one at a time")
            var sent: [Message] = []
            spin {
                sent += fake.take()
                return sent.filter { $0.is(FT_ENTITY) && text($0.read(ft_entity.self).name) == "Ball" }.count == 2
            }
            let scenes = sent.filter { $0.is(FT_SCENE) }.map { $0.read(ft_scene.self) }
            XCTAssertEqual(scenes.map(\.kind), [FT_VOLUME.rawValue, FT_IMMERSIVE.rawValue])
            rt.dismissImmersive()
            XCTAssertEqual(rt.openImmersive(id: "space"), .opened, "closed, so it opens again")
        }
    }
}
