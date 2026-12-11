// A model object the older way: a class that says when it's about to change, for the views that
// show it (SwiftUI's @StateObject, @ObservedObject and @EnvironmentObject). This module is the
// part of Apple's Combine that goes with that: ObservableObject, @Published, the publisher an
// object tells through, and AnyCancellable. Combine's publishers and operators aren't here.
import Foundation

/// A class whose `objectWillChange` tells before it changes. Its @Published properties tell by
/// themselves.
public protocol ObservableObject: AnyObject {
    associatedtype ObjectWillChangePublisher = ObservableObjectPublisher
    var objectWillChange: ObjectWillChangePublisher { get }
}

extension ObservableObject where ObjectWillChangePublisher == ObservableObjectPublisher {
    /// The object's own publisher: the same one each time, for as long as the object lives.
    public var objectWillChange: ObservableObjectPublisher { ObjectPublishers.of(self) }
}

/// What an ObservableObject tells through, before it changes.
public final class ObservableObjectPublisher: @unchecked Sendable {
    private let lock = NSLock()
    private var told: [Int: () -> Void] = [:]
    private var watching: [ObjectIdentifier: () -> Void] = [:]
    private var next = 0

    public init() {}

    /// Tells everyone that the object is about to change.
    public func send() {
        lock.lock()
        let all = Array(told.values) + Array(watching.values)
        lock.unlock()
        for f in all { f() }
    }

    /// Runs `receiveValue` each time the object is about to change, until what it returns is
    /// cancelled or let go.
    public func sink(receiveValue: @escaping () -> Void) -> AnyCancellable {
        lock.lock()
        next += 1
        let key = next
        told[key] = receiveValue
        lock.unlock()
        return AnyCancellable { [weak self] in
            guard let self else { return }
            self.lock.lock()
            self.told[key] = nil
            self.lock.unlock()
        }
    }

    /// Runs `f` each time the object is about to change, for as long as the object lives: once
    /// for each `who`, however often it asks. (SwiftUI's windows.)
    package func watch(_ who: ObjectIdentifier, _ f: @escaping () -> Void) {
        lock.lock()
        watching[who] = f
        lock.unlock()
    }
}

/// Each object's publisher. A class can't be given a stored property from outside it, so they're
/// kept here, by the object's identity, with a weak hold on the object to tell when a new one has
/// taken a dead one's place in memory.
enum ObjectPublishers {
    private struct Entry {
        weak var object: AnyObject?
        let publisher: ObservableObjectPublisher
    }
    private static let lock = NSLock()
    nonisolated(unsafe) private static var entries: [ObjectIdentifier: Entry] = [:]
    nonisolated(unsafe) private static var sweepAt = 64

    static func of(_ object: AnyObject) -> ObservableObjectPublisher {
        let id = ObjectIdentifier(object)
        lock.lock()
        defer { lock.unlock() }
        if let e = entries[id], e.object === object { return e.publisher }
        if entries.count >= sweepAt {   // drop the dead, and wait for twice as many before looking again
            entries = entries.filter { $0.value.object != nil }
            sweepAt = max(64, entries.count * 2)
        }
        let publisher = ObservableObjectPublisher()
        entries[id] = Entry(object: object, publisher: publisher)
        return publisher
    }
}
