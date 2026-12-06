// Animation: Entity.move(to:) and transform animations (FromToByAnimation, OrbitAnimation),
// stepped by the ticker at 90 Hz in the app. Animations a model file carries aren't read yet,
// so a loaded entity's availableAnimations is empty.
import Foundation
import simd

public struct AnimationTimingFunction: Sendable {
    let f: @Sendable (Float) -> Float
    public static let `default` = easeInOut
    public static let linear = AnimationTimingFunction { $0 }
    public static let easeIn = AnimationTimingFunction { $0 * $0 * $0 }
    public static let easeOut = AnimationTimingFunction { 1 - pow(1 - $0, 3) }
    public static let easeInOut = AnimationTimingFunction { $0 < 0.5 ? 4 * $0 * $0 * $0 : 1 - pow(-2 * $0 + 2, 3) / 2 }
    public static func cubicBezier(controlPoint1 p1: SIMD2<Float>, controlPoint2 p2: SIMD2<Float>) -> AnimationTimingFunction {
        AnimationTimingFunction { x in
            // the curve's y where its x is `x`, by bisection
            func at(_ t: Float, _ a: Float, _ b: Float) -> Float { 3 * (1 - t) * (1 - t) * t * a + 3 * (1 - t) * t * t * b + t * t * t }
            var lo: Float = 0, hi: Float = 1
            for _ in 0..<24 {
                let mid = (lo + hi) / 2
                if at(mid, p1.x, p2.x) < x { lo = mid } else { hi = mid }
            }
            return at((lo + hi) / 2, p1.y, p2.y)
        }
    }
    init(_ f: @escaping @Sendable (Float) -> Float) { self.f = f }
}

public enum AnimationRepeatMode: Sendable { case none, `repeat`, autoReverse, cumulative }
/// Whether an animation holds its first value before it starts and its last after it ends.
public struct AnimationFillMode: OptionSet, Sendable {
    public let rawValue: UInt8
    public init(rawValue: UInt8) { self.rawValue = rawValue }
    public static let none: AnimationFillMode = []
    public static let backwards = AnimationFillMode(rawValue: 1)
    public static let forwards = AnimationFillMode(rawValue: 2)
    public static let both: AnimationFillMode = [.backwards, .forwards]
}

/// A running animation.
@MainActor public final class AnimationPlaybackController {
    weak var entity: Entity?
    let duration: TimeInterval
    let repeats: AnimationRepeatMode
    let sample: (Float) -> Transform
    var time: TimeInterval = 0
    public private(set) var isPaused = false
    public internal(set) var isComplete = false
    public var speed: Float = 1

    init(entity: Entity, duration: TimeInterval, repeats: AnimationRepeatMode, sample: @escaping (Float) -> Transform) {
        self.entity = entity
        self.duration = duration
        self.repeats = repeats
        self.sample = sample
    }

    public var isPlaying: Bool { !isPaused && !isComplete }
    public var isStopped: Bool { isComplete }
    public var isValid: Bool { entity != nil }
    public func pause() { isPaused = true }
    public func resume() {
        isPaused = false
        Ticker.shared.wake()
    }
    public func stop() { isComplete = true }
    public func stop(blendOutDuration: TimeInterval) { stop() }

    /// Moves it on by `dt`; false once it's done.
    func step(_ dt: TimeInterval) -> Bool {
        guard let e = entity, !isComplete else { return false }
        if isPaused { return true }
        time += dt * Double(speed)
        if duration <= 0 {
            e.transform = sample(1)
            isComplete = true
            return false
        }
        var t = Float(time / duration)
        switch repeats {
        case .none:
            if t >= 1 {
                e.transform = sample(1)
                isComplete = true
                Events.shared.send(AnimationEvents.PlaybackCompleted(playbackController: self), scene: nil, source: e)
                return false
            }
        case .repeat, .cumulative: t = t.truncatingRemainder(dividingBy: 1)
        case .autoReverse:
            let k = t.truncatingRemainder(dividingBy: 2)
            t = k > 1 ? 2 - k : k
        }
        e.transform = sample(t)
        return true
    }
}

@MainActor final class Animator {
    static let shared = Animator()
    private var playing: [AnimationPlaybackController] = []
    var running: Bool { !playing.isEmpty }

    func play(_ c: AnimationPlaybackController) -> AnimationPlaybackController {
        if let e = c.entity { stop(e) }
        playing.append(c)
        Ticker.shared.wake()
        return c
    }
    func move(_ e: Entity, to goal: Transform, duration: TimeInterval, timing: AnimationTimingFunction) -> AnimationPlaybackController {
        let from = e.transform
        return play(AnimationPlaybackController(entity: e, duration: duration, repeats: .none) { t in
            let k = timing.f(t)
            return Transform(scale: mix(from.scale, goal.scale, t: k), rotation: simd_slerp(from.rotation, goal.rotation, k),
                             translation: mix(from.translation, goal.translation, t: k))
        })
    }
    func stop(_ e: Entity) {
        for c in playing where c.entity === e { c.isComplete = true }
        playing.removeAll { $0.isComplete }
    }
    func step(_ dt: TimeInterval) { playing.removeAll { !$0.step(dt) } }
}

