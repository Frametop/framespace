// RealityView attachments: SwiftUI views a RealityView shows as entities, each drawn on a 2D
// layer (Detached.swift) under its ViewAttachmentEntity.
import Foundation
import SwiftUI
import simd

/// SwiftUI views a RealityView shows as entities. Each is built and drawn by the window as a 2D
/// layer under its ViewAttachmentEntity, wherever the app puts that.
public protocol AttachmentContent {
    @MainActor var _attachments: [AnyAttachment] { get }
}

public struct AnyAttachment {
    let id: AnyHashable
    let view: AnyView
}

public struct Attachment<Content: View>: AttachmentContent {
    let id: AnyHashable
    let content: Content
    public init<ID: Hashable>(id: ID, @ViewBuilder content: () -> Content) {
        self.id = AnyHashable(id)
        self.content = content()
    }
    @MainActor public var _attachments: [AnyAttachment] { [AnyAttachment(id: id, view: AnyView(content))] }
}

public struct _AttachmentGroup: AttachmentContent {
    let items: [AnyAttachment]
    public var _attachments: [AnyAttachment] { items }
}

extension Optional: AttachmentContent where Wrapped: AttachmentContent {
    @MainActor public var _attachments: [AnyAttachment] { self?._attachments ?? [] }
}

extension ForEach: AttachmentContent where Content: AttachmentContent {
    @MainActor public var _attachments: [AnyAttachment] { data.flatMap { content($0)._attachments } }
}

@resultBuilder public enum AttachmentContentBuilder {
    @MainActor public static func buildBlock(_ parts: AttachmentContent...) -> _AttachmentGroup {
        _AttachmentGroup(items: parts.flatMap { $0._attachments })
    }
    @MainActor public static func buildOptional(_ c: _AttachmentGroup?) -> _AttachmentGroup { c ?? _AttachmentGroup(items: []) }
    public static func buildEither(first c: _AttachmentGroup) -> _AttachmentGroup { c }
    public static func buildEither(second c: _AttachmentGroup) -> _AttachmentGroup { c }
    @MainActor public static func buildArray(_ cs: [_AttachmentGroup]) -> _AttachmentGroup { _AttachmentGroup(items: cs.flatMap(\.items)) }
    @MainActor public static func buildExpression<C: AttachmentContent>(_ c: C) -> _AttachmentGroup { _AttachmentGroup(items: c._attachments) }
    public static func buildLimitedAvailability(_ c: _AttachmentGroup) -> _AttachmentGroup { c }
}

/// A RealityView's attachments, by id.
public struct RealityViewAttachments {
    final class Store {
        var entities: [AnyHashable: ViewAttachmentEntity] = [:]
    }
    let store = Store()

    @MainActor public func entity<ID: Hashable>(for id: ID) -> ViewAttachmentEntity? { store.entities[AnyHashable(id)] }

    /// Makes an entity for each attachment and draws its view into it.
    @MainActor func update(_ items: [AnyAttachment], _ ctx: BuildContext) {
        var now: [AnyHashable: ViewAttachmentEntity] = [:]
        for a in items {
            let e = store.entities[a.id] ?? ViewAttachmentEntity()
            now[a.id] = e
            let d = ctx.child("attachment/\(a.id.hashValue)").draw(a.view)
            if !d.looksLike(e.drawing) {
                let w = Float(d.size.width / 1000), h = Float(d.size.height / 1000)
                e.attachmentBounds = BoundingBox(min: SIMD3(-w / 2, -h / 2, -0.001), max: SIMD3(w / 2, h / 2, 0.001))
                RealitySync.touch()
            } else {
                e.layer.retap(d)   // the same picture, but this build's closures
            }
            e.drawing = d
        }
        for (id, e) in store.entities where now[id] == nil { e.removeFromParent() }
        store.entities = now
    }
}
