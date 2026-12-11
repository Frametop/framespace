import Foundation

/// A property of a class that tells the class's `objectWillChange` before it changes.
/// `$name` is a publisher of its values.
@propertyWrapper public struct Published<Value> {
    final class Box {
        var value: Value
        /// The object's publisher, once the property has been set (so each set needn't look it up).
        var publisher: ObservableObjectPublisher?
        let lock = NSLock()
        var sinks: [Int: (Value) -> Void] = [:]
        var next = 0
        init(_ value: Value) { self.value = value }
    }
    let box: Box

    public init(wrappedValue: Value) { box = Box(wrappedValue) }
    public init(initialValue: Value) { box = Box(initialValue) }

    @available(*, unavailable, message: "@Published is only available on properties of classes")
    public var wrappedValue: Value {
        get { fatalError() }
        set { fatalError() }
    }

    /// How a class's property reads and writes it: the compiler calls this with the object.
    public static subscript<EnclosingSelf: AnyObject>(
        _enclosingInstance object: EnclosingSelf,
        wrapped wrappedKeyPath: ReferenceWritableKeyPath<EnclosingSelf, Value>,
        storage storageKeyPath: ReferenceWritableKeyPath<EnclosingSelf, Published<Value>>
    ) -> Value {
        get { object[keyPath: storageKeyPath].box.value }
        set {
            let box = object[keyPath: storageKeyPath].box
            if box.publisher == nil, let observable = object as? any ObservableObject {
                box.publisher = observable.objectWillChange as? ObservableObjectPublisher
            }
            box.publisher?.send()
            box.lock.lock()
            let sinks = Array(box.sinks.values)
            box.lock.unlock()
            for f in sinks { f(newValue) }   // (told the value it's about to have, as Combine does)
            box.value = newValue
        }
    }

    /// The property's values: the one it has, then each it's about to have.
    public struct Publisher {
        let box: Box

        public func sink(receiveValue: @escaping (Value) -> Void) -> AnyCancellable {
            box.lock.lock()
            box.next += 1
            let key = box.next
            box.sinks[key] = receiveValue
            box.lock.unlock()
            receiveValue(box.value)
            return AnyCancellable { [weak box] in
                guard let box else { return }
                box.lock.lock()
                box.sinks[key] = nil
                box.lock.unlock()
            }
        }
    }

    public var projectedValue: Publisher { Publisher(box: box) }
}
