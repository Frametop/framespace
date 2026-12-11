// The headset, and places in the room an app keeps. The immersive space stays where it opened, so
// a world anchor is simply a transform there; it lasts as long as the app does.
import Foundation
import FTSpaceRuntime
import simd

public struct DeviceAnchor: TrackableAnchor {
    public let id: UUID
    public let isTracked: Bool
    public let originFromAnchorTransform: simd_float4x4
}

public struct WorldAnchor: TrackableAnchor {
    public let id: UUID
    public let isTracked: Bool
    public let originFromAnchorTransform: simd_float4x4
    public init(originFromAnchorTransform m: simd_float4x4) { self.init(id: UUID(), m, true) }
    init(id: UUID, _ m: simd_float4x4, _ tracked: Bool) {
        self.id = id
        originFromAnchorTransform = m
        isTracked = tracked
    }
}

public final class WorldTrackingProvider: RunnableProvider, @unchecked Sendable {
    public static var isSupported: Bool { true }
    public static var requiredAuthorizations: [ARKitSession.AuthorizationType] { [] }

    private let current = Locked<DataProviderState>(.initialized)
    private let device = Locked<DeviceAnchor?>(nil)
    private let anchors = Locked<[UUID: WorldAnchor]>([:])
    private let feed = Feed<AnchorUpdate<WorldAnchor>>()
    private let deviceID = UUID()

    public init() {}

    public var state: DataProviderState { current.read() }
    public var anchorUpdates: AnchorUpdateSequence<WorldAnchor> { AnchorUpdateSequence(feed: feed) }
    public var allAnchors: [WorldAnchor]? {
        get async { Array(anchors.read().values) }
    }

    /// The headset as it was last known (it's told about 90 times a second): `timestamp` isn't
    /// looked ahead to.
    public func queryDeviceAnchor(atTimestamp timestamp: TimeInterval) -> DeviceAnchor? { state == .running ? device.read() : nil }

    public func addAnchor(_ a: WorldAnchor) async throws {
        var all = anchors.read()
        all[a.id] = a
        anchors.write(all)
        feed.send(AnchorUpdate(anchor: a, timestamp: seconds(DispatchTime.now().uptimeNanoseconds), event: .added))
    }
    public func removeAnchor(_ a: WorldAnchor) async throws { try await removeAnchor(forID: a.id) }
    public func removeAnchor(forID id: UUID) async throws {
        var all = anchors.read()
        guard let a = all.removeValue(forKey: id) else { return }
        anchors.write(all)
        feed.send(AnchorUpdate(anchor: WorldAnchor(id: id, a.originFromAnchorTransform, false), timestamp: seconds(DispatchTime.now().uptimeNanoseconds),
                               event: .removed))
    }

    @MainActor func start() {
        guard state != .stopped else { return }
        current.write(.running)
        Tracking.shared.ask(self, .head) { [weak self] in self?.heard() }
    }
    @MainActor func stop() {
        current.write(.stopped)
        Tracking.shared.ask(self, [])
        feed.finish()
    }
    @MainActor private func heard() {
        device.write(Tracking.shared.head.map { DeviceAnchor(id: deviceID, isTracked: true, originFromAnchorTransform: $0.pose) })
    }
}
