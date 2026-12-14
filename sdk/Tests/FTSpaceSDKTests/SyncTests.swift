// What the SDK sends framespace, read off the fake's end of the socket: a RealityKit tree becomes
// entities, meshes, materials and models in one commit; then only what changed goes; what's
// taken away goes, with what only it used. And a hang-up reaches the app.
import CFTSpace
import XCTest
@testable import FTSpaceRuntime
@testable import RealityKit

final class SyncTests: XCTestCase {
    override func tearDown() {
        MainActor.assumeIsolated {
            RealitySync.shared.reset()
            Space.shared.reset()
        }
    }

    func testHelloNamesTheApp() {
        MainActor.assumeIsolated {
            let fake = FakeSpace(app: "Shapes")
            let sent = fake.take()
            XCTAssertEqual(sent.count, 1)
            XCTAssertTrue(sent[0].is(FT_HELLO))
            let hello = sent[0].read(ft_hello.self)
            XCTAssertEqual(hello.version, UInt32(FT_PROTO_VERSION))
            XCTAssertEqual(text(hello.app), "Shapes")
        }
    }

    func testExclusiveSceneStopsSimulationAndResetsDeltaTime() {
        MainActor.assumeIsolated {
            let fake = FakeSpace(capabilities: UInt16(FT_CAP_ACTIVITY))
            XCTAssertTrue(fake.take().last?.is(FT_WATCH_ACTIVITY) == true)
            let (root, _) = scene()
            RealitySync.shared.attach(root)
            var steps: [Double] = []
            let watch = Events.shared.subscribe(SceneEvents.Update.self, root: root, source: nil) {
                steps.append($0.deltaTime)
            }
            defer { watch.cancel() }
            Ticker.shared.tick()
            var pose = ft_ev_tracked()
            pose.flags = FT_TRACK_HEAD.rawValue
            fake.send(FT_EV_TRACKED, pose)
            Space.shared.pump()
            XCTAssertNotNil(Tracking.shared.head)
            fake.send(FT_EV_ACTIVITY, ft_ev_activity(active: 0))
            Space.shared.pump()
            Ticker.shared.tick()
            XCTAssertEqual(steps.count, 1)
            XCTAssertNil(Tracking.shared.head)
            fake.send(FT_EV_ACTIVITY, ft_ev_activity(active: 1))
            Space.shared.pump()
            Ticker.shared.tick()
            XCTAssertEqual(steps.count, 2)
            XCTAssertEqual(steps.last, 1.0 / 90)
        }
    }

    func testATreeGoesInOneCommit() {
        MainActor.assumeIsolated {
            let fake = FakeSpace()
            _ = fake.take()
            let (root, box) = scene()
            RealitySync.shared.attach(root)
            Space.shared.flush()
            let sent = fake.take()

            XCTAssertTrue(sent.last?.is(FT_COMMIT) == true, "the commit comes last")
            XCTAssertEqual(sent.filter { $0.is(FT_COMMIT) }.count, 1)
            let entities = sent.filter { $0.is(FT_ENTITY) }.map { $0.read(ft_entity.self) }
            XCTAssertEqual(entities.map { text($0.name) }, ["root", "Box"])
            XCTAssertEqual(entities.map(\.scene), [7, 7])
            XCTAssertEqual(entities[0].parent, 0)
            XCTAssertEqual(entities[1].parent, entities[0].id, "the box is under the root")

            // the mesh and the material go before the model that names them
            let meshAt = sent.firstIndex { $0.is(FT_MESH) }!, materialAt = sent.firstIndex { $0.is(FT_MATERIAL) }!
            let models = sent.enumerated().filter { $0.element.is(FT_MODEL) }.map { ($0.offset, $0.element.read(ft_model.self)) }
            let boxModel = models.first { $0.1.id == entities[1].id }!
            XCTAssertLessThan(meshAt, boxModel.0)
            XCTAssertLessThan(materialAt, boxModel.0)
            XCTAssertEqual(boxModel.1.mesh, sent[meshAt].read(ft_mesh.self).id)
            XCTAssertEqual(boxModel.1.count, 1)
            XCTAssertEqual(boxModel.1.materials.0, sent[materialAt].read(ft_material.self).id)
            XCTAssertEqual(sent[meshAt].read(ft_mesh.self).indices % 3, 0)

            // its place, and how it takes input
            let moves = sent.filter { $0.is(FT_TRANSFORM) }.map { $0.read(ft_transform.self) }
            let m = floats(moves.first { $0.id == entities[1].id }!.m)
            XCTAssertEqual([m[3], m[7], m[11]], [0.1, 0.2, -0.3])
            let input = sent.filter { $0.is(FT_INPUT) }.map { $0.read(ft_input.self) }.first { $0.id == entities[1].id }!
            XCTAssertEqual(input.flags, FT_IN_TARGET.rawValue | FT_IN_HOVER.rawValue | FT_IN_COLLISION.rawValue)
            XCTAssertEqual(floats(input.half), [0.05, 0.05, 0.05])
            _ = box
        }
    }

