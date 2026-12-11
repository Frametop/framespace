// What ARKit tells an app about: anchors, and the updates to them, which come as a sequence an app
// waits on from whatever task it likes.
import Foundation
import simd

public protocol Anchor: Identifiable, Sendable, CustomStringConvertible where ID == UUID {
    /// The anchor's space -> the immersive space's.
    var originFromAnchorTransform: simd_float4x4 { get }
    var id: UUID { get }
}
extension Anchor {
    public var description: String { "\(Self.self)(\(id))" }
}

public protocol TrackableAnchor: Anchor {
    var isTracked: Bool { get }
}

public struct AnchorUpdate<AnchorType: Anchor>: Sendable {
    public enum Event: Sendable { case added, updated, removed }
    public let anchor: AnchorType
    /// When the anchor was there, seconds (QuartzCore's CACurrentMediaTime).
    public let timestamp: TimeInterval
    public let event: Event
}

/// A provider's updates, from when it's first waited on.
public struct AnchorUpdateSequence<AnchorType: Anchor>: AsyncSequence, Sendable {
    public typealias Element = AnchorUpdate<AnchorType>
    let feed: Feed<Element>

    public struct AsyncIterator: AsyncIteratorProtocol {
        var inner: AsyncStream<Element>.AsyncIterator
        public mutating func next() async -> Element? { await inner.next() }
    }
    public func makeAsyncIterator() -> AsyncIterator { AsyncIterator(inner: feed.stream().makeAsyncIterator()) }
}

/// Things told to everyone who waits for them; someone slow hears only the newest few.
final class Feed<T: Sendable>: @unchecked Sendable {
    private let lock = NSLock()
    private var next = 0
    private var ears: [Int: AsyncStream<T>.Continuation] = [:]
    private var ended = false

    func send(_ t: T) {
        lock.lock()
        let all = Array(ears.values)
        lock.unlock()
        for e in all { e.yield(t) }
    }
    func stream() -> AsyncStream<T> {
        AsyncStream(bufferingPolicy: .bufferingNewest(16)) { c in
            lock.lock()
            let over = ended
            next += 1
            let key = next
            if !over { ears[key] = c }
            lock.unlock()
            if over { return c.finish() }
            c.onTermination = { [weak self] _ in
                guard let self else { return }
                self.lock.lock()
                self.ears[key] = nil
                self.lock.unlock()
            }
        }
    }
    func finish() {
        lock.lock()
        ended = true
        let all = Array(ears.values)
        ears = [:]
        lock.unlock()
        for e in all { e.finish() }
    }
}
