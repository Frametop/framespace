// Physics and collisions: what falls, what's pushed and thrown, and what an app is told of it.
// Each runs the simulation tick by tick, with no waiting.
import CFTSpace
import Dispatch
import XCTest
@testable import ARKit
@testable import FTSpaceRuntime
@testable import RealityKit
@testable import SwiftUI
import simd

@MainActor private final class Stage {
    static let root = Entity()
    static var subscribe: ((RealityViewContent) -> Void)?
}

private struct StageView: View {
    var body: some View {
        RealityView { content in
            content.add(Stage.root)
            Stage.subscribe?(content)
        }
    }
}

final class PhysicsTests: XCTestCase {
    override func tearDown() {
        MainActor.assumeIsolated {
            Stage.subscribe = nil
            for k in Stage.root.kids { k.removeFromParent() }
            AppRuntime.shared = nil
            RealitySync.shared.reset()
            Space.shared.reset()
        }
    }

    /// Runs `body` with Stage.root showing in an immersive space.
    private func onStage(_ body: @MainActor (FakeSpace) -> Void) {
        MainActor.assumeIsolated {
            let fake = FakeSpace()
            let rt = AppRuntime(app: (), specs: sceneSpecs(WindowGroup(id: "main") { Text("Hi") }) + sceneSpecs(ImmersiveSpace(id: "space") { StageView() }))
            AppRuntime.shared = rt
            Space.shared.addFlusher(order: 0) { AppRuntime.shared?.flush() }
            rt.open(id: "main")
            _ = rt.openImmersive(id: "space")
            spin { _ = fake.take(); return Stage.root.contentRoot?.sceneId ?? 0 != 0 }
            XCTAssertNotNil(Stage.root.scene)
            body(fake)
        }
    }

    @MainActor private func run(_ seconds: Double, _ each: (() -> Void)? = nil) {
        for _ in 0..<Int(seconds * 90) {
            each?()
            Physics.shared.tick(1.0 / 90)
        }
    }

    @MainActor private func box(_ size: SIMD3<Float>, at p: SIMD3<Float>, _ mode: PhysicsBodyMode, mass: Float = 0.1) -> ModelEntity {
        let e = ModelEntity(mesh: .generateBox(size: size), materials: [])
        e.generateCollisionShapes(recursive: false)
        e.components.set(PhysicsBodyComponent(massProperties: PhysicsMassProperties(mass: mass), mode: mode))
        e.position = p
        Stage.root.addChild(e)
        return e
    }
    @MainActor private func floor() -> ModelEntity { box([4, 0.1, 4], at: [0, -0.05, 0], .static) }

    func testABallFallsAndLands() {
        onStage { _ in
            _ = floor()
            let ball = ModelEntity(mesh: .generateSphere(radius: 0.05), materials: [], collisionShape: .generateSphere(radius: 0.05), mass: 0.2)
            ball.position = [0, 1, 0]
            Stage.root.addChild(ball)
            run(0.2)
            XCTAssertEqual(ball.position.y, 1 - 0.5 * 9.81 * 0.04, accuracy: 0.03, "falling")
            run(3)
            XCTAssertEqual(ball.position.y, 0.05, accuracy: 0.002, "on the floor")
            XCTAssertFalse(Physics.shared.wanted, "and everything rests")
            ball.position = [0, 0.5, 0]
            XCTAssertTrue(Physics.shared.wanted)
            run(0.1)
            XCTAssertLessThan(ball.position.y, 0.48, "lifted by the app, it falls again")
        }
    }

    /// In RealityView units a parent's turn and size don't change what falling is.
    func testUnderAParentThatsTurnedAndScaled() {
        onStage { _ in
            let up = Entity()
            up.transform = Transform(scale: [2, 2, 2], rotation: simd_quatf(angle: .pi / 2, axis: [0, 0, 1]), translation: [0.3, 1, 0])
            Stage.root.addChild(up)
            _ = floor()
            let b = box([0.1, 0.1, 0.1], at: .zero, .dynamic)
            up.addChild(b)
            run(3)
            let p = b.position(relativeTo: nil)
            XCTAssertEqual(p.y, 0.1, accuracy: 0.003, "twice its size")
            XCTAssertEqual(p.x, 0.3, accuracy: 0.01)
            XCTAssertEqual(b.scale.x, 1, accuracy: 1e-5)
        }
    }