    func testOnlyWhatChangedGoes() {
        MainActor.assumeIsolated {
            let fake = FakeSpace()
            let (root, box) = scene()
            RealitySync.shared.attach(root)
            Space.shared.flush()
            _ = fake.take()

            box.position = [0, 0.5, 0]
            Space.shared.flush()
            let sent = fake.take()
            XCTAssertEqual(sent.map(\.type), [FT_TRANSFORM.rawValue, FT_COMMIT.rawValue])
            let m = floats(sent[0].read(ft_transform.self).m)
            XCTAssertEqual([m[3], m[7], m[11]], [0, 0.5, 0])

            Space.shared.flush()
            XCTAssertEqual(fake.take().count, 0, "nothing changed, nothing goes, not even a commit")
        }
    }

    func testMovingAParentSkipsItsChildAndCoalescesWrites() {
        final class Probe: Material {
            var calls = 0
            func _wire() -> _MaterialWire {
                calls += 1
                return _MaterialWire()
            }
        }
        MainActor.assumeIsolated {
            let fake = FakeSpace()
            let (root, box) = scene()
            let probe = Probe()
            box.model?.materials = [probe]
            RealitySync.shared.attach(root)
            Space.shared.flush()
            _ = fake.take()
            XCTAssertEqual(probe.calls, 1)

            root.position.x = 1
            root.position.x = 2
            box.position.y = 1
            box.position.y = 0.2   // back where it started
            Space.shared.flush()
            let sent = fake.take()
            XCTAssertEqual(sent.map(\.type), [FT_TRANSFORM.rawValue, FT_COMMIT.rawValue])
            let move = sent[0].read(ft_transform.self)
            XCTAssertEqual(move.id, root.wire?.id)
            XCTAssertEqual(floats(move.m)[3], 2)
            XCTAssertEqual(probe.calls, 1, "a parent move should not read the child's material")

            box.position.z = 1
            box.components.set(OpacityComponent(opacity: 0.5))
            Space.shared.flush()
            XCTAssertEqual(fake.take().map(\.type), [FT_TRANSFORM.rawValue, FT_OPACITY.rawValue, FT_COMMIT.rawValue])
            XCTAssertEqual(probe.calls, 2, "component changes still visit the tree")

            // Redundant writes and enabled toggles skip a full tree walk.
            box.isEnabled = true
            box.position = box.position
            Space.shared.flush()
            XCTAssertEqual(fake.take().count, 0, "no-op writes send nothing")
            XCTAssertEqual(probe.calls, 2)

            box.isEnabled = false
            Space.shared.flush()
            XCTAssertEqual(fake.take().map(\.type), [FT_ENABLED.rawValue, FT_COMMIT.rawValue])
            XCTAssertEqual(probe.calls, 2, "toggling isEnabled should not walk the tree")
        }
    }

    func testWhatGoesTakesItsMeshAndMaterial() {
        MainActor.assumeIsolated {
            let fake = FakeSpace()
            let (root, box) = scene()
            RealitySync.shared.attach(root)
            Space.shared.flush()
            let first = fake.take()
            let boxId = first.filter { $0.is(FT_ENTITY) }.map { $0.read(ft_entity.self) }.first { text($0.name) == "Box" }!.id
            let meshId = first.first { $0.is(FT_MESH) }!.read(ft_mesh.self).id

            box.position.x = 2   // pending moves must not outlive a removal
            box.removeFromParent()
            Space.shared.flush()
            let sent = fake.take()
            XCTAssertFalse(sent.contains { $0.is(FT_TRANSFORM) })
            XCTAssertEqual(sent.filter { $0.is(FT_ENTITY_GONE) }.map { $0.read(ft_id.self).id }, [boxId])
            let freed = sent.filter { $0.is(FT_FREE) }.map { $0.read(ft_free.self) }
            XCTAssertEqual(Set(freed.map(\.kind)), [FT_FREE_MESH.rawValue, FT_FREE_MATERIAL.rawValue])
            XCTAssertTrue(freed.contains { $0.kind == FT_FREE_MESH.rawValue && $0.id == meshId })
            XCTAssertTrue(sent.last?.is(FT_COMMIT) == true)
        }
    }

