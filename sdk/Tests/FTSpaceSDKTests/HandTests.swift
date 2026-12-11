// The hands, from what framespace tells to what an app sees: visionOS's joints and their axes, an
// entity anchored to a fingertip, ARKit's anchors, and the viewer's permission.
import CFTSpace
import XCTest
@testable import ARKit
@testable import FTSpaceRuntime
@testable import RealityKit
@testable import SwiftUI
import simd

/// A right hand at `wrist`, flat, palm down, its fingers pointing ahead (-z): its joints turned as framespace has them.
private func flat(_ wrist: SIMD3<Float>, spread: Float = 0.02) -> ft_hand {
    var h = ft_hand()
    h.tracked = 1
    h.elbow = (wrist.x, wrist.y, wrist.z + 0.25)
    withUnsafeMutableBytes(of: &h.joint) { raw in
        let j = raw.bindMemory(to: ft_joint.self)
        for i in 0..<21 {
            let finger = (i - 1) / 4, along = (i - 1) % 4
            let at = i == 0 ? wrist : wrist + SIMD3(spread * Float(finger - 2), 0, -0.08 - 0.03 * Float(along))
            j[i] = ft_joint(p: (at.x, at.y, at.z), q: (0, 0, 0, 1))
        }
    }
    return h
}

@MainActor private final class Tip {
    static let anchor = AnchorEntity(.hand(.right, location: .indexFingerTip), trackingMode: .continuous)
    static var changes: [Bool] = []
}

private struct TipView: View {
    var body: some View {
        RealityView { content in
            Tip.anchor.name = "Tip"
            content.add(Tip.anchor)
            content.subscribe(to: SceneEvents.AnchoredStateChanged.self) { Tip.changes.append($0.isAnchored) }
        }
    }
}

final class HandTests: XCTestCase {
    private let file = FileManager.default.temporaryDirectory.appendingPathComponent("framespace-permissions-\(getpid()).json")

    private var held: FakeSpace?   // (an async test's: dropped, it hangs up)

    override func setUp() { setenv("FRAMESPACE_PERMISSIONS", file.path, 1) }
    override func tearDown() {
        MainActor.assumeIsolated {
            AppRuntime.shared = nil
            HandsPermission.shared.reset()
            RealitySync.shared.reset()
            Space.shared.reset()
            held = nil
            Tip.changes = []
        }
        try? FileManager.default.removeItem(at: file)
    }

    private func near(_ a: SIMD3<Float>, _ b: SIMD3<Float>, _ what: String, line: UInt = #line) {
        XCTAssertLessThan(distance(a, b), 1e-4, "\(what): \(a), not \(b)", line: line)
    }

    /// visionOS's axes, with the fingers ahead and the palm down.
    func testJointsTurnAsVisionOSHasThem() {
        let right = TrackedHand(flat(SIMD3(0.2, 1, -0.3)), right: true)!, left = TrackedHand(flat(SIMD3(-0.2, 1, -0.3)), right: false)!
        for j in [HandJoint.wrist, .indexFingerTip, .middleFingerMetacarpal, .forearmArm] {
            near(right[j].rotation.act([1, 0, 0]), [0, 0, 1], "a right \(j)'s x runs back up the arm")
            near(right[j].rotation.act([0, 1, 0]), [0, 1, 0], "...its y out of the back of the hand")
            near(left[j].rotation.act([1, 0, 0]), [0, 0, -1], "a left \(j)'s x runs out along the fingers")
            near(left[j].rotation.act([0, 1, 0]), [0, -1, 0], "...its y out of the palm")
        }
        near(right[.wrist].position, [0.2, 1, -0.3], "the wrist")
        near(right[.middleFingerMetacarpal].position, [0.2, 1, -0.316], "a fifth of the way to the knuckle")
        near(right[.middleFingerTip].position, [0.2, 1, -0.47], "the tip")
        XCTAssertNil(TrackedHand(ft_hand(), right: true), "one that isn't seen")
    }

    @MainActor private func app(_ fake: FakeSpace) -> AppRuntime {
        let rt = AppRuntime(app: (), specs: sceneSpecs(WindowGroup(id: "main") { Text("Hi") }) + sceneSpecs(ImmersiveSpace(id: "space") { TipView() }))
        AppRuntime.shared = rt
        Space.shared.addFlusher(order: 0) { AppRuntime.shared?.flush() }
        rt.open(id: "main")
        return rt
    }