    func testCollisionsAreTold() {
        onStage { _ in
            let ground = floor(), b = box([0.1, 0.1, 0.1], at: [0, 0.3, 0], .dynamic)
            var told: [String] = [], impulse: Float = 0, onGround = 0
            let scene = Stage.root.scene!
            let subs = [
                scene.subscribe(to: CollisionEvents.Began.self) { e in
                    told.append("began")
                    if told.count == 1 { impulse = e.impulse }
                    XCTAssertEqual(e.position.y, 0, accuracy: 0.02)
                },
                scene.subscribe(to: CollisionEvents.Ended.self) { _ in told.append("ended") },
                scene.subscribe(to: CollisionEvents.Began.self, on: ground) { e in
                    onGround += 1
                    XCTAssertTrue(e.entityA === ground && e.entityB === b, "the entity asked about is A")
                },
            ]
            run(2)
            XCTAssertEqual(told.first, "began")
            XCTAssertEqual(impulse, 0.1 * 2.2, accuracy: 0.15, "about its mass times its speed")
            XCTAssertGreaterThan(onGround, 0)
            run(2)   // it sleeps: still touching
            XCTAssertEqual(told.last, "began")
            b.removeFromParent()
            run(0.1)
            XCTAssertEqual(told.last, "ended", "taken away")
            subs.forEach { $0.cancel() }
        }
    }

    func testWhatOnlyCollidesIsPassedThrough() {
        onStage { _ in
            let ring = Entity()
            ring.components.set(CollisionComponent(shapes: [.generateBox(size: [0.3, 0.02, 0.3])]))
            ring.position = [0, 0.5, 0]
            Stage.root.addChild(ring)
            let b = box([0.05, 0.05, 0.05], at: [0, 1, 0], .dynamic)
            var told: [String] = []
            let scene = Stage.root.scene!
            let subs = [scene.subscribe(to: CollisionEvents.Began.self, on: ring) { XCTAssertTrue($0.entityA === ring); told.append("in") },
                        scene.subscribe(to: CollisionEvents.Ended.self, on: ring) { _ in told.append("out") }]
            run(1)
            XCTAssertEqual(told, ["in", "out"])
            XCTAssertLessThan(b.position.y, 0)

            // two of them, one moved by the app
            let wand = Entity()
            wand.components.set(CollisionComponent(shapes: [.generateSphere(radius: 0.02)]))
            wand.position = [0, 0.8, 0]
            Stage.root.addChild(wand)
            told = []
            let more = [scene.subscribe(to: CollisionEvents.Began.self, on: wand) { XCTAssertTrue($0.entityB === ring); told.append("in") },
                        scene.subscribe(to: CollisionEvents.Ended.self, on: wand) { _ in told.append("out") }]
            run(0.3) { wand.position.y = max(wand.position.y - 0.02, 0.5) }
            run(1)   // resting in it
            XCTAssertEqual(told, ["in", "in"], "told to whoever asked of either")
            run(0.3) { wand.position.y += 0.02 }
            XCTAssertEqual(told, ["in", "in", "out", "out"])
            (subs + more).forEach { $0.cancel() }
        }
    }

    func testFiltersKeepApart() {
        onStage { _ in
            let ground = floor(), b = box([0.1, 0.1, 0.1], at: [0, 0.3, 0], .dynamic)
            ground.components[CollisionComponent.self]!.filter = CollisionFilter(group: CollisionGroup(rawValue: 2), mask: CollisionGroup(rawValue: 2))
            run(1)
            XCTAssertLessThan(b.position.y, -0.5, "through a floor it doesn't meet")
            b.components[CollisionComponent.self]!.filter = CollisionFilter(group: CollisionGroup(rawValue: 2), mask: .all)
            b.position = [0, 0.3, 0]
            b.components.set(PhysicsMotionComponent())
            run(2)
            XCTAssertEqual(b.position.y, 0.05, accuracy: 0.003)
        }
    }

