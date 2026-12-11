// ARKit, as visionOS has it: a session runs providers, each of which tells the app one kind of
// thing about the viewer or the room. Here the hands (HandTracking.swift) and the headset
// (WorldTracking.swift) are known, and nothing of the room (Surroundings.swift). As on visionOS,
// nothing comes until the app has an immersive space open.
import Foundation
import FTSpaceRuntime
import SwiftUI

public enum DataProviderState: Hashable, Sendable { case initialized, running, paused, stopped }

public protocol DataProvider: AnyObject, Sendable {
    var state: DataProviderState { get }
    static var isSupported: Bool { get }
    static var requiredAuthorizations: [ARKitSession.AuthorizationType] { get }
}

/// A provider a session can start and stop.
protocol RunnableProvider: DataProvider {
    @MainActor func start()
    @MainActor func stop()
}

public final class ARKitSession: @unchecked Sendable {
    public enum AuthorizationType: Hashable, Sendable { case handTracking, worldSensing, cameraAccess, accessoryTracking }
    public enum AuthorizationStatus: Hashable, Sendable { case notDetermined, allowed, denied }

    public struct Error: Swift.Error, Sendable, CustomStringConvertible {
        public enum Code: Hashable, Sendable { case dataProviderNotAuthorized, dataProviderFailedToRun }
        public let code: Code
        public var description: String { "ARKitSession: \(code)" }
    }

    public enum Event: Sendable {
        case authorizationChanged(type: AuthorizationType, status: AuthorizationStatus)
        case dataProviderStateChanged(dataProviders: [any DataProvider], newState: DataProviderState, error: Error?)
    }
    public struct Events: AsyncSequence, Sendable {
        public typealias Element = Event
        let feed: Feed<Event>
        public struct AsyncIterator: AsyncIteratorProtocol {
            var inner: AsyncStream<Event>.AsyncIterator
            public mutating func next() async -> Event? { await inner.next() }
        }
        public func makeAsyncIterator() -> AsyncIterator { AsyncIterator(inner: feed.stream().makeAsyncIterator()) }
    }

    private let feed = Feed<Event>()
    @MainActor private var running: [any RunnableProvider] = []

    public init() {}

    public var events: Events { Events(feed: feed) }

    @MainActor private static func status(_ type: AuthorizationType) -> AuthorizationStatus {
        guard type == .handTracking else { return .denied }   // nothing here knows the rest
        return HandsPermission.shared.known().map { $0 ? .allowed : .denied } ?? .notDetermined
    }

    /// What the viewer has answered, without asking them.
    public func queryAuthorization(for types: [AuthorizationType]) async -> [AuthorizationType: AuthorizationStatus] {
        await MainActor.run { Dictionary(types.map { ($0, ARKitSession.status($0)) }, uniquingKeysWith: { a, _ in a }) }
    }

    /// The same, asking them first if they haven't answered.
    public func requestAuthorization(for types: [AuthorizationType]) async -> [AuthorizationType: AuthorizationStatus] {
        if types.contains(.handTracking), await ARKitSession.status(.handTracking) == .notDetermined {
            _ = await HandsPermission.shared.ask()
            feed.send(.authorizationChanged(type: .handTracking, status: await ARKitSession.status(.handTracking)))
        }
        return await queryAuthorization(for: types)
    }

    /// Starts `providers`, asking the viewer first for what they need. One that isn't allowed
    /// stops, which `events` tells; one this can't run throws.
    public func run(_ providers: [any DataProvider]) async throws {
        for p in providers where !type(of: p).isSupported { throw Error(code: .dataProviderFailedToRun) }
        let answers = await requestAuthorization(for: providers.flatMap { type(of: $0).requiredAuthorizations })
        await MainActor.run {
            for case let p as any RunnableProvider in providers {
                if type(of: p).requiredAuthorizations.allSatisfy({ answers[$0] == .allowed }) {
                    p.start()
                    running.append(p)
                    feed.send(.dataProviderStateChanged(dataProviders: [p], newState: .running, error: nil))
                } else {
                    p.stop()
                    feed.send(.dataProviderStateChanged(dataProviders: [p], newState: .stopped, error: Error(code: .dataProviderNotAuthorized)))
                }
            }
        }
    }

    /// Stops everything it runs.
    public func stop() {
        Task { @MainActor in
            let all = running
            running = []
            for p in all {
                p.stop()
                feed.send(.dataProviderStateChanged(dataProviders: [p], newState: .stopped, error: nil))
            }
        }
    }
}

/// A value read from any thread.
final class Locked<T>: @unchecked Sendable {
    private let lock = NSLock()
    private var value: T
    init(_ value: T) { self.value = value }
    func read() -> T {
        lock.lock()
        defer { lock.unlock() }
        return value
    }
    func write(_ v: T) {
        lock.lock()
        value = v
        lock.unlock()
    }
}

/// Nanoseconds on the clock framespace tells times on, in ARKit's seconds.
func seconds(_ ns: UInt64) -> TimeInterval { Double(ns) / 1e9 }