// MARK: resources

public protocol AnimationDefinition {
    @MainActor func _sampler(for entity: Entity) -> (Float) -> Transform
    var duration: TimeInterval { get }
    var repeatMode: AnimationRepeatMode { get }
}

public enum BindTarget: Sendable { case transform }

/// A transform going from one value to another (or by an amount).
public struct FromToByAnimation<Value>: AnimationDefinition {
    public var name: String
    public var fromValue: Value?
    public var toValue: Value?
    public var byValue: Value?
    public var duration: TimeInterval
    public var timing: AnimationTimingFunction
    public var isAdditive: Bool
    public var repeatMode: AnimationRepeatMode
    public var fillMode: AnimationFillMode
    public init(name: String = "", from: Value? = nil, to: Value? = nil, by: Value? = nil, duration: TimeInterval = 1,
                timing: AnimationTimingFunction = .linear, isAdditive: Bool = false, bindTarget: BindTarget? = nil,
                blendLayer: Int32 = 0, repeatMode: AnimationRepeatMode = .none, fillMode: AnimationFillMode = [],
                trimStart: TimeInterval? = nil, trimEnd: TimeInterval? = nil, trimDuration: TimeInterval? = nil,
                offset: TimeInterval = 0, delay: TimeInterval = 0, speed: Float = 1) {
        self.name = name
        fromValue = from
        toValue = to
        byValue = by
        self.duration = duration
        self.timing = timing
        self.isAdditive = isAdditive
        self.repeatMode = repeatMode
        self.fillMode = fillMode
    }
    public func _sampler(for entity: Entity) -> (Float) -> Transform {
        let start = (fromValue as? Transform) ?? entity.transform
        let end: Transform
        if let to = toValue as? Transform {
            end = to
        } else if let by = byValue as? Transform {
            end = Transform(scale: start.scale * by.scale, rotation: by.rotation * start.rotation, translation: start.translation + by.translation)
        } else {
            end = start
        }
        let timing = self.timing
        return { t in
            let k = timing.f(t)
            return Transform(scale: mix(start.scale, end.scale, t: k), rotation: simd_slerp(start.rotation, end.rotation, k),
                             translation: mix(start.translation, end.translation, t: k))
        }
    }
}

/// Round an axis, from where it starts.
public struct OrbitAnimation: AnimationDefinition {
    public var name: String
    public var duration: TimeInterval
    public var axis: SIMD3<Float>
    public var startTransform: Transform
    public var spinClockwise: Bool
    public var orientToPath: Bool
    public var rotationCount: Float
    public var repeatMode: AnimationRepeatMode
    public init(name: String = "", duration: TimeInterval = 1, axis: SIMD3<Float> = SIMD3(0, 1, 0), startTransform: Transform = .identity,
                spinClockwise: Bool = true, orientToPath: Bool = false, rotationCount: Float = 1, bindTarget: BindTarget? = nil,
                blendLayer: Int32 = 0, repeatMode: AnimationRepeatMode = .none, fillMode: AnimationFillMode = [],
                isAdditive: Bool = false, trimStart: TimeInterval? = nil, trimEnd: TimeInterval? = nil,
                trimDuration: TimeInterval? = nil, offset: TimeInterval = 0, delay: TimeInterval = 0, speed: Float = 1) {
        self.name = name
        self.duration = duration
        self.axis = axis
        self.startTransform = startTransform
        self.spinClockwise = spinClockwise
        self.orientToPath = orientToPath
        self.rotationCount = rotationCount
        self.repeatMode = repeatMode
    }
    public func _sampler(for entity: Entity) -> (Float) -> Transform {
        let start = startTransform, axis = normalize(self.axis), turns = rotationCount * (spinClockwise ? -1 : 1), orient = orientToPath
        return { t in
            let q = simd_quatf(angle: 2 * .pi * turns * t, axis: axis)
            return Transform(scale: start.scale, rotation: orient ? q * start.rotation : start.rotation, translation: q.act(start.translation))
        }
    }
}

public final class AnimationResource: @unchecked Sendable {
    let definition: AnimationDefinition
    let repeats: AnimationRepeatMode
    init(_ d: AnimationDefinition, repeats: AnimationRepeatMode) {
        definition = d
        self.repeats = repeats
    }
    public static func generate(with definition: AnimationDefinition) throws -> AnimationResource {
        AnimationResource(definition, repeats: definition.repeatMode)
    }
    public func `repeat`(count: Int) -> AnimationResource { AnimationResource(definition, repeats: count > 1 ? .repeat : repeats) }
    public func `repeat`(duration: TimeInterval) -> AnimationResource { AnimationResource(definition, repeats: .repeat) }
    public func repeatingForever() -> AnimationResource { AnimationResource(definition, repeats: .repeat) }
    public var name: String? { nil }

    @MainActor func play(on e: Entity, startsPaused: Bool) -> AnimationPlaybackController {
        let c = AnimationPlaybackController(entity: e, duration: definition.duration, repeats: repeats, sample: definition._sampler(for: e))
        if startsPaused { c.pause() }
        return Animator.shared.play(c)
    }
}