    /// A fingertip pushes a block along: what the app moves pushes what physics does.
    func testAFingerPushesABlock() {
        onStage { _ in
            _ = floor()
            let b = box([0.1, 0.1, 0.1], at: [0, 0.05, 0], .dynamic)
            let tip = Entity()
            tip.components.set([CollisionComponent(shapes: [.generateSphere(radius: 0.01)]), PhysicsBodyComponent(mode: .kinematic)])
            tip.position = [0.15, 0.05, 0]
            Stage.root.addChild(tip)
            run(0.5)
            XCTAssertEqual(b.position.x, 0, accuracy: 0.001)
            run(0.5) { tip.position.x -= 0.3 / 45 }
            XCTAssertEqual(tip.position.x, -0.15, accuracy: 0.001, "it goes where it's put")
            XCTAssertEqual(b.position.x, -0.15 - 0.06, accuracy: 0.015, "with the block before it")
            run(1)
            XCTAssertEqual(b.position.y, 0.05, accuracy: 0.003, "still on the floor")
        }
    }

    func testABlockIsCarriedAndThrown() {
        onStage { _ in
            let b = box([0.1, 0.1, 0.1], at: [0, 1, 0], .dynamic)
            b.components[PhysicsBodyComponent.self]!.mode = .kinematic
            let ticks = DispatchTime.now().uptimeNanoseconds
            run(0.3) {
                b.position += [2.0 / 90, 0, 0]
                while DispatchTime.now().uptimeNanoseconds - ticks < UInt64(b.position.x / 2 * 1e9) {}   // (its speed is by the clock)
            }
            XCTAssertEqual(b.position.y, 1, accuracy: 1e-5, "carried, it doesn't fall")
            b.components[PhysicsBodyComponent.self]!.mode = .dynamic
            let from = b.position
            run(0.2)
            XCTAssertEqual(b.position.x - from.x, 0.4, accuracy: 0.08, "let go, it goes on at 2 metres a second")
            XCTAssertEqual(b.position.y, 1 - 0.5 * 9.81 * 0.04, accuracy: 0.04, "and falls")
        }
    }

    func testSpeedsAndPushes() {
        onStage { _ in
            let b = box([0.1, 0.1, 0.1], at: .zero, .dynamic, mass: 0.5)
            b.physicsBody!.isAffectedByGravity = false
            b.physicsBody!.linearDamping = 0
            b.physicsMotion = PhysicsMotionComponent(linearVelocity: [1, 0, 0])
            run(1)
            XCTAssertEqual(b.position.x, 1, accuracy: 0.02)
            XCTAssertEqual(b.physicsMotion!.linearVelocity.x, 1, accuracy: 0.01)
            b.applyLinearImpulse([0, 0.5, 0], relativeTo: nil)
            run(0.1)
            XCTAssertEqual(b.physicsMotion!.linearVelocity.y, 1, accuracy: 0.02, "half a newton second on half a kilo")
            b.physicsBody!.isTranslationLocked = (true, false, false)
            let x = b.position.x
            run(0.5)
            XCTAssertEqual(b.position.x, x, accuracy: 0.02, "locked")
        }
    }

