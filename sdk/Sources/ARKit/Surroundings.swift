// The room: its planes and its shape. The Frame's SteamVR doesn't tell an app either, so these say
// they aren't supported, which an app is meant to check, and running one throws.
import Foundation
import simd

public struct PlaneAnchor: Anchor {
    public enum Alignment: Hashable, Sendable { case horizontal, vertical, slanted }
    public enum Classification: Hashable, Sendable { case notAvailable, undetermined, unknown, wall, floor, ceiling, table, seat, window, door }
    public let id: UUID
    public let originFromAnchorTransform: simd_float4x4
    public let alignment: Alignment
    public let classification: Classification
}

public final class PlaneDetectionProvider: DataProvider, @unchecked Sendable {
    public static var isSupported: Bool { false }
    public static var requiredAuthorizations: [ARKitSession.AuthorizationType] { [.worldSensing] }
    private let feed = Feed<AnchorUpdate<PlaneAnchor>>()
    public init(alignments: [PlaneAnchor.Alignment] = [.horizontal, .vertical]) {}
    public var state: DataProviderState { .initialized }
    public var anchorUpdates: AnchorUpdateSequence<PlaneAnchor> { AnchorUpdateSequence(feed: feed) }
    public var allAnchors: [PlaneAnchor] { [] }
}

public struct MeshAnchor: Anchor {
    public let id: UUID
    public let originFromAnchorTransform: simd_float4x4
}

public final class SceneReconstructionProvider: DataProvider, @unchecked Sendable {
    public enum Mode: Hashable, Sendable { case classification }
    public static var isSupported: Bool { false }
    public static var requiredAuthorizations: [ARKitSession.AuthorizationType] { [.worldSensing] }
    private let feed = Feed<AnchorUpdate<MeshAnchor>>()
    public init(modes: [Mode] = []) {}
    public var state: DataProviderState { .initialized }
    public var anchorUpdates: AnchorUpdateSequence<MeshAnchor> { AnchorUpdateSequence(feed: feed) }
    public var allAnchors: [MeshAnchor] { [] }
}