    /// A hand is carried on to where it will be when it shows, as fh_predict.h has it.
    func testAHandIsCarriedOn() {
        func hand(_ v: (Float, Float, Float)) -> TrackedHand {
            var h = flat(SIMD3(0.2, 1, -0.3))
            h.velocity = v
            return TrackedHand(h, right: true)!
        }
        near(hand((0.04, 0, 0)).carried(0.06), .zero, "one that's nearly still isn't")
        near(hand((1, 0, 0)).carried(0.06), [0.3 * (1 - exp(-0.2)), 0, 0], "one that moves is, less and less")
        near(hand((1, 0, 0)).carried(1), hand((1, 0, 0)).carried(0.12), "and never far")
        near(hand((1, 0, 0)).carried(-1), .zero, "nor back")
    }

    private func tracked(_ ns: UInt64, left: ft_hand = ft_hand(), right: ft_hand = ft_hand()) -> ft_ev_tracked {
        var e = ft_ev_tracked()
        e.flags = FT_TRACK_HANDS.rawValue
        e.hands_ns = ns
        e.hand = (left, right)
        return e
    }

    func testAnEntityFollowsAFingertip() {
        MainActor.assumeIsolated {
            let fake = FakeSpace()
            let rt = app(fake)
            XCTAssertEqual(rt.openImmersive(id: "space"), .opened)
            var sent: [Message] = []
            func tip() -> UInt32? { sent.filter { $0.is(FT_ENTITY) }.map { $0.read(ft_entity.self) }.first { text($0.name) == "Tip" }?.id }
            func shown() -> Bool? { sent.filter { $0.is(FT_ENABLED) }.map { $0.read(ft_enabled.self) }.last { $0.id == tip() }.map { $0.on != 0 } }
            spin {
                sent += fake.take()
                return tip() != nil && sent.contains { $0.is(FT_TRACK) }
            }
            XCTAssertEqual(sent.last { $0.is(FT_TRACK) }?.read(ft_track.self).flags, FT_TRACK_HANDS.rawValue, "it asks for the hands")
            XCTAssertEqual(shown(), false, "not shown until the hand is seen")
            XCTAssertFalse(Tip.anchor.isAnchored)

            fake.send(FT_EV_TRACKED, tracked(1_000_000, right: flat(SIMD3(0.2, 1, -0.3))))
            spin {
                sent += fake.take()
                return shown() == true
            }
            XCTAssertEqual(shown(), true)
            XCTAssertTrue(Tip.anchor.isAnchored)
            near(Tip.anchor.position(relativeTo: nil), [0.18, 1, -0.47], "at the index fingertip")
            let m = floats(sent.filter { $0.is(FT_TRANSFORM) }.map { $0.read(ft_transform.self) }.last { $0.id == tip() }!.m)
            near([m[3], m[7], m[11]], [0.18, 1, -0.47], "and framespace is told")

            fake.send(FT_EV_TRACKED, tracked(2_000_000, left: flat(SIMD3(-0.2, 1, -0.3))))
            spin {
                sent += fake.take()
                return shown() == false
            }
            XCTAssertEqual(shown(), false, "gone when the hand is")
            XCTAssertEqual(Tip.changes, [true, false])

            rt.dismissImmersive()
            spin {
                sent += fake.take()
                return sent.last { $0.is(FT_TRACK) }?.read(ft_track.self).flags == 0
            }
            XCTAssertEqual(sent.last { $0.is(FT_TRACK) }?.read(ft_track.self).flags, 0, "nothing follows them any more")
        }
    }

    func testAWindowsAnchorStaysPut() {
        MainActor.assumeIsolated {
            let fake = FakeSpace()
            let rt = AppRuntime(app: (), specs: sceneSpecs(WindowGroup(id: "v") { TipView() }.windowStyle(.volumetric)))
            AppRuntime.shared = rt
            Space.shared.addFlusher(order: 0) { AppRuntime.shared?.flush() }
            rt.open(id: "v")
            var sent: [Message] = []
            spin {
                sent += fake.take()
                return sent.contains { $0.is(FT_ENTITY) && text($0.read(ft_entity.self).name) == "Tip" }
            }
            spin { false }
            sent += fake.take()
            XCTAssertFalse(sent.contains { $0.is(FT_TRACK) })
            XCTAssertTrue(sent.filter { $0.is(FT_ENABLED) }.allSatisfy { $0.read(ft_enabled.self).on != 0 }, "shown, as a plain entity")
        }
    }