    func testShapesAreWhatTheyAre() {
        onStage { _ in
            _ = floor()
            // a wedge: a hull, with its flat side down
            let wedge = ShapeResource.generateConvex(from: [[-0.1, 0, -0.1], [0.1, 0, -0.1], [-0.1, 0, 0.1], [0.1, 0, 0.1], [-0.1, 0.1, 0]])
            let a = Entity()
            a.components.set([CollisionComponent(shapes: [wedge]), PhysicsBodyComponent(mode: .static)])
            Stage.root.addChild(a)
            let hits = Stage.root.scene!.raycast(origin: [0.09, 1, 0], direction: [0, -1, 0])
            XCTAssertTrue(hits.first?.entity === a)
            XCTAssertEqual(hits.first?.position.y ?? 0, 0.005, accuracy: 0.004, "near its thin end, not its box's top")
            XCTAssertEqual(hits.count, 2, "and the floor under it")
            XCTAssertEqual(Stage.root.scene!.raycast(from: [0, 1, 0], to: [0, -1, 0], query: .nearest).count, 1)

            // a turned box and a moved ball together
            let t = Entity()
            let turned = ShapeResource.generateBox(size: [0.2, 0.02, 0.02]).offsetBy(rotation: simd_quatf(angle: .pi / 2, axis: [0, 0, 1]))
            t.components.set([CollisionComponent(shapes: [turned, .generateSphere(radius: 0.03).offsetBy(translation: [0, 0.1, 0])]), PhysicsBodyComponent(mode: .static)])
            t.position = [1, 1, 0]
            Stage.root.addChild(t)
            let scene = Stage.root.scene!
            XCTAssertEqual(scene.raycast(origin: [1, 2, 0], direction: [0, -1, 0]).first?.position.y ?? 0, 1.13, accuracy: 0.002)
            XCTAssertEqual(scene.raycast(origin: [2, 0.95, 0], direction: [-1, 0, 0]).first?.position.x ?? 0, 1.01, accuracy: 0.002)
        }
    }

    func testWhatsUnderAHandIsApart() {
        onStage { fake in
            let b = box([0.1, 0.1, 0.1], at: [0.2, 1, -0.3], .static)
            @MainActor func finger(_ apart: AnchoringComponent.PhysicsSimulation) -> Entity {
                let anchor = AnchorEntity(.hand(.right, location: .wrist), trackingMode: .continuous, physicsSimulation: apart)
                let tip = Entity()
                tip.components.set(CollisionComponent(shapes: [.generateSphere(radius: 0.02)]))
                anchor.addChild(tip)
                Stage.root.addChild(anchor)
                return tip
            }
            let alone = finger(.isolated), along = finger(.none)
            var met: [Entity] = []
            let sub = Stage.root.scene!.subscribe(to: CollisionEvents.Began.self, on: b) { met.append($0.entityB) }
            spin { _ = fake.take(); return alone.parent!.following != nil }
            run(0.1)
            XCTAssertTrue(met.isEmpty, "no hand yet")
            var e = ft_ev_tracked()
            e.flags = FT_TRACK_HANDS.rawValue
            e.hands_ns = 1
            e.hand.1.tracked = 1
            withUnsafeMutableBytes(of: &e.hand.1.joint) { raw in
                let j = raw.bindMemory(to: ft_joint.self)
                for i in 0..<21 { j[i] = ft_joint(p: (0.2, 1, -0.3), q: (0, 0, 0, 1)) }
            }
            fake.send(FT_EV_TRACKED, e)
            spin { along.parent!.following?.found == true }
            run(0.1)
            XCTAssertTrue(met.allSatisfy { $0 === along }, "only the one in the scene's physics")
            XCTAssertEqual(met.count, 1)
            sub.cancel()
        }
    }

