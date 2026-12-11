// Model objects the older way (Combine's ObservableObject): a @Published property tells before
// it changes, a view that holds the object with @StateObject, @ObservedObject or
// @EnvironmentObject is built again after, and a @StateObject is made once.
import CFTSpace
import Combine
import XCTest
@testable import FTSpaceRuntime
@testable import RealityKit
@testable import SwiftUI

private final class Counter: ObservableObject {
    @Published var count = 0
    @Published var name = "none"
    var quiet = 0
    nonisolated(unsafe) static var made = 0
    init() { Counter.made += 1 }
}

/// One with a publisher of its own.
private final class Manual: ObservableObject {
    let objectWillChange = ObservableObjectPublisher()
    var value = 0 {
        willSet { objectWillChange.send() }
    }
}

@MainActor private final class Drawn {
    static var owner: [Int] = []
    static var handed: [Int] = []
    static var found: [String] = []
    static var counter: Counter?
    static var binding: Binding<String>?
}

private struct Owner: View {
    @StateObject private var counter = Counter()
    var body: some View {
        Drawn.owner.append(counter.count)
        Drawn.counter = counter
        return VStack {
            Handed(counter: counter)
            Finder()
        }
        .environmentObject(counter)
    }
}

private struct Handed: View {
    @ObservedObject var counter: Counter
    var body: some View {
        Drawn.handed.append(counter.count)
        Drawn.binding = $counter.name
        return Text("\(counter.count)")
    }
}

private struct Finder: View {
    @EnvironmentObject private var counter: Counter
    var body: some View {
        Drawn.found.append(counter.name)
        return Text(counter.name)
    }
}

final class ObservableObjectTests: XCTestCase {
    override func tearDown() {
        MainActor.assumeIsolated {
            AppRuntime.shared = nil
            RealitySync.shared.reset()
            Space.shared.reset()
            Drawn.owner = []
            Drawn.handed = []
            Drawn.found = []
            Drawn.counter = nil
            Drawn.binding = nil
            Counter.made = 0
        }
    }

    func testAPublishedPropertyTellsBeforeItChanges() {
        let counter = Counter()
        var seen: [Int] = []
        let telling = counter.objectWillChange.sink { seen.append(counter.count) }
        XCTAssertTrue(counter.objectWillChange === counter.objectWillChange, "one publisher an object")
        XCTAssertFalse(counter.objectWillChange === Counter().objectWillChange, "and each object its own")
        counter.count = 5
        counter.count += 1
        counter.quiet = 9
        XCTAssertEqual(seen, [0, 5], "told before each change, with the old value still there")
        XCTAssertEqual(counter.count, 6)
        telling.cancel()
        counter.count = 7
        XCTAssertEqual(seen, [0, 5], "not once it's cancelled")

        var names: [String] = []
        var held: Set<AnyCancellable> = []
        counter.$name.sink { names.append($0) }.store(in: &held)
        counter.name = "one"
        XCTAssertEqual(names, ["none", "one"], "a property's own publisher: what it is, then what it will be")
        held.removeAll()
        counter.name = "two"
        XCTAssertEqual(names, ["none", "one"], "let go of, it stops")
    }

    func testAnObjectTellsThroughItsOwnPublisher() {
        let manual = Manual()
        var times = 0
        let telling = manual.objectWillChange.sink { times += 1 }
        manual.value = 3
        XCTAssertEqual(times, 1)
        _ = telling
    }

    func testADeadObjectsPublisherIsNotTheNextOnes() {
        // many made and dropped: one that takes a dead one's place in memory starts afresh
        var told = 0
        var holds: [AnyCancellable] = []
        for _ in 0..<500 {
            let c = Counter()
            holds.append(c.objectWillChange.sink { told += 1 })
        }
        let last = Counter()
        last.count = 1
        XCTAssertEqual(told, 0, "nobody was listening to this one")
        _ = holds
    }

    func testViewsAreBuiltAgainWhenTheirObjectChanges() {
        MainActor.assumeIsolated {
            let fake = FakeSpace()
            let rt = AppRuntime(app: (), specs: sceneSpecs(WindowGroup(id: "w") { Owner() }))
            AppRuntime.shared = rt
            Space.shared.addFlusher(order: 0) { AppRuntime.shared?.flush() }
            rt.open(rt.specs[0])
            spin { _ = fake.take(); return !Drawn.found.isEmpty }
            spin { false }
            XCTAssertEqual(Drawn.owner.last, 0)
            XCTAssertEqual(Drawn.handed.last, 0)
            XCTAssertEqual(Drawn.found.last, "none", "found in the environment")
            let builds = Drawn.owner.count

            Drawn.counter?.count = 3
            spin { Drawn.handed.last == 3 }
            XCTAssertEqual(Drawn.owner.last, 3, "the view that made it")
            XCTAssertEqual(Drawn.handed.last, 3, "and the one it was handed to")
            XCTAssertGreaterThan(Drawn.owner.count, builds)

            Drawn.binding?.wrappedValue = "set"
            spin { Drawn.found.last == "set" }
            XCTAssertEqual(Drawn.found.last, "set", "a binding to one of its properties writes it, and that's told too")
            XCTAssertEqual(Drawn.counter?.name, "set")
            XCTAssertEqual(Counter.made, 1, "made once, however often its view was built")
        }
    }
}