    @MainActor func testARKitTellsTheHands() async throws {
        let fake = FakeSpace()
        held = fake
        let rt = app(fake)
        _ = rt.openImmersive(id: "space")
        HandsPermission.shared.answer(true)
        let session = ARKitSession(), hands = HandTrackingProvider()
        XCTAssertEqual(hands.state, .initialized)
        try await session.run([hands])
        XCTAssertEqual(hands.state, .running)

        var updates = hands.anchorUpdates.makeAsyncIterator()
        fake.send(FT_EV_TRACKED, tracked(1_000_000_000, right: flat(SIMD3(0.2, 1, -0.3))))
        let first = await updates.next()
        XCTAssertEqual(first?.event, .added)
        XCTAssertEqual(first?.anchor.chirality, .right)
        XCTAssertEqual(first?.timestamp, 1)
        let a = try XCTUnwrap(hands.latestAnchors.rightHand)
        XCTAssertNil(hands.latestAnchors.leftHand)
        near(a.originFromAnchorTransform.columns.3.xyz, [0.2, 1, -0.3], "its origin is the wrist")
        let tip = try XCTUnwrap(a.handSkeleton?.joint(.indexFingerTip))
        near((a.originFromAnchorTransform * tip.anchorFromJointTransform).columns.3.xyz, [0.18, 1, -0.47], "the tip, as apps work it out")
        XCTAssertEqual(a.handSkeleton?.allJoints.count, 27)

        var moving = flat(SIMD3(0.2, 1, -0.3))
        moving.velocity = (1, 0, 0)
        fake.send(FT_EV_TRACKED, tracked(1_010_000_000, right: moving))
        let second = await updates.next()
        XCTAssertEqual(second?.event, .updated)
        near(hands.handAnchors(at: 1.03).rightHand!.originFromAnchorTransform.columns.3.xyz, [0.22, 1, -0.3], "20 ms further on its way")

        fake.send(FT_EV_TRACKED, tracked(1_020_000_000))
        let third = await updates.next()
        XCTAssertEqual(third?.anchor.isTracked, false)

        session.stop()
        let end = await updates.next()
        XCTAssertNil(end, "the updates end with the session")
        XCTAssertEqual(hands.state, .stopped)
    }

    @MainActor func testTheViewerIsAskedOnce() async throws {
        let fake = FakeSpace(app: "Asker")
        held = fake
        _ = app(fake)
        let session = ARKitSession()
        let before = await session.queryAuthorization(for: [.handTracking])
        XCTAssertEqual(before[.handTracking], .notDetermined)
        let asking = Task { await session.requestAuthorization(for: [.handTracking]) }
        while AppRuntime.shared!.windows.count < 2 { await Task.yield() }   // the question's window
        HandsPermission.shared.answer(false)
        let after = await asking.value
        XCTAssertEqual(after[.handTracking], .denied)
        XCTAssertEqual(AppRuntime.shared!.windows.count, 1, "which closed")
        let hands = HandTrackingProvider()
        try await session.run([hands])
        XCTAssertEqual(hands.state, .stopped, "so the hands aren't told")

        // kept for next time
        HandsPermission.shared.reset()
        XCTAssertEqual(HandsPermission.shared.known(), false)
        do {
            try await session.run([SceneReconstructionProvider()])
            XCTFail("nothing here knows the room")
        } catch {}
    }

    @MainActor func testClosingTheQuestionIsNoAnswer() async {
        let fake = FakeSpace(app: "Asker")
        held = fake
        let rt = app(fake)
        let asking = Task { await HandsPermission.shared.ask() }
        while rt.windows.count < 2 { await Task.yield() }
        Space.shared.flush()   // it's laid out
        rt.windows[1].dismiss()
        let answer = await asking.value
        XCTAssertNil(answer)
        XCTAssertNil(HandsPermission.shared.known())
    }
}