    func testASharedMeshGoesOnce() {
        MainActor.assumeIsolated {
            let fake = FakeSpace()
            let root = ContentRoot()
            root.sceneId = 7
            let mesh = MeshResource.generateSphere(radius: 0.02), material = SimpleMaterial(color: .red, isMetallic: false)
            for i in 0..<3 {
                let e = ModelEntity(mesh: mesh, materials: [material])
                e.position.x = Float(i) * 0.1
                root.addChild(e)
            }
            RealitySync.shared.attach(root)
            Space.shared.flush()
            let sent = fake.take()
            XCTAssertEqual(sent.filter { $0.is(FT_MESH) }.count, 1)
            XCTAssertEqual(sent.filter { $0.is(FT_MATERIAL) }.count, 1)
            XCTAssertEqual(sent.filter { $0.is(FT_ENTITY) }.count, 4)
        }
    }

    func testAHangUpReachesTheApp() {
        MainActor.assumeIsolated {
            var why: String?
            Space.shared.onHangUp = { why = $0 }
            let fake = FakeSpace()
            fake.hangUp()
            spin { why != nil }
            XCTAssertEqual(why, "the shared space hung up")
            XCTAssertNil(Space.shared.conn)
            Space.shared.onHangUp = { _ in }
        }
    }

    func testAnErrorFromTheServerIsTheReason() {
        MainActor.assumeIsolated {
            var why: String?
            Space.shared.onHangUp = { why = $0 }
            let fake = FakeSpace()
            var e = ft_ev_error()
            e.code = FT_MESH.rawValue
            withUnsafeMutableBytes(of: &e.text) { buf in
                for (i, b) in "too many meshes".utf8.enumerated() { buf[i] = b }
            }
            fake.send(FT_EV_ERROR, e)
            spin { why != nil }
            XCTAssertEqual(why, "too many meshes")
            Space.shared.onHangUp = { _ in }
        }
    }

    /// A content root in scene 7 with a box under it that takes taps.
    func testEachCollisionShapeIsHitAsItself() {
        MainActor.assumeIsolated {
            let fake = FakeSpace()
            _ = fake.take()
            let root = ContentRoot()
            root.sceneId = 7
            let ball = ShapeResource.generateSphere(radius: 0.1), tube = ShapeResource.generateCapsule(height: 0.4, radius: 0.1)
            let turned = ball.offsetBy(rotation: simd_quatf(angle: 0.7, axis: [0, 0, 1]), translation: [0.5, 0, 0])
            let cases: [([ShapeResource], UInt32, [Float])] = [
                ([.generateBox(size: [0.2, 0.2, 0.2])], 0, [0.1, 0.1, 0.1]),
                ([ball], FT_IN_ROUND.rawValue, [0.1, 0.1, 0.1]),
                ([turned], FT_IN_ROUND.rawValue, [0.1, 0.1, 0.1]),
                ([tube], FT_IN_CAPSULE.rawValue, [0.1, 0.2, 0.1]),
                ([.generateConvex(from: MeshResource.generateSphere(radius: 0.1))], FT_IN_ROUND.rawValue, [0.1, 0.1, 0.1]),
                ([ball, tube], 0, [0.1, 0.2, 0.1]),   // several: the box round them
            ]
            let entities = cases.map { c in
                let e = Entity()
                e.components.set(CollisionComponent(shapes: c.0))
                root.addChild(e)
                return e
            }
            RealitySync.shared.attach(root)
            Space.shared.flush()
            let inputs = fake.take().filter { $0.is(FT_INPUT) }.map { $0.read(ft_input.self) }
            let ids = inputs.filter { $0.flags & FT_IN_COLLISION.rawValue != 0 }
            XCTAssertEqual(ids.count, entities.count)
            for (got, want) in zip(ids, cases) {
                XCTAssertEqual(got.flags & ~FT_IN_COLLISION.rawValue, want.1)
                for (a, b) in zip(floats(got.half), want.2) { XCTAssertEqual(a, b, accuracy: 1e-4) }
            }
        }
    }

    @MainActor private func scene() -> (ContentRoot, ModelEntity) {
        let root = ContentRoot()
        root.name = "root"
        root.sceneId = 7
        let box = ModelEntity(mesh: .generateBox(size: 0.1), materials: [SimpleMaterial(color: .blue, isMetallic: false)])
        box.name = "Box"
        box.position = [0.1, 0.2, -0.3]
        box.generateCollisionShapes(recursive: false)
        box.components.set(InputTargetComponent())
        box.components.set(HoverEffectComponent())
        root.addChild(box)
        return (root, box)
    }
}
