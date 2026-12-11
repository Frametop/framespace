import Foundation

public protocol Cancellable {
    func cancel()
}

/// Something that can be stopped, and is when the last hold on this goes.
public final class AnyCancellable: Cancellable, Hashable {
    private let lock = NSLock()
    private var stop: (() -> Void)?

    public init(_ cancel: @escaping () -> Void) { stop = cancel }
    public init<C: Cancellable>(_ canceller: C) { stop = canceller.cancel }
    deinit { cancel() }

    public func cancel() {
        lock.lock()
        let f = stop
        stop = nil
        lock.unlock()
        f?()
    }

    public func store(in set: inout Set<AnyCancellable>) { set.insert(self) }
    public func store<C: RangeReplaceableCollection>(in collection: inout C) where C.Element == AnyCancellable { collection.append(self) }

    public static func == (a: AnyCancellable, b: AnyCancellable) -> Bool { a === b }
    public func hash(into hasher: inout Hasher) { hasher.combine(ObjectIdentifier(self)) }
}