    /// A predicted anchor goes where the viewer will see their hand by the time it shows.
    func testAPredictedAnchorIsWhereTheHandShows() {
        onStage { fake in
            let anchor = AnchorEntity(.hand(.right, location: .wrist), trackingMode: .predicted)
            Stage.root.addChild(anchor)
            spin { _ = fake.take(); return anchor.following != nil }
            @MainActor func hand(late: UInt64) {
                var e = ft_ev_tracked()
                e.flags = FT_TRACK_HANDS.rawValue
                e.hands_ns = DispatchTime.now().uptimeNanoseconds
                e.hands_late_ns = late
                e.hand.1.tracked = 1
                e.hand.1.velocity = (1, 0, 0)
                withUnsafeMutableBytes(of: &e.hand.1.joint) { raw in
                    let j = raw.bindMemory(to: ft_joint.self)
                    for i in 0..<21 { j[i] = ft_joint(p: (0.2, 1, 0), q: (0, 0, 0, 1)) }
                }
                fake.send(FT_EV_TRACKED, e)
            }
            hand(late: 0)
            spin { anchor.following?.found == true }
            XCTAssertGreaterThan(anchor.position.x, 0.225, "a drawn hand is drawn where it will be")
            hand(late: 10_000_000_000)
            spin { anchor.position.x < 0.201 }
            XCTAssertEqual(anchor.position.x, 0.2, accuracy: 1e-4, "a picture of it was taken before")
        }
    }

    /// A hand that jumps (a mistake of the tracker's) knocks nothing flying; one that swats does.
    func testAHandThatJumpsHitsNothing() {
        onStage { fake in
            let anchor = AnchorEntity(.hand(.right, location: .wrist), trackingMode: .continuous, physicsSimulation: .none)
            let tip = Entity()
            tip.components.set([CollisionComponent(shapes: [.generateSphere(radius: 0.01)]), PhysicsBodyComponent(mode: .kinematic)])
            anchor.addChild(tip)
            Stage.root.addChild(anchor)
            var ns: UInt64 = 1
            @MainActor func hand(_ x: Float) {
                var e = ft_ev_tracked()
                e.flags = FT_TRACK_HANDS.rawValue
                e.hands_ns = ns
                ns += 1
                e.hand.1.tracked = 1
                withUnsafeMutableBytes(of: &e.hand.1.joint) { raw in
                    let j = raw.bindMemory(to: ft_joint.self)
                    for i in 0..<21 { j[i] = ft_joint(p: (x, 1, 0), q: (0, 0, 0, 1)) }
                }
                fake.send(FT_EV_TRACKED, e)
                spin { abs(anchor.position.x - x) < 1e-4 && anchor.following?.found == true }
            }
            @MainActor func block() -> ModelEntity {
                let b = box([0.1, 0.1, 0.1], at: [0, 1, 0], .dynamic)
                b.components[PhysicsBodyComponent.self]!.isAffectedByGravity = false
                return b
            }
            spin { _ = fake.take(); return anchor.following != nil }
            hand(-0.1)
            let jumped = block()
            run(0.1)
            hand(0.1)
            run(0.3)
            XCTAssertEqual(jumped.position.x, 0, accuracy: 0.001, "over it, not through it")
            jumped.removeFromParent()
            let swatted = block()
            hand(-0.08)
            run(0.1)
            for k in 1...4 {
                hand(-0.08 + 0.025 * Float(k))
                Physics.shared.tick(1.0 / 90)
            }
            run(0.2)
            XCTAssertGreaterThan(swatted.position.x, 0.1, "knocked away")
        }
    }

    /// Two hundred blocks in a heap, and how long a step takes.
    func testAHeapKeepsUp() {
        onStage { _ in
            _ = floor()
            for i in 0..<200 {
                _ = box([0.05, 0.05, 0.05], at: [Float(i % 6) * 0.06, 0.1 + Float(i / 36) * 0.07, Float(i / 6 % 6) * 0.06], .dynamic)
            }
            run(0.2)
            var worst = 0.0, sum = 0.0
            for _ in 0..<90 {
                let t = DispatchTime.now().uptimeNanoseconds
                Physics.shared.tick(1.0 / 90)
                let ms = Double(DispatchTime.now().uptimeNanoseconds - t) / 1e6
                worst = max(worst, ms)
                sum += ms
            }
            print("200 blocks: \(String(format: "%.2f ms a step, at worst %.2f", sum / 90, worst))")
            XCTAssertTrue(Stage.root.kids.allSatisfy { $0.position.y > -0.06 }, "none falls through")
        }
    }
}
